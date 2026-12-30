// Minimal driver for the ST7789VW 240x240 IPS LCD on the Waveshare
// Pico-LCD-1.3 carrier board. Register init sequence ported from Waveshare's
// own MicroPython demo (Pico_code/Python/Pico-LCD-1.3/Pico-LCD-1.3.py),
// translated to the Pico SDK's hardware_spi/hardware_gpio.
#pragma once
#include <stdint.h>

#define ST7789_WIDTH  240
#define ST7789_HEIGHT 240

// RGB565 color helper.
#define ST7789_RGB565(r, g, b) \
    ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3)))

#define ST7789_WHITE ST7789_RGB565(255, 255, 255)
#define ST7789_BLACK ST7789_RGB565(0, 0, 0)
#define ST7789_RED   ST7789_RGB565(255, 0, 0)
#define ST7789_GREEN ST7789_RGB565(0, 255, 0)
#define ST7789_BLUE  ST7789_RGB565(0, 0, 255)

void st7789_init(void);
void st7789_fill_rect(int x, int y, int w, int h, uint16_t color);
void st7789_fill_screen(uint16_t color);
