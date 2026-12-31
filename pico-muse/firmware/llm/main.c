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
#include "pico/stdlib.h"
#include "llm.h"
#include "st7789.h"
#include "buttons.h"

#define STATUS_BAR_H 40

static void on_token(const char *piece) {
    printf("%s", piece);
    fflush(stdout);
}

static void run_story(void) {
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_WHITE);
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
