/*
 * Standalone on-device LLM demo for the AiChat gadget: runs karpathy/llama2.c's stories260K
 * model fully locally on the RP2040 -- no WiFi, no phone, no server. A separate firmware image
 * from the main gadget firmware (main.c in firmware/main/) for now: fusing WiFi+lwIP and this
 * model's RAM needs into one image is a real possibility (see README.md for the RAM budget) but
 * wasn't attempted yet -- this demo's job is to prove the on-device inference itself works on
 * real hardware first.
 *
 * Chat-style UI: a fixed "You: ... / AI: ..." panel above an always-on letter-grid keyboard (no
 * physical keyboard on this board). Type a message, press K2 to send, watch the reply stream in
 * token by token, type the next one. Shows one full turn at a time rather than a scrolling
 * multi-turn history: this screen is too small to hold more than ~1 verbose reply without either
 * overflowing or silently evicting the start of what was just typed, which read as a rendering
 * bug the first time this was tried with real multi-turn scrollback.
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
#define TEXT_SCALE 1
#define LINE_H (8 * TEXT_SCALE)

// Color palette -- dark indigo background instead of pure black, a distinct accent color for
// "You" vs "AI" labels instead of everything being flat white-on-black, and keyboard cells drawn
// as visibly separate inset panels instead of touching edge-to-edge blocks. Kept identical to
// firmware/gemini/main.c's palette (duplicated, not shared -- these are two independent firmware
// images with no common non-driver source file to hold it).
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

// Fixed split of the transcript area: 2 rows for the user's message (plenty for 48 typed
// chars), 1 blank row as a gap, the rest for the AI's reply, which streams in token by token.
#define MAX_COLS ((ST7789_WIDTH - 8) / (8 * TEXT_SCALE) - 1)
#define YOU_LABEL_Y (TRANSCRIPT_TOP)
#define YOU_TEXT_Y (YOU_LABEL_Y + LINE_H)
#define AI_LABEL_Y (YOU_TEXT_Y + 2 * LINE_H + LINE_H)
#define AI_TEXT_Y (AI_LABEL_Y + LINE_H)
#define AI_TEXT_MAX_ROWS (((TRANSCRIPT_BOTTOM - AI_TEXT_Y) / LINE_H))

static char s_typed[MAX_TYPED_CHARS + 1] = "";
static size_t s_typed_len = 0;
static int s_cursor_row = 0, s_cursor_col = 0;

static char s_reply_buf[300];
static size_t s_reply_len;

static void clear_rect(int y0, int y1) {
    st7789_fill_rect(0, y0, ST7789_WIDTH, y1 - y0, COLOR_BG);
}

// Cuts `text` (in place) so it never wraps past `max_rows` lines at `max_cols` columns, adding
// "..." at the cut point -- bounds the AI reply to the fixed area reserved for it on screen.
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

static void draw_ai_reply(void) {
    clear_rect(AI_LABEL_Y, TRANSCRIPT_BOTTOM);
    st7789_draw_text(4, AI_LABEL_Y, "AI:", TEXT_SCALE, COLOR_ACCENT_AI, COLOR_BG,
                      ST7789_WIDTH - 8);
    truncate_to_rows(s_reply_buf, MAX_COLS, AI_TEXT_MAX_ROWS);
    st7789_draw_text(4, AI_TEXT_Y, s_reply_buf, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
                      ST7789_WIDTH - 8);
}

static void draw_you_message(void) {
    clear_rect(YOU_LABEL_Y, YOU_LABEL_Y + 3 * LINE_H);
    st7789_draw_text(4, YOU_LABEL_Y, "You:", TEXT_SCALE, COLOR_ACCENT_USER, COLOR_BG,
                      ST7789_WIDTH - 8);
    st7789_draw_text(4, YOU_TEXT_Y, s_typed, TEXT_SCALE, COLOR_TEXT_BODY, COLOR_BG,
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
            st7789_fill_rect(x + 1, y + 1, GRID_CELL_W - 2, GRID_CELL_H - 2, bg);
            char cell[2] = {GRID_DISPLAY[r][c], '\0'};
            st7789_draw_text(x + 8, y + 3, cell, GRID_SCALE, fg, bg, GRID_CELL_W);
        }
    }
}

static void set_status(uint16_t color, const char *label) {
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, color);
    st7789_draw_text(8, (STATUS_BAR_H - 8) / 2, label, TEXT_SCALE, COLOR_STATUS_TEXT_DARK, color,
                      ST7789_WIDTH - 16);
}

static void on_token(const char *piece) {
    printf("%s", piece);
    fflush(stdout);
    size_t piece_len = strlen(piece);
    if (s_reply_len + piece_len < sizeof(s_reply_buf) - 1) {
        memcpy(s_reply_buf + s_reply_len, piece, piece_len);
        s_reply_len += piece_len;
        s_reply_buf[s_reply_len] = '\0';
        draw_ai_reply(); // stream each token to screen as it's generated
    }
}

static void send_message(void) {
    draw_you_message();
    s_reply_len = 0;
    s_reply_buf[0] = '\0';
    draw_ai_reply(); // clear the previous turn's reply before generating a new one

    set_status(COLOR_STATUS_BUSY, "Generating...");
    printf("\n--- generating reply to: \"%s\" ---\n", s_typed);
    absolute_time_t start = get_absolute_time();
    llm_generate(s_typed, 60, on_token);
    int64_t ms = absolute_time_diff_us(start, get_absolute_time()) / 1000;
    printf("\n--- done in %lld ms ---\n", (long long)ms);
    if (!s_reply_buf[0]) {
        snprintf(s_reply_buf, sizeof(s_reply_buf), "(no reply)");
        draw_ai_reply();
    }
    set_status(COLOR_STATUS_READY, "AiChat - ready");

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
    st7789_fill_screen(COLOR_BG);

    if (!llm_init()) {
        printf("Model not flashed at the expected offset -- flash scripts/model_to_uf2.py's "
               "output first. See README.md.\n");
        set_status(COLOR_STATUS_ERROR, "Model not flashed");
        while (true) sleep_ms(1000);
    }
    printf("Model loaded from flash.\n");
    set_status(COLOR_STATUS_READY, "AiChat - ready");
    draw_you_message();
    draw_ai_reply();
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
