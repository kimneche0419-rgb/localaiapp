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
#include "st7789.h"
#include "st7789_text.h"
#include "buttons.h"

#define STATUS_BAR_H 40
#define TEXT_SCALE 1
#define LINE_H (8 * TEXT_SCALE)

// Color palette -- dark indigo background instead of pure black, a distinct accent color for
// "You" vs "AI" labels instead of everything being flat white-on-black, and keyboard cells drawn
// as visibly separate inset panels instead of touching edge-to-edge blocks.
#define COLOR_BG          ST7789_RGB565(16, 16, 30)
#define COLOR_ACCENT_USER ST7789_RGB565(90, 190, 255)
#define COLOR_ACCENT_AI   ST7789_RGB565(140, 255, 170)
#define COLOR_TEXT_BODY   ST7789_RGB565(225, 225, 235)
#define COLOR_KB_PANEL    ST7789_RGB565(35, 35, 58)
#define COLOR_KB_TEXT     ST7789_RGB565(210, 210, 225)
#define COLOR_KB_SEL_BG   ST7789_RGB565(255, 195, 60)
#define COLOR_KB_SEL_FG   ST7789_RGB565(25, 20, 10)
#define COLOR_STATUS_READY ST7789_RGB565(70, 210, 130)
#define COLOR_STATUS_BUSY  ST7789_RGB565(255, 190, 50)
#define COLOR_STATUS_ERROR ST7789_RGB565(255, 95, 95)
#define COLOR_STATUS_TEXT_DARK ST7789_RGB565(20, 20, 20)
#define COLOR_STATUS_TEXT_LIGHT ST7789_RGB565(245, 245, 245)

#define GRID_COLS 7
#define GRID_ROWS 4
static const char GRID_DISPLAY[GRID_ROWS][GRID_COLS] = {
    {'a', 'b', 'c', 'd', 'e', 'f', 'g'},
    {'h', 'i', 'j', 'k', 'l', 'm', 'n'},
    {'o', 'p', 'q', 'r', 's', 't', 'u'},
    {'v', 'w', 'x', 'y', 'z', '_', '.'},
};
static const char GRID_ACTUAL[GRID_ROWS][GRID_COLS] = {
    {'a', 'b', 'c', 'd', 'e', 'f', 'g'},
    {'h', 'i', 'j', 'k', 'l', 'm', 'n'},
    {'o', 'p', 'q', 'r', 's', 't', 'u'},
    {'v', 'w', 'x', 'y', 'z', ' ', '.'},
};
#define GRID_CELL_W 30
#define GRID_CELL_H 20
#define GRID_SCALE 2
#define GRID_TOP (ST7789_HEIGHT - GRID_ROWS * GRID_CELL_H)
#define TYPED_PREVIEW_Y (GRID_TOP - LINE_H - 2)
#define TRANSCRIPT_TOP (STATUS_BAR_H + 2)
#define TRANSCRIPT_BOTTOM (TYPED_PREVIEW_Y - 2)
#define MAX_TYPED_CHARS 48

// Fixed split of the transcript area: 2 rows for the user's message (plenty for 48 typed
// chars), 1 blank row as a gap, the rest for the AI's reply -- no more scrolling/eviction logic
// needed now that only the latest turn is ever shown (see git log for why that changed).
#define MAX_COLS ((ST7789_WIDTH - 8) / (8 * TEXT_SCALE) - 1)
#define YOU_LABEL_Y (TRANSCRIPT_TOP)
#define YOU_TEXT_Y (YOU_LABEL_Y + LINE_H)
#define AI_LABEL_Y (YOU_TEXT_Y + 2 * LINE_H + LINE_H)
#define AI_TEXT_Y (AI_LABEL_Y + LINE_H)
#define AI_TEXT_MAX_ROWS (((TRANSCRIPT_BOTTOM - AI_TEXT_Y) / LINE_H))

