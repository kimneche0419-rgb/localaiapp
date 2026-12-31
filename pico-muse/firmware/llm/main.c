/*
 * Standalone on-device LLM demo for the AiChat gadget: runs karpathy/llama2.c's stories260K
 * model fully locally on the RP2040 -- no WiFi, no phone, no server. A separate firmware image
 * from the main gadget firmware (main.c in firmware/main/) for now: fusing WiFi+lwIP and this
 * model's RAM needs into one image is a real possibility (see README.md for the RAM budget) but
 * wasn't attempted yet -- this demo's job is to prove the on-device inference itself works on
 * real hardware first.
 *
 * Chat-style UI: an on-screen "You: ... / AI: ..." panel above an always-on letter-grid keyboard
 * (no physical keyboard on this board). Type a message, press K2 to send, read the reply, type
 * the next one. Shows one full turn at a time rather than a scrolling multi-turn history: this
 * screen is too small to hold more than ~1 verbose reply without either overflowing or silently
 * evicting the start of what was just typed, which read as a rendering bug the first time this
 * was tried with real multi-turn scrollback.
 *
 * Honest limitation, not hidden: stories260K is a continuation model, not an instruction-
 * following assistant, and RUNTIME_MAX_SEQ_LEN (model_config.h) gives each turn only ~60 tokens
 * of total context. So each reply is generated from *only the latest message* as its prompt, not
 * the full transcript -- there's no real multi-turn memory, the model doesn't "remember" earlier
 * turns. What's real here is the chat-style UI and genuinely per-turn generation; what's not
 * real is model-side conversational memory, which this chip's RAM budget can't fit regardless of
 * what runs on it.
 */
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "llm.h"
#include "st7789.h"
#include "st7789_text.h"
#include "buttons.h"

#define STATUS_BAR_H 40
// 8x8 px per glyph (unscaled) for the transcript and typed-text preview.
#define TEXT_SCALE 1
#define LINE_H (8 * TEXT_SCALE)

// On-screen keyboard: a 7x4 grid, cursor moved with the joystick, CENTER types the highlighted
// character. `_` is drawn in the space cell (an actual space glyph would be invisible and
// impossible to aim at), but the character it actually types is a real ' '.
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
#define GRID_TOP (ST7789_HEIGHT - GRID_ROWS * GRID_CELL_H) // keyboard pinned to the bottom
#define TYPED_PREVIEW_Y (GRID_TOP - LINE_H - 2)             // "you're typing" line, just above it
#define TRANSCRIPT_TOP (STATUS_BAR_H + 2)
#define TRANSCRIPT_BOTTOM (TYPED_PREVIEW_Y - 2)
#define MAX_TYPED_CHARS 48 // comfortably under the tokenizer's ~63-token prompt budget

// The whole visible conversation log, oldest lines dropped from the front once it would no
// longer fit the transcript area -- see trim_transcript(). Not model context (see file header
// comment): purely what's shown on screen.
#define TRANSCRIPT_CAP 400
static char s_transcript[TRANSCRIPT_CAP + 1] = "";

static char s_typed[MAX_TYPED_CHARS + 1] = "";
static size_t s_typed_len = 0;
static int s_cursor_row = 0, s_cursor_col = 0;

static char s_reply_buf[300];
static size_t s_reply_len;

static void clear_rect(int y0, int y1) {
    st7789_fill_rect(0, y0, ST7789_WIDTH, y1 - y0, ST7789_BLACK);
}

// How many visual rows `text` would take once wrapped at `max_cols` -- st7789_draw_text wraps
// purely by character count per line (see st7789_text.c), not word boundaries, so this has to
// simulate the exact same column-counting logic to get an accurate row count.
static int wrapped_row_count(const char *text, int max_cols) {
    int rows = 1, col = 0;
    for (const char *p = text; *p; p++) {
        if (*p == '\n') { rows++; col = 0; continue; }
        col++;
        if (col >= max_cols) { rows++; col = 0; }
    }
    return rows;
}

// Drops whole lines from the front of s_transcript until it's back under TRANSCRIPT_CAP *and*
// fits the transcript area's available rows once wrapped -- without the second check, a single
// long reply could still simulate more wrapped rows than TRANSCRIPT_CAP's raw character count
// implied, and st7789_draw_text (which doesn't clip) would bleed text down into the keyboard
// area below it.
static void trim_transcript(void) {
    const int max_cols = (ST7789_WIDTH - 8) / (8 * TEXT_SCALE) - 1; // -1: safety margin
    const int max_rows = (TRANSCRIPT_BOTTOM - TRANSCRIPT_TOP) / LINE_H;
    while (strlen(s_transcript) > TRANSCRIPT_CAP ||
           wrapped_row_count(s_transcript, max_cols) > max_rows) {
        char *nl = strchr(s_transcript, '\n');
        if (!nl) { s_transcript[0] = '\0'; break; }
        memmove(s_transcript, nl + 1, strlen(nl + 1) + 1);
    }
}

