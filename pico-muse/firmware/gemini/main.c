/*
 * Gemini API chat demo for the AiChat gadget: same on-screen keyboard + chat panel as
 * firmware/llm/main.c, but sends each message to Google's Gemini API over WiFi/HTTPS instead of
 * running a model on the board. This is the "I actually want Gemini-quality chat" path the
 * on-device stories260K model (firmware/llm/) can never deliver on this chip's hardware --
 * trading the "no WiFi/account/cost" guarantee of the rest of this sub-project for real chat
 * quality, as an explicit, separate firmware image (not a silent fallback).
 *
 * Needs firmware/main/wifi_config.h filled in with real WIFI_SSID/WIFI_PASSWORD *and*
 * GEMINI_API_KEY (see wifi_config.h.example) -- the user has to get their own Gemini API key,
 * that's not something this firmware (or any amount of code) can do for them.
 *
 * Every exchange is also logged to the AiChat conversation-log server (log_client.c) so it's
 * not lost when the board loses power -- see server/pico-log/README.md for what that is.
 *
 * Also supports: a Korean on-screen keyboard (K3 cycles English -> English CAPS -> Numeric ->
 * Korean -> ..., composing jamo into syllables live via hangul_ime.c -- see
 * st7789_text.c/hangul_font.h for the matching Hangul display glyphs, a GNU Unifont subset), an
 * uppercase English grid (no physical shift key, so it's its own cycle step rather than a
 * modifier -- every button is already bound to something else), a numeric/symbol keyboard
 * (digits plus the punctuation a chat message most plausibly needs) for faster entry of numbers
 * than hunting them across the English letter grid, an always-visible WiFi signal + clock strip
 * under the status bar (clock via one-shot SNTP fetch at boot, see ntp_client.c -- the board has
 * no battery-backed RTC so it free-runs from that single sync using the SDK's millisecond
 * timer), and a Settings screen (K4) to cycle the keyboard language without needing to send a
 * message first.
 */
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"
#include "wifi_config.h"
#include "gemini_client.h"
#include "log_client.h"
#include "ntp_client.h"
#include "wifi_store.h"
#include "hangul_ime.h"
#include "st7789.h"
#include "st7789_text.h"
#include "buttons.h"
#include "character.h"

#define STATUS_MSG_H 40
#define INFO_ROW_H 14
#define STATUS_BAR_H (STATUS_MSG_H + INFO_ROW_H)
#define TEXT_SCALE 1
// Conservative worst case: the AI reply can contain Hangul (16px-tall glyphs) even when the
// keyboard is in English mode (nothing stops Gemini answering in Korean), so every line in the
// transcript area reserves the taller height rather than risking an overflow into the keyboard
// like the flat-8px layout did before this was accounted for.
#define LINE_H (16 * TEXT_SCALE)

// Color palette -- dark indigo background instead of pure black, a distinct accent color for
// "You" vs "AI" labels instead of everything being flat white-on-black, and keyboard cells drawn
// as visibly separate inset panels instead of touching edge-to-edge blocks.
#define COLOR_BG          ST7789_RGB565(16, 16, 30)
#define COLOR_ACCENT_USER ST7789_RGB565(90, 190, 255)
#define COLOR_ACCENT_AI   ST7789_RGB565(140, 255, 170)
#define COLOR_TEXT_BODY   ST7789_RGB565(225, 225, 235)
#define COLOR_TEXT_DIM    ST7789_RGB565(140, 140, 160)
#define COLOR_KB_PANEL    ST7789_RGB565(35, 35, 58)
#define COLOR_KB_TEXT     ST7789_RGB565(210, 210, 225)
#define COLOR_KB_SEL_BG   ST7789_RGB565(255, 195, 60)
#define COLOR_KB_SEL_FG   ST7789_RGB565(25, 20, 10)
#define COLOR_STATUS_READY ST7789_RGB565(70, 210, 130)
#define COLOR_STATUS_BUSY  ST7789_RGB565(255, 190, 50)
#define COLOR_STATUS_ERROR ST7789_RGB565(255, 95, 95)
#define COLOR_STATUS_TEXT_DARK ST7789_RGB565(20, 20, 20)

typedef enum { LANG_EN, LANG_EN_UPPER, LANG_KO, LANG_NUM } kb_lang_t;
typedef enum {
    SCREEN_CHAT,
    SCREEN_SETTINGS,
    SCREEN_WIFI_SSID,     // typing a new network name
    SCREEN_WIFI_PASSWORD, // typing its password
    SCREEN_WIFI_RESULT,   // showing connect success/failure after SCREEN_WIFI_PASSWORD's K2
} screen_t;

static screen_t s_screen = SCREEN_CHAT;
static kb_lang_t s_lang = LANG_EN;
static hangul_ime_t s_ime;
static int s_settings_cursor = 0;

// --- English keyboard grid (unchanged from before Korean support) ---
#define EN_GRID_COLS 7
#define EN_GRID_ROWS 4
static const char EN_GRID_DISPLAY[EN_GRID_ROWS][EN_GRID_COLS] = {
    {'a', 'b', 'c', 'd', 'e', 'f', 'g'},
    {'h', 'i', 'j', 'k', 'l', 'm', 'n'},
    {'o', 'p', 'q', 'r', 's', 't', 'u'},
    {'v', 'w', 'x', 'y', 'z', '_', '.'},
};
static const char EN_GRID_ACTUAL[EN_GRID_ROWS][EN_GRID_COLS] = {
    {'a', 'b', 'c', 'd', 'e', 'f', 'g'},
    {'h', 'i', 'j', 'k', 'l', 'm', 'n'},
    {'o', 'p', 'q', 'r', 's', 't', 'u'},
    {'v', 'w', 'x', 'y', 'z', ' ', '.'},
};
// Uppercase variant of the same grid (same layout/dimensions, just capital letters) -- selected
// via LANG_EN_UPPER rather than a shift button, since every physical button is already bound to
// something else (K1 backspace, K2 send/confirm, K3 language cycle, K4 settings).
static const char EN_GRID_DISPLAY_UPPER[EN_GRID_ROWS][EN_GRID_COLS] = {
    {'A', 'B', 'C', 'D', 'E', 'F', 'G'},
    {'H', 'I', 'J', 'K', 'L', 'M', 'N'},
    {'O', 'P', 'Q', 'R', 'S', 'T', 'U'},
    {'V', 'W', 'X', 'Y', 'Z', '_', '.'},
};
static const char EN_GRID_ACTUAL_UPPER[EN_GRID_ROWS][EN_GRID_COLS] = {
    {'A', 'B', 'C', 'D', 'E', 'F', 'G'},
    {'H', 'I', 'J', 'K', 'L', 'M', 'N'},
    {'O', 'P', 'Q', 'R', 'S', 'T', 'U'},
    {'V', 'W', 'X', 'Y', 'Z', ' ', '.'},
};
#define EN_CELL_W 30
#define EN_CELL_H 20
#define EN_SCALE 2

