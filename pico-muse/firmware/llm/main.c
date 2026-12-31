/*
 * Standalone on-device LLM demo for the AiChat gadget: runs karpathy/llama2.c's stories260K
 * model fully locally on the RP2040 -- no WiFi, no phone, no server. A separate firmware image
 * from the main gadget firmware (main.c in firmware/main/) for now: fusing WiFi+lwIP and this
 * model's RAM needs into one image is a real possibility (see README.md for the RAM budget) but
 * wasn't attempted yet -- this demo's job is to prove the on-device inference itself works on
 * real hardware first.
 *
 * Interactive: a menu of preset story starters (UP/DOWN + CENTER), plus a "Type your own..."
 * entry that opens an on-screen character grid -- there's no physical keyboard on this board, so
 * typing means moving a cursor over a letter grid with the joystick and pressing CENTER to type
 * each character. stories260K is a *continuation* model (karpathy/tinyllamas), not an
 * instruction-following assistant -- it continues a story's opening sentence, it doesn't answer
 * arbitrary questions, so whatever is typed here works best as a story-starter sentence too.
 *
 * On boot: flashes the LCD status bar white while generating, green when a full story has been
 * printed (on screen and over serial), red if the model wasn't flashed.
 */
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "llm.h"
#include "st7789.h"
#include "st7789_text.h"
#include "buttons.h"

#define STATUS_BAR_H 40
// 8x8 px per glyph (unscaled): 30 cols x 25 rows in the 240x200px text area below the status
// bar, comfortably fitting any 60-token story (observed stories run ~100-150 characters) with
// margin to spare -- st7789_draw_text doesn't clip or scroll, so this is sized to never need to.
#define TEXT_SCALE 1
#define LINE_H (8 * TEXT_SCALE)

static const char *const PROMPTS[] = {
    "Once upon a time, there was a little girl",
    "The dog wanted to play",
    "One day, a boy found a box",
    "The cat was very hungry",
    "In the forest, there lived a rabbit",
    "The robot wanted to make a friend",
};
#define NUM_PROMPTS (sizeof(PROMPTS) / sizeof(PROMPTS[0]))
#define TYPE_YOUR_OWN_INDEX NUM_PROMPTS // one extra menu row, past the real prompts
#define NUM_MENU_ROWS (NUM_PROMPTS + 1)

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
#define GRID_TOP (STATUS_BAR_H + 4 + 3 * LINE_H) // below the 2 label lines + 1 typed-text line
#define MAX_TYPED_CHARS 48 // comfortably under the tokenizer's ~63-token prompt budget

// Accumulates generated pieces so each new token redraws the *whole* story so far (not just the
// new piece): simplest correct way to keep word-wrapping right as text grows, and cheap enough
// here since a full story is well under 300 characters and each glyph redraw is a handful of
// fast SPI fill_rect calls -- trivial next to the ~0.5s/token generation time.
static char s_story_buf[512];
static size_t s_story_len;

static void clear_body(void) {
    st7789_fill_rect(0, STATUS_BAR_H, ST7789_WIDTH, ST7789_HEIGHT - STATUS_BAR_H, ST7789_BLACK);
}

static void draw_menu(int selected) {
    clear_body();
    st7789_draw_text(4, STATUS_BAR_H + 4, "Pick a story starter:", TEXT_SCALE, ST7789_WHITE,
                      ST7789_BLACK, ST7789_WIDTH - 8);
    for (size_t i = 0; i < NUM_MENU_ROWS; i++) {
        int y = STATUS_BAR_H + 4 + (int)(i + 2) * LINE_H;
        const char *label = i == TYPE_YOUR_OWN_INDEX ? "[Type your own...]" : PROMPTS[i];
        uint16_t fg = (int)i == selected ? ST7789_BLACK : ST7789_WHITE;
        uint16_t bg = (int)i == selected ? ST7789_WHITE : ST7789_BLACK;
        st7789_fill_rect(0, y, ST7789_WIDTH, LINE_H, bg);
        char line[40];
        snprintf(line, sizeof(line), "%s%s", (int)i == selected ? "> " : "  ", label);
        st7789_draw_text(4, y, line, TEXT_SCALE, fg, bg, ST7789_WIDTH - 8);
    }
}