static char s_typed[MAX_TYPED_CHARS + 1] = "";
static size_t s_typed_len = 0;
static int s_cursor_row = 0, s_cursor_col = 0;
static char s_reply_buf[700];

static void clear_rect(int y0, int y1) {
    st7789_fill_rect(0, y0, ST7789_WIDTH, y1 - y0, COLOR_BG);
}

// Cuts `text` (in place) so it never wraps past `max_rows` lines at `max_cols` columns, adding
// "..." at the cut point -- replaces the old scrollback-eviction trim now that only one fixed-
// size block of text (the AI reply) ever needs bounding, not a growing multi-entry log.
static void truncate_to_rows(char *text, int max_cols, int max_rows) {
    int row = 0, col = 0;
    for (char *p = text; *p; p++) {
        if (*p == '\n') { row++; col = 0; continue; }
        col++;
        if (col >= max_cols) { row++; col = 0; }
        if (row >= max_rows) {
            const char *ellipsis = "...";
            size_t room = p - text;
            size_t cut = room > strlen(ellipsis) ? room - strlen(ellipsis) : 0;
            memcpy(text + cut, ellipsis, strlen(ellipsis) + 1);
            return;
        }
    }
}

static void draw_transcript(void) {
    clear_rect(TRANSCRIPT_TOP, TRANSCRIPT_BOTTOM);
    st7789_draw_text(4, YOU_LABEL_Y, "You:", TEXT_SCALE, COLOR_ACCENT_USER, COLOR_BG,
                      ST7789_WIDTH - 8);
    st7789_draw_text(4, YOU_TEXT_Y, s_typed, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
                      ST7789_WIDTH - 8);
    st7789_draw_text(4, AI_LABEL_Y, "AI:", TEXT_SCALE, COLOR_ACCENT_AI, COLOR_BG,
                      ST7789_WIDTH - 8);
    truncate_to_rows(s_reply_buf, MAX_COLS, AI_TEXT_MAX_ROWS);
    st7789_draw_text(4, AI_TEXT_Y, s_reply_buf, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
                      ST7789_WIDTH - 8);
}

static void draw_typed_preview(void) {
    clear_rect(TYPED_PREVIEW_Y, GRID_TOP - 1);
    char line[MAX_TYPED_CHARS + 8];
    snprintf(line, sizeof(line), "> %s", s_typed);
    st7789_draw_text(4, TYPED_PREVIEW_Y, line, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
                      ST7789_WIDTH - 8);
}

static void draw_keyboard(void) {
    st7789_fill_rect(0, GRID_TOP, ST7789_WIDTH, GRID_ROWS * GRID_CELL_H, COLOR_BG);
    for (int r = 0; r < GRID_ROWS; r++) {
        for (int c = 0; c < GRID_COLS; c++) {
            int x = c * GRID_CELL_W;
            int y = GRID_TOP + r * GRID_CELL_H;
            bool is_cursor = (r == s_cursor_row && c == s_cursor_col);
            uint16_t bg = is_cursor ? COLOR_KB_SEL_BG : COLOR_KB_PANEL;
            uint16_t fg = is_cursor ? COLOR_KB_SEL_FG : COLOR_KB_TEXT;
            // Inset by 1px on each side so cells read as separate buttons with a visible gap,
            // not one solid edge-to-edge block.
            st7789_fill_rect(x + 1, y + 1, GRID_CELL_W - 2, GRID_CELL_H - 2, bg);
            char cell[2] = {GRID_DISPLAY[r][c], '\0'};
            st7789_draw_text(x + 8, y + 3, cell, GRID_SCALE, fg, bg, GRID_CELL_W);
        }
    }
}

static void set_status(uint16_t color, uint16_t text_color, const char *label) {
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, color);
    st7789_draw_text(8, (STATUS_BAR_H - 8) / 2, label, TEXT_SCALE, text_color, color,
                      ST7789_WIDTH - 16);
}

