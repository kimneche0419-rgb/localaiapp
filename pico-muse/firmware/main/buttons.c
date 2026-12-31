#include "buttons.h"
#include "pico/stdlib.h"

// Pin numbers from seengreat.com/wiki/168/pico-1-3inch-lcd-display.
static const uint pins[BTN_COUNT] = {
    [BTN_UP]     = 18,
    [BTN_DOWN]   = 20,
    [BTN_LEFT]   = 16,
    [BTN_RIGHT]  = 19,
    [BTN_CENTER] = 17,
    [BTN_K1]     = 8,
    [BTN_K2]     = 4,
    [BTN_K3]     = 3,
    [BTN_K4]     = 2,
};

void buttons_init(void) {
    for (int i = 0; i < BTN_COUNT; i++) {
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
        gpio_pull_up(pins[i]);
    }
}

bool button_pressed(button_t b) {
    return gpio_get(pins[b]) == 0;
}