// --- Korean keyboard grid: one continuous 7-wide grid, consonants (19 cells) then vowels (21
// cells) back to back, 2 trailing cells unused. Indices 0-18 -> HANGUL_CONSONANTS, 19-39 ->
// HANGUL_VOWELS, 40-41 -> blank (skipped on select). ---
#define KO_GRID_COLS 7
#define KO_GRID_ROWS 6
#define KO_CELL_W 30
#define KO_CELL_H 16
#define KO_SCALE 1
#define KO_CELL_COUNT (KO_GRID_COLS * KO_GRID_ROWS)

static unsigned int ko_cell_codepoint(int index) {
    if (index < 19) return HANGUL_CONSONANTS[index];
    if (index < 40) return HANGUL_VOWELS[index - 19];
    return 0;
}

// --- Numeric/symbol keyboard grid: digits plus the punctuation a chat message most plausibly
// needs (not a full symbol set -- there's no room for that and still fit one screen). ---
#define NUM_GRID_COLS 5
#define NUM_GRID_ROWS 3
static const char NUM_GRID_DISPLAY[NUM_GRID_ROWS][NUM_GRID_COLS] = {
    {'1', '2', '3', '4', '5'},
    {'6', '7', '8', '9', '0'},
    {'-', '.', ',', '?', '!'},
};
#define NUM_CELL_W 42
#define NUM_CELL_H 20
#define NUM_SCALE 2

static int grid_rows(void) {
    if (s_lang == LANG_EN || s_lang == LANG_EN_UPPER) return EN_GRID_ROWS;
    if (s_lang == LANG_NUM) return NUM_GRID_ROWS;
    return KO_GRID_ROWS;
}
static int grid_cols(void) {
    if (s_lang == LANG_EN || s_lang == LANG_EN_UPPER) return EN_GRID_COLS;
    if (s_lang == LANG_NUM) return NUM_GRID_COLS;
    return KO_GRID_COLS;
}
static int cell_h(void) {
    if (s_lang == LANG_EN || s_lang == LANG_EN_UPPER) return EN_CELL_H;
    if (s_lang == LANG_NUM) return NUM_CELL_H;
    return KO_CELL_H;
}
static int grid_top(void) { return ST7789_HEIGHT - grid_rows() * cell_h(); }

#define TYPED_PREVIEW_Y (grid_top() - LINE_H - 2)
#define TRANSCRIPT_TOP (STATUS_BAR_H + 2)
#define TRANSCRIPT_BOTTOM (TYPED_PREVIEW_Y - 2)
#define MAX_TYPED_BYTES 96

// "You:" and the message share one line (not a label line + a separate text line) and there's
// just a 4px rule gap before "AI:" (not a whole blank LINE_H) -- doubling LINE_H to 16px for
// Hangul took roughly half the screen's remaining vertical budget, so the header chrome has to
// be as compact as possible to leave the AI reply (the part that actually matters) any room at
// all; see git log for the version of this layout that left AI_TEXT_MAX_ROWS at 0 (reply
// invisible) because it still assumed 8px lines' worth of slack.
#define YOU_LINE_Y (TRANSCRIPT_TOP)
#define AI_LABEL_Y (YOU_LINE_Y + LINE_H + 4)
#define AI_TEXT_Y (AI_LABEL_Y + LINE_H)
#define AI_TEXT_MAX_ROWS (((TRANSCRIPT_BOTTOM - AI_TEXT_Y) / LINE_H))

static char s_typed[MAX_TYPED_BYTES + 1] = "";
static size_t s_typed_len = 0;
static int s_cursor_row = 0, s_cursor_col = 0; // EN mode
static int s_ko_cursor = 0;                    // KO mode (linear index)
static char s_reply_buf[700];

// One-shot clock sync state: epoch_at_sync/boot_ms_at_sync let us free-run a live clock from a
// single SNTP fetch (no battery-backed RTC on this board to persist time across boots).
static bool s_time_synced = false;
static uint32_t s_epoch_at_sync = 0;
static uint32_t s_boot_ms_at_sync = 0;

// The network currently in use -- starts from wifi_config.h's compiled-in WIFI_SSID/PASSWORD,
// but overridden at boot if wifi_store_load() finds a network the Settings UI saved on a
// previous run. Kept as runtime state (not just the macros) so the WiFi-setup flow below can
// switch to it live, and so the info row/Settings screen always show whichever one is actually
// in use.
static char s_wifi_ssid[WIFI_STORE_SSID_MAX] = WIFI_SSID;
static char s_wifi_password[WIFI_STORE_PASSWORD_MAX] = WIFI_PASSWORD;
// Holds the SSID the user just typed in SCREEN_WIFI_SSID while they go on to type its password
// in SCREEN_WIFI_PASSWORD -- s_typed gets reused (and cleared) for each field in turn.
static char s_pending_ssid[WIFI_STORE_SSID_MAX] = "";
static bool s_wifi_result_ok = false;

static void clear_rect(int y0, int y1) {
    st7789_fill_rect(0, y0, ST7789_WIDTH, y1 - y0, COLOR_BG);
}

