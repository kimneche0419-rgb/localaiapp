// SEENGREAT Pico-1.3inch-LCD-Display pinout (confirmed from vendor wiki,
// seengreat.com/wiki/168/pico-1-3inch-lcd-display): a 5-way joystick plus
// 4 separate user buttons (K1-K4) -- not a simple 4-direction pad.
#pragma once
#include <stdbool.h>

typedef enum {
    BTN_UP = 0,
    BTN_DOWN,
    BTN_LEFT,
    BTN_RIGHT,
    BTN_CENTER,
    BTN_K1,
    BTN_K2,
    BTN_K3,
    BTN_K4,
    BTN_COUNT,
} button_t;

void buttons_init(void);
// Buttons are wired active-low with internal pull-ups, so "pressed" means
// the pin reads 0 -- this returns true/false already inverted for callers.
bool button_pressed(button_t b);