static void transcript_append(const char *label, const char *text) {
    size_t used = strlen(s_transcript);
    size_t need = strlen(label) + strlen(text) + 2; // "label: text\n"
    if (used + need >= sizeof(s_transcript)) {
        // Shouldn't normally happen (trim_transcript keeps us well under capacity), but guards
        // against a single very long line overflowing the fixed buffer outright.
        s_transcript[0] = '\0';
        used = 0;
    }
    snprintf(s_transcript + used, sizeof(s_transcript) - used, "%s: %s\n", label, text);
    trim_transcript();
}

static void draw_transcript(void) {
    clear_rect(TRANSCRIPT_TOP, TRANSCRIPT_BOTTOM);
    st7789_draw_text(4, TRANSCRIPT_TOP, s_transcript, TEXT_SCALE, ST7789_WHITE, ST7789_BLACK,
                      ST7789_WIDTH - 8);
}

static void draw_typed_preview(void) {
    clear_rect(TYPED_PREVIEW_Y, GRID_TOP - 1);
    char line[MAX_TYPED_CHARS + 8];
    snprintf(line, sizeof(line), "> %s", s_typed);
    st7789_draw_text(4, TYPED_PREVIEW_Y, line, TEXT_SCALE, ST7789_WHITE, ST7789_BLACK,
                      ST7789_WIDTH - 8);
}

static void draw_keyboard(void) {
    for (int r = 0; r < GRID_ROWS; r++) {
        for (int c = 0; c < GRID_COLS; c++) {
            int x = c * GRID_CELL_W;
            int y = GRID_TOP + r * GRID_CELL_H;
            bool is_cursor = (r == s_cursor_row && c == s_cursor_col);
            uint16_t fg = is_cursor ? ST7789_BLACK : ST7789_WHITE;
            uint16_t bg = is_cursor ? ST7789_WHITE : ST7789_BLACK;
            st7789_fill_rect(x, y, GRID_CELL_W, GRID_CELL_H, bg);
            char cell[2] = {GRID_DISPLAY[r][c], '\0'};
            st7789_draw_text(x + 7, y + 2, cell, GRID_SCALE, fg, bg, GRID_CELL_W);
        }
    }
}

static void on_token(const char *piece) {
    printf("%s", piece);
    fflush(stdout);
    size_t piece_len = strlen(piece);
    if (s_reply_len + piece_len < sizeof(s_reply_buf) - 1) {
        memcpy(s_reply_buf + s_reply_len, piece, piece_len);
        s_reply_len += piece_len;
        s_reply_buf[s_reply_len] = '\0';
    }
}

static void send_message(void) {
    s_transcript[0] = '\0'; // show only the latest turn -- a scrolling multi-turn history on a
                            // screen this small either overflows or silently evicts the start of
                            // what you just asked, which reads as "cut off"; showing exactly one
                            // full Q+A at a time is honest about what actually fits.
    transcript_append("You", s_typed);
    draw_transcript();

    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_WHITE);
    printf("\n--- generating reply to: \"%s\" ---\n", s_typed);
    s_reply_len = 0;
    s_reply_buf[0] = '\0';
    absolute_time_t start = get_absolute_time();
    llm_generate(s_typed, 60, on_token);
    int64_t ms = absolute_time_diff_us(start, get_absolute_time()) / 1000;
    printf("\n--- done in %lld ms ---\n", (long long)ms);
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_GREEN);

    transcript_append("AI", s_reply_buf[0] ? s_reply_buf : "(no reply)");
    draw_transcript();

    s_typed_len = 0;
    s_typed[0] = '\0';
    draw_typed_preview();
}

int main(void) {
    stdio_init_all();
    sleep_ms(3000); // give a USB-serial terminal time to attach
    printf("AiChat on-device LLM chat demo booting (stories260K, RP2040, no WiFi)\n");

    st7789_init();
    buttons_init();
    st7789_fill_screen(ST7789_BLACK);

    if (!llm_init()) {
        printf("Model not flashed at the expected offset -- flash scripts/model_to_uf2.py's "
               "output first. See README.md.\n");
        st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_RED);
        while (true) sleep_ms(1000);
    }
    printf("Model loaded from flash.\n");
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_GREEN);
    draw_transcript();
    draw_typed_preview();
    draw_keyboard();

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
        sleep_ms(30);
    }
}
