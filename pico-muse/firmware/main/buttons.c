#include "buttons.h"
#include "pico/stdlib.h"

static const uint pins[BTN_COUNT] = {
    [BTN_UP]    = 2,
    [BTN_DOWN]  = 18,
    [BTN_LEFT]  = 16,
    [BTN_RIGHT] = 20,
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
