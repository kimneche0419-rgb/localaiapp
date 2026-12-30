// This carrier (Waveshare Pico-LCD-1.3) exposes 4 directional buttons --
// not the 8-button + joystick variant some Waveshare boards have. Pin
// numbers match Waveshare's official pinout table and demo code.
#pragma once
#include <stdbool.h>

typedef enum {
    BTN_UP = 0,
    BTN_DOWN,
    BTN_LEFT,
    BTN_RIGHT,
    BTN_COUNT,
} button_t;

void buttons_init(void);
// Buttons are wired active-low with internal pull-ups, so "pressed" means
// the pin reads 0 -- this returns true/false already inverted for callers.
bool button_pressed(button_t b);
