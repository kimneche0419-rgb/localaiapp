/*
 * Standalone on-device LLM demo for the AiChat gadget: runs karpathy/llama2.c's stories260K
 * model fully locally on the RP2040 -- no WiFi, no phone, no server. A separate firmware image
 * from the main gadget firmware (main.c in firmware/main/) for now: fusing WiFi+lwIP and this
 * model's RAM needs into one image is a real possibility (see README.md for the RAM budget) but
 * wasn't attempted yet -- this demo's job is to prove the on-device inference itself works on
 * real hardware first.
 *
 * Interactive: UP/DOWN pick a story starter from a short menu, CENTER generates a continuation
 * from it. stories260K is a *continuation* model (karpathy/tinyllamas), not an instruction-
 * following assistant -- it was trained to continue a story's opening sentence, not answer
 * arbitrary questions, so "let me ask it something" here means "let me pick what story starter
 * it continues from", not free-text Q&A (no keyboard on this board either way).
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
    for (size_t i = 0; i < NUM_PROMPTS; i++) {
        int y = STATUS_BAR_H + 4 + (int)(i + 2) * LINE_H;
        uint16_t fg = (int)i == selected ? ST7789_BLACK : ST7789_WHITE;
        uint16_t bg = (int)i == selected ? ST7789_WHITE : ST7789_BLACK;
        st7789_fill_rect(0, y, ST7789_WIDTH, LINE_H, bg);
        char line[40];
        snprintf(line, sizeof(line), "%s%s", (int)i == selected ? "> " : "  ", PROMPTS[i]);
        st7789_draw_text(4, y, line, TEXT_SCALE, fg, bg, ST7789_WIDTH - 8);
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

    int selected = 0;
    draw_menu(selected);

    bool last_up = false, last_down = false, last_center = false;
    while (true) {
        bool up = button_pressed(BTN_UP);
        bool down = button_pressed(BTN_DOWN);
        bool center = button_pressed(BTN_CENTER);

        if (up && !last_up) {
            selected = (selected - 1 + NUM_PROMPTS) % NUM_PROMPTS;
            draw_menu(selected);
        }
        if (down && !last_down) {
            selected = (selected + 1) % NUM_PROMPTS;
            draw_menu(selected);
        }
        if (center && !last_center) {
            run_story(PROMPTS[selected]);
            draw_menu(selected); // back to the menu once the story is done
        }

        last_up = up;
        last_down = down;
        last_center = center;
        sleep_ms(30);
    }
}
