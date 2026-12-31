/*
 * Standalone on-device LLM demo for the AiChat gadget: runs karpathy/llama2.c's stories260K
 * model fully locally on the RP2040 -- no WiFi, no phone, no server. A separate firmware image
 * from the main gadget firmware (main.c in firmware/main/) for now: fusing WiFi+lwIP and this
 * model's RAM needs into one image is a real possibility (see README.md for the RAM budget) but
 * wasn't attempted yet -- this demo's job is to prove the on-device inference itself works on
 * real hardware first.
 *
 * On boot: flashes the LCD status bar white while generating, green when a full story has been
 * printed over serial, red if the model wasn't flashed. Press BTN_CENTER to generate another one.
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

// Accumulates generated pieces so each new token redraws the *whole* story so far (not just the
// new piece): simplest correct way to keep word-wrapping right as text grows, and cheap enough
// here since a full story is well under 300 characters and each glyph redraw is a handful of
// fast SPI fill_rect calls -- trivial next to the ~0.5s/token generation time.
static char s_story_buf[512];
static size_t s_story_len;

static void redraw_story(void) {
    st7789_fill_rect(0, STATUS_BAR_H, ST7789_WIDTH, ST7789_HEIGHT - STATUS_BAR_H, ST7789_BLACK);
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

static void run_story(void) {
    s_story_len = 0;
    s_story_buf[0] = '\0';
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_WHITE);
    st7789_fill_rect(0, STATUS_BAR_H, ST7789_WIDTH, ST7789_HEIGHT - STATUS_BAR_H, ST7789_BLACK);
    printf("\n--- generating ---\n");
    absolute_time_t start = get_absolute_time();
    llm_generate("", 60, on_token);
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

    run_story();

    bool last_center = false;
    while (true) {
        bool pressed = button_pressed(BTN_CENTER);
        if (pressed && !last_center) run_story();
        last_center = pressed;
        sleep_ms(30);
    }
}