static void send_message(void) {
    draw_transcript(); // show "You: ..." immediately, AI side still blank from the previous turn
    set_status(COLOR_STATUS_BUSY, COLOR_STATUS_TEXT_DARK, "Asking Gemini...");
    printf("\n--- asking Gemini: \"%s\" ---\n", s_typed);
    bool ok = gemini_chat(GEMINI_API_KEY, s_typed, s_reply_buf, sizeof(s_reply_buf));
    printf("%s: %s\n", ok ? "reply" : "error", s_reply_buf);
    set_status(ok ? COLOR_STATUS_READY : COLOR_STATUS_ERROR, COLOR_STATUS_TEXT_DARK,
               ok ? "AiChat - ready" : "AiChat - error");

    draw_transcript();

    if (ok) {
        bool logged = log_message(LOG_SERVER_URL, LOG_SERVER_TOKEN, "user", s_typed) &&
                      log_message(LOG_SERVER_URL, LOG_SERVER_TOKEN, "ai", s_reply_buf);
        printf("log: %s\n", logged ? "ok" : "failed (conversation still shown on screen)");
    }

    s_typed_len = 0;
    s_typed[0] = '\0';
    draw_typed_preview();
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
    printf("Connecting to SSID '%s'...\n", WIFI_SSID);
    int err = cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD,
                                                  CYW43_AUTH_WPA2_AES_PSK, 20000);
    if (err != 0) {
        printf("WiFi connect failed: %d\n", err);
    } else {
        printf("WiFi connected. IP: %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
    }

    st7789_init();
    buttons_init();
    st7789_fill_screen(COLOR_BG);
    set_status(err == 0 ? COLOR_STATUS_READY : COLOR_STATUS_ERROR, COLOR_STATUS_TEXT_DARK,
               err == 0 ? "AiChat - ready" : "AiChat - no WiFi");
    s_reply_buf[0] = '\0';
    draw_transcript();
    draw_typed_preview();
    draw_keyboard();
    if (err != 0) {
        while (true) sleep_ms(1000); // no WiFi -- nothing useful this firmware can do
    }

    bool last_up = false, last_down = false, last_left = false, last_right = false;
    bool last_center = false, last_k1 = false, last_k2 = false;
    while (true) {
        bool up = button_pressed(BTN_UP);
        bool down = button_pressed(BTN_DOWN);
        bool left = button_pressed(BTN_LEFT);
        bool right = button_pressed(BTN_RIGHT);
        bool center = button_pressed(BTN_CENTER);
        bool k1 = button_pressed(BTN_K1);
        bool k2 = button_pressed(BTN_K2);

        bool up_edge = up && !last_up;
        bool down_edge = down && !last_down;
        bool left_edge = left && !last_left;
        bool right_edge = right && !last_right;
        bool center_edge = center && !last_center;
        bool k1_edge = k1 && !last_k1;
        bool k2_edge = k2 && !last_k2;

        if (up_edge) s_cursor_row = (s_cursor_row - 1 + GRID_ROWS) % GRID_ROWS;
        if (down_edge) s_cursor_row = (s_cursor_row + 1) % GRID_ROWS;
        if (left_edge) s_cursor_col = (s_cursor_col - 1 + GRID_COLS) % GRID_COLS;
        if (right_edge) s_cursor_col = (s_cursor_col + 1) % GRID_COLS;
        if (center_edge && s_typed_len < MAX_TYPED_CHARS) {
            s_typed[s_typed_len++] = GRID_ACTUAL[s_cursor_row][s_cursor_col];
            s_typed[s_typed_len] = '\0';
        }
        if (k1_edge && s_typed_len > 0) {
            s_typed[--s_typed_len] = '\0';
        }
        if (up_edge || down_edge || left_edge || right_edge) draw_keyboard();
        if (center_edge || k1_edge) draw_typed_preview();

        if (k2_edge && s_typed_len > 0) {
            send_message();
        }

        last_up = up; last_down = down; last_left = left; last_right = right;
        last_center = center; last_k1 = k1; last_k2 = k2;
        cyw43_arch_poll();
        sleep_ms(30);
    }
}