// Appends one UTF-8-encoded codepoint to `buf` (capacity `cap`, including the final NUL),
// returns false (unchanged) if it wouldn't fit.
static bool append_utf8(char *buf, size_t *len, size_t cap, unsigned int cp) {
    char enc[4];
    int n;
    if (cp < 0x80) { enc[0] = (char)cp; n = 1; }
    else if (cp < 0x800) {
        enc[0] = (char)(0xC0 | (cp >> 6)); enc[1] = (char)(0x80 | (cp & 0x3F)); n = 2;
    } else if (cp < 0x10000) {
        enc[0] = (char)(0xE0 | (cp >> 12));
        enc[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        enc[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        enc[0] = (char)(0xF0 | (cp >> 18));
        enc[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        enc[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        enc[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    if (*len + (size_t)n >= cap) return false;
    memcpy(buf + *len, enc, n);
    *len += n;
    buf[*len] = '\0';
    return true;
}

// Removes the last UTF-8 codepoint (1-4 bytes) from `buf`, not just the last raw byte -- a
// plain byte-level backspace would leave a truncated multi-byte sequence for Hangul text.
static void backspace_utf8(char *buf, size_t *len) {
    if (*len == 0) return;
    size_t i = *len - 1;
    while (i > 0 && ((unsigned char)buf[i] & 0xC0) == 0x80) i--; // skip continuation bytes
    *len = i;
    buf[i] = '\0';
}

// Cuts `text` (in place) so it never renders past `max_height_px` at `wrap_width_px`, adding
// "..." at the cut point -- pixel-accurate (via st7789_text_codepoint_advance) so it stays
// consistent with st7789_draw_text's own wrapping now that glyph width varies (8px ASCII vs
// 16px Hangul), instead of the old fixed-column-count estimate that could under/over-trim.
static void truncate_to_fit(char *text, int wrap_width_px, int max_height_px) {
    int cx = 0, cy = 0;
    const char *p = text;
    while (*p) {
        if (*p == '\n') { cx = 0; cy += LINE_H; p++; continue; }
        const char *next = p;
        unsigned int cp = st7789_text_utf8_next(&next);
        int w = st7789_text_codepoint_advance(cp, TEXT_SCALE);
        if (cx + w > wrap_width_px) { cx = 0; cy += LINE_H; }
        if (cy + LINE_H > max_height_px) {
            const char *ellipsis = "...";
            size_t cut = (size_t)(p - text);
            size_t room = cut > strlen(ellipsis) ? cut - strlen(ellipsis) : 0;
            memcpy(text + room, ellipsis, strlen(ellipsis) + 1);
            return;
        }
        cx += w;
        p = next;
    }
}

static void draw_transcript(void) {
    clear_rect(TRANSCRIPT_TOP, TRANSCRIPT_BOTTOM);
    const char *you_prefix = "You: ";
    st7789_draw_text(4, YOU_LINE_Y, you_prefix, TEXT_SCALE, COLOR_ACCENT_USER, COLOR_BG,
                      ST7789_WIDTH - 8);
    int prefix_w = (int)strlen(you_prefix) * 8 * TEXT_SCALE; // ASCII-only prefix, 8px/char
    // Truncates a COPY for display only -- s_typed itself must stay intact, since send_message()
    // still needs the full un-truncated text for the actual Gemini request and the log server.
    char you_display[MAX_TYPED_BYTES + 8];
    memcpy(you_display, s_typed, s_typed_len);
    you_display[s_typed_len] = '\0';
    truncate_to_fit(you_display, (ST7789_WIDTH - 8) - prefix_w, LINE_H);
    st7789_draw_text(4 + prefix_w, YOU_LINE_Y, you_display, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
                      (ST7789_WIDTH - 8) - prefix_w);

    st7789_fill_rect(4, AI_LABEL_Y - 3, ST7789_WIDTH - 8, 1, COLOR_KB_PANEL); // thin rule, not a
                                                                              // whole blank line
    st7789_draw_text(4, AI_LABEL_Y, "AI:", TEXT_SCALE, COLOR_ACCENT_AI, COLOR_BG,
                      ST7789_WIDTH - 8);
    truncate_to_fit(s_reply_buf, ST7789_WIDTH - 8, AI_TEXT_MAX_ROWS * LINE_H);
    st7789_draw_text(4, AI_TEXT_Y, s_reply_buf, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
                      ST7789_WIDTH - 8);
}

static bool s_mask_typed = false; // true while entering a WiFi password -- shows "*" per
                                  // character instead of the real text on a shared/visible LCD

static void draw_typed_preview(void) {
    clear_rect(TYPED_PREVIEW_Y, grid_top() - 1);
    char line[MAX_TYPED_BYTES + 16];
    if (s_mask_typed) {
        size_t len = 0;
        line[len++] = '>'; line[len++] = ' ';
        for (size_t i = 0; i < s_typed_len && len < sizeof(line) - 1; i++) line[len++] = '*';
        if (hangul_ime_preview_cp(&s_ime) != 0 && len < sizeof(line) - 1) line[len++] = '*';
        line[len] = '\0';
        st7789_draw_text(4, TYPED_PREVIEW_Y, line, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
                          ST7789_WIDTH - 8);
        return;
    }
    unsigned int preview_cp = (s_lang == LANG_KO) ? hangul_ime_preview_cp(&s_ime) : 0;
    if (preview_cp != 0) {
        size_t len = 0;
        snprintf(line, 3, "> ");
        len = 2;
        memcpy(line + len, s_typed, s_typed_len);
        len += s_typed_len;
        append_utf8(line, &len, sizeof(line), preview_cp);
    } else {
        snprintf(line, sizeof(line), "> %s", s_typed);
    }
    st7789_draw_text(4, TYPED_PREVIEW_Y, line, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
                      ST7789_WIDTH - 8);
}

static void draw_keyboard(void) {
    st7789_fill_rect(0, grid_top(), ST7789_WIDTH, ST7789_HEIGHT - grid_top(), COLOR_BG);
    if (s_lang == LANG_EN || s_lang == LANG_EN_UPPER) {
        const char (*display)[EN_GRID_COLS] = (s_lang == LANG_EN_UPPER) ? EN_GRID_DISPLAY_UPPER : EN_GRID_DISPLAY;
        for (int r = 0; r < EN_GRID_ROWS; r++) {
            for (int c = 0; c < EN_GRID_COLS; c++) {
                int x = c * EN_CELL_W, y = grid_top() + r * EN_CELL_H;
                bool is_cursor = (r == s_cursor_row && c == s_cursor_col);
                uint16_t bg = is_cursor ? COLOR_KB_SEL_BG : COLOR_KB_PANEL;
                uint16_t fg = is_cursor ? COLOR_KB_SEL_FG : COLOR_KB_TEXT;
                st7789_fill_rect(x + 1, y + 1, EN_CELL_W - 2, EN_CELL_H - 2, bg);
                char cell[2] = {display[r][c], '\0'};
                st7789_draw_text(x + 8, y + 3, cell, EN_SCALE, fg, bg, EN_CELL_W);
            }
        }
        return;
    }
    if (s_lang == LANG_NUM) {
        for (int r = 0; r < NUM_GRID_ROWS; r++) {
            for (int c = 0; c < NUM_GRID_COLS; c++) {
                int x = c * NUM_CELL_W, y = grid_top() + r * NUM_CELL_H;
                bool is_cursor = (r == s_cursor_row && c == s_cursor_col);
                uint16_t bg = is_cursor ? COLOR_KB_SEL_BG : COLOR_KB_PANEL;
                uint16_t fg = is_cursor ? COLOR_KB_SEL_FG : COLOR_KB_TEXT;
                st7789_fill_rect(x + 1, y + 1, NUM_CELL_W - 2, NUM_CELL_H - 2, bg);
                char cell[2] = {NUM_GRID_DISPLAY[r][c], '\0'};
                st7789_draw_text(x + 14, y + 3, cell, NUM_SCALE, fg, bg, NUM_CELL_W);
            }
        }
        return;
    }
    for (int i = 0; i < KO_CELL_COUNT; i++) {
        unsigned int cp = ko_cell_codepoint(i);
        int r = i / KO_GRID_COLS, c = i % KO_GRID_COLS;
        int x = c * KO_CELL_W, y = grid_top() + r * KO_CELL_H;
        bool is_cursor = (i == s_ko_cursor);
        uint16_t bg = is_cursor ? COLOR_KB_SEL_BG : COLOR_KB_PANEL;
        uint16_t fg = is_cursor ? COLOR_KB_SEL_FG : COLOR_KB_TEXT;
        st7789_fill_rect(x + 1, y + 1, KO_CELL_W - 2, KO_CELL_H - 2, bg);
        if (cp != 0) {
            char enc[4] = {0}; size_t len = 0;
            append_utf8(enc, &len, sizeof(enc), cp);
            st7789_draw_text(x + 7, y, enc, KO_SCALE, fg, bg, KO_CELL_W);
        }
    }
}

#define CHAR_SIZE 36 // near STATUS_MSG_H's full 40px, leaving a small margin -- as big as the
                     // persistent status-bar icon can get without growing the bar itself and
                     // eating into the already-tight AI reply text budget below it
#define CHAR_X (ST7789_WIDTH - CHAR_SIZE - 4)
#define CHAR_Y ((STATUS_MSG_H - CHAR_SIZE) / 2)
#define BIG_CHAR_SIZE 96 // the temporary "character pops up and talks" overlay shown over the
                          // transcript area after a reply -- 3x the status-bar icon, comfortably
                          // inside the 240x240 screen

// Remembered so the idle "mascot dozes off" timeout (main loop) can redraw just the small icon
// later -- both to go sleepy and to wake back up to whatever face was actually showing before,
// without repainting the whole status bar (which would also require re-deciding the label text).
static uint16_t s_current_status_color = 0;
static face_state_t s_current_face = FACE_IDLE;

static void set_status(uint16_t color, uint16_t text_color, const char *label, face_state_t face) {
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_MSG_H, color);
    // Label wraps to (CHAR_X - 16) instead of the full width -- the mascot lives in the status
    // bar's right edge, so the text must stay clear of it the same way the info row's SSID
    // already stays clear of overflowing into the transcript below it.
    st7789_draw_text(8, (STATUS_MSG_H - 8) / 2, label, TEXT_SCALE, text_color, color,
                      CHAR_X - 16);
    character_draw(CHAR_X, CHAR_Y, CHAR_SIZE, color, face);
    s_current_status_color = color;
    s_current_face = face;
}

// Always-visible WiFi signal strength + clock strip, separate from the colored status message
// above it so it doesn't get wiped out every time set_status() changes the main label.
// Remembers the last string it actually painted so a call with nothing new to show (most of
// them -- the clock only has minute resolution) is a no-op instead of an unconditional
// blank-then-redraw of the whole row, which is what made the display look like it was
// constantly flickering.
static char s_last_info_line[48] = "";

static void draw_info_row(void) {
    char line[48];
    int32_t rssi = 0;
    bool have_rssi = cyw43_wifi_get_rssi(&cyw43_state, &rssi) == 0;
    // cyw43_wifi_link_status() proved unreliable here (reported "down" even with a working
    // connection and a successful earlier NTP fetch) -- checking for a real DHCP-assigned IPv4
    // address on the default netif is the same check this firmware's boot log already uses
    // successfully to print "WiFi connected. IP: ...".
    bool linked = !ip4_addr_isany(netif_ip4_addr(netif_default));

    // Row is only 14px (one text line) -- a line that's too long would wrap onto the transcript
    // area below it, the exact bug AI replies hit before the layout fix. "%.14s" on the SSID
    // keeps the whole line bounded to a safe max width regardless of how long the real network
    // name is, instead of trusting every WiFi the board ever joins to have a short name.
    char wifi_part[40];
    if (!linked) {
        snprintf(wifi_part, sizeof(wifi_part), "WiFi: down");
    } else if (have_rssi) {
        // Real RSSI readings drift by a few dBm from ordinary radio noise even sitting still --
        // rounded to the nearest 4dBm bucket here so that noise alone doesn't keep producing a
        // "changed" string every 10s and defeating draw_info_row's whole point (this was the
        // actual remaining source of the screen still looking like it flickered at idle, after
        // the clock-only redraw was already fixed).
        int bucketed_rssi = ((int)rssi / 4) * 4;
        snprintf(wifi_part, sizeof(wifi_part), "%.14s %ddBm", s_wifi_ssid, bucketed_rssi);
    } else {
        snprintf(wifi_part, sizeof(wifi_part), "%.14s up", s_wifi_ssid);
    }

    char clock_part[8] = "--:--";
    if (s_time_synced) {
        uint32_t elapsed_s = (to_ms_since_boot(get_absolute_time()) - s_boot_ms_at_sync) / 1000;
        uint32_t now_epoch = s_epoch_at_sync + elapsed_s;
        uint32_t kst_seconds_of_day = (now_epoch + 9 * 3600) % 86400; // UTC+9, no DST in Korea
        snprintf(clock_part, sizeof(clock_part), "%02u:%02u",
                 (unsigned)(kst_seconds_of_day / 3600), (unsigned)((kst_seconds_of_day / 60) % 60));
    }
    snprintf(line, sizeof(line), "%s  %s", wifi_part, clock_part);
    if (strcmp(line, s_last_info_line) == 0) return; // nothing actually changed -- skip the
                                                       // wipe+redraw entirely
    st7789_fill_rect(0, STATUS_MSG_H, ST7789_WIDTH, INFO_ROW_H, COLOR_BG);
    st7789_draw_text(8, STATUS_MSG_H + 3, line, TEXT_SCALE, COLOR_TEXT_DIM, COLOR_BG,
                      ST7789_WIDTH - 16);
    strncpy(s_last_info_line, line, sizeof(s_last_info_line) - 1);
    s_last_info_line[sizeof(s_last_info_line) - 1] = '\0';
}

// Alternates which settled expression a successful reply ends on -- always FACE_HAPPY made the
// mascot feel static/lifeless across a long conversation, so every other reply winks instead.
static int s_happy_variant_counter = 0;

static void send_message(void) {
    if (s_lang == LANG_KO) {
        hangul_ime_result_t r = hangul_ime_finalize(&s_ime);
        for (int i = 0; i < r.n_finalized; i++) append_utf8(s_typed, &s_typed_len, sizeof(s_typed), r.finalized[i]);
    }
    draw_transcript(); // show "You: ..." immediately, AI side still blank from the previous turn
    set_status(COLOR_STATUS_BUSY, COLOR_STATUS_TEXT_DARK, "Asking Gemini...", FACE_SURPRISED);
    sleep_ms(250); // a quick "oh!" reaction to being asked something, before settling into the
                   // actual wait -- purely cosmetic, doesn't delay the request itself
    character_draw(CHAR_X, CHAR_Y, CHAR_SIZE, COLOR_STATUS_BUSY, FACE_THINKING);
    printf("\n--- asking Gemini: \"%s\" ---\n", s_typed);
    bool ok = gemini_chat(GEMINI_API_KEY, s_typed, s_reply_buf, sizeof(s_reply_buf));
    printf("%s: %s\n", ok ? "reply" : "error", s_reply_buf);

    if (ok) {
        draw_transcript(); // show the reply text before the character pops up to "talk" about it
        int popup_cx = ST7789_WIDTH / 2, popup_cy = (STATUS_BAR_H + ST7789_HEIGHT) / 2;
        character_big_talk_popup(popup_cx, popup_cy, BIG_CHAR_SIZE, COLOR_BG);
        // Blank the popup's exact box back to background FIRST, before any of the targeted
        // partial redraws below -- those each own a specific y-range (status bar, info row,
        // transcript, typed-preview, keyboard) with a couple of 1-2px seams between them that
        // none of them individually clear, and the popup's circle painted right through those
        // seams too. Wiping the whole box uniformly here means every such seam ends up as the
        // correct plain background instead of a thin leftover line from the popup.
        st7789_fill_rect(popup_cx - BIG_CHAR_SIZE / 2, popup_cy - BIG_CHAR_SIZE / 2, BIG_CHAR_SIZE,
                          BIG_CHAR_SIZE, COLOR_BG);
        // The popup overlaid the status bar, info row, part of the transcript, and part of the
        // keyboard -- all of that needs a real redraw now, not just the small status-bar icon.
        face_state_t settle = (s_happy_variant_counter++ % 2 == 0) ? FACE_HAPPY : FACE_WINK;
        set_status(COLOR_STATUS_READY, COLOR_STATUS_TEXT_DARK, "AiChat - ready", settle);
        s_last_info_line[0] = '\0'; // the popup wiped this row's actual pixels too
        draw_info_row();
        // The popup (y 99-195 at its current position/size) fully covers the typed-preview
        // line's row (y 140-160, between TRANSCRIPT_BOTTOM and grid_top()) -- draw_transcript()
        // and draw_keyboard() below don't touch that gap, so without this call leftover popup
        // pixels sat there uncleared after every successful reply.
        draw_typed_preview();
        draw_transcript();
        draw_keyboard();
        bool logged = log_message(LOG_SERVER_URL, LOG_SERVER_TOKEN, "user", s_typed) &&
                      log_message(LOG_SERVER_URL, LOG_SERVER_TOKEN, "ai", s_reply_buf);
        printf("log: %s\n", logged ? "ok" : "failed (conversation still shown on screen)");
    } else {
        set_status(COLOR_STATUS_ERROR, COLOR_STATUS_TEXT_DARK, "AiChat - error", FACE_SAD);
        draw_info_row();
        draw_transcript();
    }

    s_typed_len = 0;
    s_typed[0] = '\0';
    draw_typed_preview();
}

// --- Settings screen ---
#define SETTINGS_ITEM_LANGUAGE 0
#define SETTINGS_ITEM_WIFI_NETWORK 1
#define SETTINGS_ITEM_RESYNC_TIME 2
#define SETTINGS_ITEM_CLEAR_CHAT 3
#define SETTINGS_ITEM_BACK 4
#define SETTINGS_ITEM_COUNT 5

static char s_settings_note[32] = ""; // transient feedback for an action item, e.g. after Resync

static void draw_settings(void) {
    st7789_fill_screen(COLOR_BG);
    st7789_draw_text(8, 12, "Settings", TEXT_SCALE, COLOR_ACCENT_USER, COLOR_BG, ST7789_WIDTH - 16);

    // Read-only info block (not a selectable item): which network this board is actually on,
    // and its IP -- the whole point of this addition is "how do I know what it's connected to".
    char wifi_line[40];
    bool linked = !ip4_addr_isany(netif_ip4_addr(netif_default));
    if (linked) {
        snprintf(wifi_line, sizeof(wifi_line), "WiFi: %.14s", s_wifi_ssid);
    } else {
        snprintf(wifi_line, sizeof(wifi_line), "WiFi: not connected");
    }
    char ip_line[32];
    snprintf(ip_line, sizeof(ip_line), "IP: %s",
             linked ? ip4addr_ntoa(netif_ip4_addr(netif_default)) : "--");
    st7789_draw_text(8, 32, wifi_line, TEXT_SCALE, COLOR_TEXT_DIM, COLOR_BG, ST7789_WIDTH - 16);
    st7789_draw_text(8, 44, ip_line, TEXT_SCALE, COLOR_TEXT_DIM, COLOR_BG, ST7789_WIDTH - 16);

    char lang_line[32];
    const char *lang_name;
    switch (s_lang) {
    case LANG_EN: lang_name = "English"; break;
    case LANG_EN_UPPER: lang_name = "English (CAPS)"; break;
    case LANG_NUM: lang_name = "Numeric"; break;
    case LANG_KO: default: lang_name = "Korean"; break;
    }
    snprintf(lang_line, sizeof(lang_line), "Keyboard: %s", lang_name);
    const char *items[SETTINGS_ITEM_COUNT] = {
        lang_line, "WiFi network", "Resync time", "Clear chat", "Back"};
    for (int i = 0; i < SETTINGS_ITEM_COUNT; i++) {
        int y = 64 + i * 24;
        bool sel = (i == s_settings_cursor);
        uint16_t bg = sel ? COLOR_KB_SEL_BG : COLOR_BG;
        uint16_t fg = sel ? COLOR_KB_SEL_FG : COLOR_KB_TEXT;
        st7789_fill_rect(4, y - 2, ST7789_WIDTH - 8, 20, bg);
        st7789_draw_text(10, y, items[i], TEXT_SCALE, fg, bg, ST7789_WIDTH - 20);
    }
    // Generic feedback line for whichever action item was just triggered (not tied to a specific
    // row -- Resync and Clear Chat both report through here, so the message always lands next to
    // the action that produced it instead of bleeding into an unrelated row's label).
    if (s_settings_note[0]) {
        st7789_draw_text(10, 64 + SETTINGS_ITEM_COUNT * 24 + 4, s_settings_note, TEXT_SCALE,
                          COLOR_ACCENT_AI, COLOR_BG, ST7789_WIDTH - 20);
    }
    st7789_draw_text(8, ST7789_HEIGHT - 20, "UP/DOWN select, CENTER choose, K4 back",
                      TEXT_SCALE, COLOR_TEXT_DIM, COLOR_BG, ST7789_WIDTH - 16);
}

static void enter_settings(void) {
    s_screen = SCREEN_SETTINGS;
    s_settings_cursor = 0;
    s_settings_note[0] = '\0';
    draw_settings();
}

static void exit_settings(void) {
    s_screen = SCREEN_CHAT;
    st7789_fill_screen(COLOR_BG);
    set_status(COLOR_STATUS_READY, COLOR_STATUS_TEXT_DARK, "AiChat - ready", FACE_IDLE);
    s_last_info_line[0] = '\0'; // the fill_screen above actually wiped this row's pixels, so
                                // draw_info_row's "unchanged, skip redraw" cache must not think
                                // the old text is still on screen
    draw_info_row();
    draw_transcript();
    draw_typed_preview();
    draw_keyboard();
}

// --- WiFi network setup: Settings -> WiFi network -> type SSID -> type password -> connect ---

static void enter_wifi_ssid(void) {
    s_screen = SCREEN_WIFI_SSID;
    s_mask_typed = false;
    // Pre-fill with the currently-in-use SSID so the common case (fixing a typo, or just
    // confirming the existing network) doesn't require retyping it from scratch.
    strncpy(s_typed, s_wifi_ssid, MAX_TYPED_BYTES);
    s_typed[MAX_TYPED_BYTES] = '\0';
    s_typed_len = strlen(s_typed);
    s_cursor_row = s_cursor_col = 0;
    s_ko_cursor = 0;
    hangul_ime_reset(&s_ime);
    s_lang = LANG_EN; // SSIDs/passwords are ASCII; no reason to default to the Hangul grid here
    st7789_fill_screen(COLOR_BG);
    st7789_draw_text(8, 12, "WiFi network name:", TEXT_SCALE, COLOR_ACCENT_USER, COLOR_BG,
                      ST7789_WIDTH - 16);
    draw_typed_preview();
    draw_keyboard();
}

static void enter_wifi_password(void) {
    strncpy(s_pending_ssid, s_typed, WIFI_STORE_SSID_MAX - 1);
    s_pending_ssid[WIFI_STORE_SSID_MAX - 1] = '\0';
    s_screen = SCREEN_WIFI_PASSWORD;
    s_mask_typed = true;
    s_typed_len = 0;
    s_typed[0] = '\0';
    s_cursor_row = s_cursor_col = 0;
    s_ko_cursor = 0;
    hangul_ime_reset(&s_ime);
    st7789_fill_screen(COLOR_BG);
    st7789_draw_text(8, 12, "WiFi password:", TEXT_SCALE, COLOR_ACCENT_USER, COLOR_BG,
                      ST7789_WIDTH - 16);
    draw_typed_preview();
    draw_keyboard();
}

static void draw_wifi_result(void) {
    st7789_fill_screen(COLOR_BG);
    st7789_draw_text(8, 12, s_wifi_result_ok ? "Connected!" : "Connect failed", TEXT_SCALE,
                      s_wifi_result_ok ? COLOR_STATUS_READY : COLOR_STATUS_ERROR, COLOR_BG,
                      ST7789_WIDTH - 16);
    char line[40];
    if (s_wifi_result_ok) {
        snprintf(line, sizeof(line), "Saved. IP: %s", ip4addr_ntoa(netif_ip4_addr(netif_default)));
    } else {
        snprintf(line, sizeof(line), "Not saved. Check SSID/password.");
    }
    st7789_draw_text(8, 32, line, TEXT_SCALE, COLOR_TEXT_DIM, COLOR_BG, ST7789_WIDTH - 16);
    st7789_draw_text(8, ST7789_HEIGHT - 20, "Any button to continue", TEXT_SCALE, COLOR_TEXT_DIM,
                      COLOR_BG, ST7789_WIDTH - 16);
}

// Blocks for up to 20s (same as the boot-time connect call) -- fine here since this only runs
// from a dedicated "confirm WiFi password" button press, not mid-conversation.
static void attempt_wifi_connect_and_save(void) {
    char new_password[WIFI_STORE_PASSWORD_MAX];
    strncpy(new_password, s_typed, WIFI_STORE_PASSWORD_MAX - 1);
    new_password[WIFI_STORE_PASSWORD_MAX - 1] = '\0';
    s_mask_typed = false;

    st7789_fill_screen(COLOR_BG);
    st7789_draw_text(8, 12, "Connecting...", TEXT_SCALE, COLOR_STATUS_BUSY, COLOR_BG,
                      ST7789_WIDTH - 16);
    char line[48];
    snprintf(line, sizeof(line), "%.20s", s_pending_ssid);
    st7789_draw_text(8, 32, line, TEXT_SCALE, COLOR_TEXT_DIM, COLOR_BG, ST7789_WIDTH - 16);

    int err = cyw43_arch_wifi_connect_timeout_ms(s_pending_ssid, new_password,
                                                  CYW43_AUTH_WPA2_AES_PSK, 20000);
    s_wifi_result_ok = (err == 0);
    if (s_wifi_result_ok) {
        strncpy(s_wifi_ssid, s_pending_ssid, WIFI_STORE_SSID_MAX - 1);
        s_wifi_ssid[WIFI_STORE_SSID_MAX - 1] = '\0';
        strncpy(s_wifi_password, new_password, WIFI_STORE_PASSWORD_MAX - 1);
        s_wifi_password[WIFI_STORE_PASSWORD_MAX - 1] = '\0';
        wifi_store_save(s_wifi_ssid, s_wifi_password);
    }
    s_screen = SCREEN_WIFI_RESULT;
    draw_wifi_result();
}

// Shared by the chat screen and the WiFi SSID/password entry screens -- everything about
// navigating the on-screen keyboard and editing s_typed is identical between them; only what
// happens on K2 (send a message vs. confirm a field) differs, handled by each caller.
static void handle_keyboard_nav(bool up_edge, bool down_edge, bool left_edge, bool right_edge,
                                 bool center_edge, bool k1_edge, bool k3_edge) {
    if (k3_edge) {
        switch (s_lang) {
        case LANG_EN: s_lang = LANG_EN_UPPER; break;
        case LANG_EN_UPPER: s_lang = LANG_NUM; break;
        case LANG_NUM: s_lang = LANG_KO; break;
        case LANG_KO: default: s_lang = LANG_EN; break;
        }
        s_cursor_row = 0;
        s_cursor_col = 0;
        hangul_ime_reset(&s_ime);
        draw_keyboard();
        draw_typed_preview();
    }
    if (s_lang == LANG_EN || s_lang == LANG_EN_UPPER) {
        const char (*actual)[EN_GRID_COLS] = (s_lang == LANG_EN_UPPER) ? EN_GRID_ACTUAL_UPPER : EN_GRID_ACTUAL;
        if (up_edge) s_cursor_row = (s_cursor_row - 1 + EN_GRID_ROWS) % EN_GRID_ROWS;
        if (down_edge) s_cursor_row = (s_cursor_row + 1) % EN_GRID_ROWS;
        if (left_edge) s_cursor_col = (s_cursor_col - 1 + EN_GRID_COLS) % EN_GRID_COLS;
        if (right_edge) s_cursor_col = (s_cursor_col + 1) % EN_GRID_COLS;
        if (center_edge && s_typed_len < MAX_TYPED_BYTES) {
            s_typed[s_typed_len++] = actual[s_cursor_row][s_cursor_col];
            s_typed[s_typed_len] = '\0';
        }
        if (k1_edge && s_typed_len > 0) s_typed[--s_typed_len] = '\0';
    } else if (s_lang == LANG_NUM) {
        if (up_edge) s_cursor_row = (s_cursor_row - 1 + NUM_GRID_ROWS) % NUM_GRID_ROWS;
        if (down_edge) s_cursor_row = (s_cursor_row + 1) % NUM_GRID_ROWS;
        if (left_edge) s_cursor_col = (s_cursor_col - 1 + NUM_GRID_COLS) % NUM_GRID_COLS;
        if (right_edge) s_cursor_col = (s_cursor_col + 1) % NUM_GRID_COLS;
        if (center_edge && s_typed_len < MAX_TYPED_BYTES) {
            s_typed[s_typed_len++] = NUM_GRID_DISPLAY[s_cursor_row][s_cursor_col];
            s_typed[s_typed_len] = '\0';
        }
        if (k1_edge && s_typed_len > 0) s_typed[--s_typed_len] = '\0';
    } else {
        if (up_edge) s_ko_cursor = (s_ko_cursor - KO_GRID_COLS + KO_CELL_COUNT) % KO_CELL_COUNT;
        if (down_edge) s_ko_cursor = (s_ko_cursor + KO_GRID_COLS) % KO_CELL_COUNT;
        if (left_edge) s_ko_cursor = (s_ko_cursor - 1 + KO_CELL_COUNT) % KO_CELL_COUNT;
        if (right_edge) s_ko_cursor = (s_ko_cursor + 1) % KO_CELL_COUNT;
        if (center_edge) {
            unsigned int cp = ko_cell_codepoint(s_ko_cursor);
            if (cp != 0) {
                hangul_ime_result_t r = (s_ko_cursor < 19)
                    ? hangul_ime_input_consonant(&s_ime, s_ko_cursor)
                    : hangul_ime_input_vowel(&s_ime, s_ko_cursor - 19);
                for (int i = 0; i < r.n_finalized; i++)
                    append_utf8(s_typed, &s_typed_len, sizeof(s_typed), r.finalized[i]);
            }
        }
        if (k1_edge) {
            if (!hangul_ime_backspace(&s_ime)) backspace_utf8(s_typed, &s_typed_len);
        }
    }
    if (up_edge || down_edge || left_edge || right_edge) draw_keyboard();
    if (center_edge || k1_edge) draw_typed_preview();
}

int main(void) {
    stdio_init_all();
    sleep_ms(3000);
    printf("AiChat Gemini chat demo booting (RP2040 + CYW43, needs WiFi)\n");

    // cyw43_arch_init() must run before st7789_init()/buttons_init() in this particular build
    // (the combination of this project's bigger lwipopts.h -- TCP_WND=32768 for TLS -- and the
    // mbedtls/altcp_tls linkage): calling the display/button init first reliably hung the board
    // completely silent before any WiFi code ran at all, confirmed by bisection (see the git log
    // for this file). firmware/llm/ and firmware/main/ don't have this constraint and keep
    // display-first, so this ordering is specific to this firmware only.
    if (cyw43_arch_init()) {
        printf("cyw43_arch_init failed\n");
        while (true) sleep_ms(1000);
    }
    cyw43_arch_enable_sta_mode();
    if (wifi_store_load(s_wifi_ssid, s_wifi_password)) {
        printf("Using saved WiFi network '%s' (from Settings, not wifi_config.h)\n", s_wifi_ssid);
    }
    printf("Connecting to SSID '%s'...\n", s_wifi_ssid);
    int err = cyw43_arch_wifi_connect_timeout_ms(s_wifi_ssid, s_wifi_password,
                                                  CYW43_AUTH_WPA2_AES_PSK, 20000);
    if (err != 0) {
        printf("WiFi connect failed: %d\n", err);
    } else {
        printf("WiFi connected. IP: %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
        uint32_t epoch;
        if (ntp_fetch_epoch("pool.ntp.org", &epoch)) {
            s_epoch_at_sync = epoch;
            s_boot_ms_at_sync = to_ms_since_boot(get_absolute_time());
            s_time_synced = true;
            printf("NTP sync ok, epoch=%u\n", (unsigned)epoch);
        } else {
            printf("NTP sync failed (clock will show --:--)\n");
        }
    }

    st7789_init();
    buttons_init();
    hangul_ime_reset(&s_ime);
    st7789_fill_screen(COLOR_BG);
    set_status(err == 0 ? COLOR_STATUS_READY : COLOR_STATUS_ERROR, COLOR_STATUS_TEXT_DARK,
               err == 0 ? "AiChat - ready" : "AiChat - no WiFi",
               err == 0 ? FACE_IDLE : FACE_SAD);
    draw_info_row();
    s_reply_buf[0] = '\0';
    draw_transcript();
    draw_typed_preview();
    draw_keyboard();
    // A failed boot-time connect is no longer a dead end: K4 -> Settings -> WiFi network lets
    // the user fix a wrong SSID/password without reflashing, so the main loop keeps running
    // either way (sending a chat message will just fail cleanly if there's really no network).

    bool last_up = false, last_down = false, last_left = false, last_right = false;
    bool last_center = false, last_k1 = false, last_k2 = false, last_k3 = false, last_k4 = false;
    uint32_t last_info_update_ms = to_ms_since_boot(get_absolute_time());
    // If nobody touches a button for a while on the chat screen, the mascot dozes off -- purely
    // cosmetic (doesn't affect anything else), reset on any button edge below.
    uint32_t last_activity_ms = to_ms_since_boot(get_absolute_time());
    bool is_sleepy = false;
    #define IDLE_SLEEPY_MS 20000
    while (true) {
        bool up = button_pressed(BTN_UP);
        bool down = button_pressed(BTN_DOWN);
        bool left = button_pressed(BTN_LEFT);
        bool right = button_pressed(BTN_RIGHT);
        bool center = button_pressed(BTN_CENTER);
        bool k1 = button_pressed(BTN_K1);
        bool k2 = button_pressed(BTN_K2);
        bool k3 = button_pressed(BTN_K3);
        bool k4 = button_pressed(BTN_K4);

        bool up_edge = up && !last_up;
        bool down_edge = down && !last_down;
        bool left_edge = left && !last_left;
        bool right_edge = right && !last_right;
        bool center_edge = center && !last_center;
        bool k1_edge = k1 && !last_k1;
        bool k2_edge = k2 && !last_k2;
        bool k3_edge = k3 && !last_k3;
        bool k4_edge = k4 && !last_k4;

        if (s_screen == SCREEN_WIFI_RESULT) {
            // Any button dismisses the connect-result screen back to Settings.
            if (up_edge || down_edge || left_edge || right_edge || center_edge || k1_edge ||
                k2_edge || k3_edge || k4_edge) {
                enter_settings();
            }
        } else if (s_screen == SCREEN_WIFI_SSID || s_screen == SCREEN_WIFI_PASSWORD) {
            if (k4_edge) {
                enter_settings(); // cancel back out without connecting
            } else {
                handle_keyboard_nav(up_edge, down_edge, left_edge, right_edge, center_edge,
                                     k1_edge, k3_edge);
                if (k2_edge && s_typed_len > 0) {
                    if (s_screen == SCREEN_WIFI_SSID) enter_wifi_password();
                    else attempt_wifi_connect_and_save();
                }
            }
        } else if (k4_edge) {
            if (s_screen == SCREEN_CHAT) enter_settings(); else exit_settings();
        } else if (s_screen == SCREEN_SETTINGS) {
            if (up_edge) s_settings_cursor = (s_settings_cursor - 1 + SETTINGS_ITEM_COUNT) % SETTINGS_ITEM_COUNT;
            if (down_edge) s_settings_cursor = (s_settings_cursor + 1) % SETTINGS_ITEM_COUNT;
            if (center_edge) {
                if (s_settings_cursor == SETTINGS_ITEM_LANGUAGE) {
                    switch (s_lang) {
                    case LANG_EN: s_lang = LANG_EN_UPPER; break;
                    case LANG_EN_UPPER: s_lang = LANG_NUM; break;
                    case LANG_NUM: s_lang = LANG_KO; break;
                    case LANG_KO: default: s_lang = LANG_EN; break;
                    }
                    hangul_ime_reset(&s_ime);
                } else if (s_settings_cursor == SETTINGS_ITEM_WIFI_NETWORK) {
                    enter_wifi_ssid();
                } else if (s_settings_cursor == SETTINGS_ITEM_RESYNC_TIME) {
                    uint32_t epoch;
                    if (ntp_fetch_epoch("pool.ntp.org", &epoch)) {
                        s_epoch_at_sync = epoch;
                        s_boot_ms_at_sync = to_ms_since_boot(get_absolute_time());
                        s_time_synced = true;
                        snprintf(s_settings_note, sizeof(s_settings_note), "Resync: synced");
                    } else {
                        snprintf(s_settings_note, sizeof(s_settings_note), "Resync: failed");
                    }
                } else if (s_settings_cursor == SETTINGS_ITEM_CLEAR_CHAT) {
                    s_reply_buf[0] = '\0';
                    s_typed_len = 0;
                    s_typed[0] = '\0';
                    hangul_ime_reset(&s_ime);
                    snprintf(s_settings_note, sizeof(s_settings_note), "Chat cleared");
                } else if (s_settings_cursor == SETTINGS_ITEM_BACK) {
                    exit_settings();
                }
            }
            if (up_edge || down_edge || center_edge) {
                if (s_screen == SCREEN_SETTINGS) draw_settings(); // center on BACK/WiFi already switched screens
            }
        } else {
            // SCREEN_CHAT
            handle_keyboard_nav(up_edge, down_edge, left_edge, right_edge, center_edge, k1_edge,
                                 k3_edge);
            if (k2_edge && (s_typed_len > 0 || hangul_ime_preview_cp(&s_ime) != 0)) {
                send_message();
            }
        }

        last_up = up; last_down = down; last_left = left; last_right = right;
        last_center = center; last_k1 = k1; last_k2 = k2; last_k3 = k3; last_k4 = k4;

        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        bool any_edge = up_edge || down_edge || left_edge || right_edge || center_edge ||
                        k1_edge || k2_edge || k3_edge || k4_edge;
        if (any_edge) {
            last_activity_ms = now_ms;
            if (is_sleepy) {
                is_sleepy = false;
                if (s_screen == SCREEN_CHAT)
                    character_draw(CHAR_X, CHAR_Y, CHAR_SIZE, s_current_status_color, s_current_face);
            }
        } else if (!is_sleepy && s_screen == SCREEN_CHAT &&
                   now_ms - last_activity_ms >= IDLE_SLEEPY_MS) {
            is_sleepy = true;
            character_draw(CHAR_X, CHAR_Y, CHAR_SIZE, s_current_status_color, FACE_SLEEPY);
        }
        // The clock only has minute resolution (HH:MM, see draw_info_row) -- redrawing every
        // 1000ms was wiping this whole row to the background color and repainting identical
        // text 59 times out of every 60, which is exactly what showed up as the screen
        // "flickering": a full-width blank-then-redraw the user could see happening once a
        // second, all the time, for no visible benefit. A 10s interval alone wasn't enough
        // (still flickered) because real RSSI readings drift by a few dBm from ordinary radio
        // noise even sitting still, so the "did the text change" check kept finding a change
        // every single cycle anyway -- RSSI is now bucketed to 4dBm steps (see above) *and* this
        // interval is widened to match the clock's actual 60s resolution, so a redraw is now
        // only even attempted once a minute, not six times as often.
        if (s_screen == SCREEN_CHAT && now_ms - last_info_update_ms >= 60000) {
            draw_info_row();
            last_info_update_ms = now_ms;
        }

        cyw43_arch_poll();
        sleep_ms(30);
    }
}