static void draw_keyboard(const char *typed, int cursor_row, int cursor_col) {
    clear_body();
    st7789_draw_text(4, STATUS_BAR_H + 4, "Type a story starter:", TEXT_SCALE, ST7789_WHITE,
                      ST7789_BLACK, ST7789_WIDTH - 8);
    st7789_draw_text(4, STATUS_BAR_H + 4 + LINE_H, "K1=del  K2=go", TEXT_SCALE, ST7789_WHITE,
                      ST7789_BLACK, ST7789_WIDTH - 8);
    st7789_draw_text(4, STATUS_BAR_H + 4 + 2 * LINE_H, typed[0] ? typed : "(empty)", TEXT_SCALE,
                      ST7789_WHITE, ST7789_BLACK, ST7789_WIDTH - 8);

    for (int r = 0; r < GRID_ROWS; r++) {
        for (int c = 0; c < GRID_COLS; c++) {
            int x = c * GRID_CELL_W;
            int y = GRID_TOP + r * GRID_CELL_H;
            bool is_cursor = (r == cursor_row && c == cursor_col);
            uint16_t fg = is_cursor ? ST7789_BLACK : ST7789_WHITE;
            uint16_t bg = is_cursor ? ST7789_WHITE : ST7789_BLACK;
            st7789_fill_rect(x, y, GRID_CELL_W, GRID_CELL_H, bg);
            char cell[2] = {GRID_DISPLAY[r][c], '\0'};
            st7789_draw_text(x + 7, y + 2, cell, GRID_SCALE, fg, bg, GRID_CELL_W);
        }
    }
}

static void redraw_story(void) {
    clear_body();
    st7789_draw_text(4, STATUS_BAR_H + 4, s_story_buf, TEXT_SCALE, ST7789_WHITE, ST7789_BLACK,
                      ST7789_WIDTH - 8);
}

static void on_token(const char *piece) {
    printf("%s", piece);
    fflush(stdout);
    size_t piece_len = strlen(piece);
    if (s_story_len + piece_len < sizeof(s_story_buf) - 1) {
        memcpy(s_story_buf + s_story_len, piece, piece_len);
        s_story_len += piece_len;
        s_story_buf[s_story_len] = '\0';
        redraw_story();
    }
}

static void run_story(const char *prompt) {
    s_story_len = 0;
    s_story_buf[0] = '\0';
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_WHITE);
    clear_body();
    printf("\n--- generating from prompt: \"%s\" ---\n", prompt);
    absolute_time_t start = get_absolute_time();
    llm_generate(prompt, 60, on_token);
    int64_t ms = absolute_time_diff_us(start, get_absolute_time()) / 1000;
    printf("\n--- done in %lld ms ---\n", (long long)ms);
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_GREEN);
}

typedef enum { MODE_MENU, MODE_TYPE } mode_t;

int main(void) {
    stdio_init_all();
    sleep_ms(3000); // give a USB-serial terminal time to attach
    printf("AiChat on-device LLM demo booting (stories260K, RP2040, no WiFi)\n");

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

    mode_t mode = MODE_MENU;
    int menu_selected = 0;
    int cursor_row = 0, cursor_col = 0;
    char typed[MAX_TYPED_CHARS + 1] = "";
    size_t typed_len = 0;
    draw_menu(menu_selected);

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

        if (mode == MODE_MENU) {
            if (up_edge) {
                menu_selected = (menu_selected - 1 + NUM_MENU_ROWS) % NUM_MENU_ROWS;
                draw_menu(menu_selected);
            }
            if (down_edge) {
                menu_selected = (menu_selected + 1) % NUM_MENU_ROWS;
                draw_menu(menu_selected);
            }
            if (center_edge) {
                if (menu_selected == TYPE_YOUR_OWN_INDEX) {
                    mode = MODE_TYPE;
                    cursor_row = 0;
                    cursor_col = 0;
                    typed_len = 0;
                    typed[0] = '\0';
                    draw_keyboard(typed, cursor_row, cursor_col);
                } else {
                    run_story(PROMPTS[menu_selected]);
                    draw_menu(menu_selected);
                }
            }
        } else { // MODE_TYPE
            if (up_edge) cursor_row = (cursor_row - 1 + GRID_ROWS) % GRID_ROWS;
            if (down_edge) cursor_row = (cursor_row + 1) % GRID_ROWS;
            if (left_edge) cursor_col = (cursor_col - 1 + GRID_COLS) % GRID_COLS;
            if (right_edge) cursor_col = (cursor_col + 1) % GRID_COLS;
            if (center_edge && typed_len < MAX_TYPED_CHARS) {
                typed[typed_len++] = GRID_ACTUAL[cursor_row][cursor_col];
                typed[typed_len] = '\0';
            }
            if (k1_edge && typed_len > 0) {
                typed[--typed_len] = '\0';
            }
            if (up_edge || down_edge || left_edge || right_edge || center_edge || k1_edge) {
                draw_keyboard(typed, cursor_row, cursor_col);
            }
            if (k2_edge && typed_len > 0) {
                run_story(typed);
                mode = MODE_MENU;
                draw_menu(menu_selected);
            }
        }

        last_up = up; last_down = down; last_left = left; last_right = right;
        last_center = center; last_k1 = k1; last_k2 = k2;
        sleep_ms(30);
    }
}
