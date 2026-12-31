#include <stddef.h>
#include "st7789.h"
#include "pico/stdlib.h"
#include "hardware/spi.h"

// SEENGREAT Pico-1.3inch-LCD-Display pinout (confirmed from vendor wiki,
// seengreat.com/wiki/168/pico-1-3inch-lcd-display -- this board looks like a
// Waveshare Pico-LCD-1.3 clone but wires the SPI/DC/CS pins differently):
// SDA/MOSI -> GP7, SCK -> GP6, CS -> GP5, DC -> GP11, RST -> GP12,
// BL (backlight) -> GP13. SPI0 is the hardware block whose default function
// maps to GP6/GP7.
#define PIN_MOSI 7
#define PIN_SCK  6
#define PIN_CS   5
#define PIN_DC   11
#define PIN_RST  12
#define PIN_BL   13
#define SPI_PORT spi0

static inline void cs_select(void) { gpio_put(PIN_CS, 0); }
static inline void cs_deselect(void) { gpio_put(PIN_CS, 1); }

static void write_cmd(uint8_t cmd) {
    gpio_put(PIN_DC, 0);
    cs_select();
    spi_write_blocking(SPI_PORT, &cmd, 1);
    cs_deselect();
}

static void write_data(const uint8_t *buf, size_t len) {
    gpio_put(PIN_DC, 1);
    cs_select();
    spi_write_blocking(SPI_PORT, buf, len);
    cs_deselect();
}

static void write_data_byte(uint8_t b) { write_data(&b, 1); }

static void set_window(int x0, int y0, int x1, int y1) {
    uint8_t buf[4];

    write_cmd(0x2A); // Column address set
    buf[0] = (x0 >> 8) & 0xFF; buf[1] = x0 & 0xFF;
    buf[2] = (x1 >> 8) & 0xFF; buf[3] = x1 & 0xFF;
    write_data(buf, 4);

    write_cmd(0x2B); // Row address set
    buf[0] = (y0 >> 8) & 0xFF; buf[1] = y0 & 0xFF;
    buf[2] = (y1 >> 8) & 0xFF; buf[3] = y1 & 0xFF;
    write_data(buf, 4);

    write_cmd(0x2C); // Memory write
}

void st7789_init(void) {
    spi_init(SPI_PORT, 40 * 1000 * 1000);
    gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);

    gpio_init(PIN_CS);  gpio_set_dir(PIN_CS, GPIO_OUT);  gpio_put(PIN_CS, 1);
    gpio_init(PIN_DC);  gpio_set_dir(PIN_DC, GPIO_OUT);  gpio_put(PIN_DC, 1);
    gpio_init(PIN_RST); gpio_set_dir(PIN_RST, GPIO_OUT);
    gpio_init(PIN_BL);  gpio_set_dir(PIN_BL, GPIO_OUT);  gpio_put(PIN_BL, 1); // full brightness

    gpio_put(PIN_RST, 1); sleep_ms(50);
    gpio_put(PIN_RST, 0); sleep_ms(50);
    gpio_put(PIN_RST, 1); sleep_ms(150);

    // Register sequence ported verbatim from Waveshare's own demo.
    write_cmd(0x36); write_data_byte(0x70);
    write_cmd(0x3A); write_data_byte(0x05);

    write_cmd(0xB2);
    { uint8_t d[] = {0x0C, 0x0C, 0x00, 0x33, 0x33}; write_data(d, sizeof(d)); }

    write_cmd(0xB7); write_data_byte(0x35);
    write_cmd(0xBB); write_data_byte(0x19);
    write_cmd(0xC0); write_data_byte(0x2C);
    write_cmd(0xC2); write_data_byte(0x01);
    write_cmd(0xC3); write_data_byte(0x12);
    write_cmd(0xC4); write_data_byte(0x20);
    write_cmd(0xC6); write_data_byte(0x0F);

    write_cmd(0xD0);
    { uint8_t d[] = {0xA4, 0xA1}; write_data(d, sizeof(d)); }

    write_cmd(0xE0);
    { uint8_t d[] = {0xD0, 0x04, 0x0D, 0x11, 0x13, 0x2B, 0x3F, 0x54,
                     0x4C, 0x18, 0x0D, 0x0B, 0x1F, 0x23};
      write_data(d, sizeof(d)); }

    write_cmd(0xE1);
    { uint8_t d[] = {0xD0, 0x04, 0x0C, 0x11, 0x13, 0x2C, 0x3F, 0x44,
                     0x51, 0x2F, 0x1F, 0x1F, 0x20, 0x23};
      write_data(d, sizeof(d)); }

    write_cmd(0x21); // Display inversion on (matches the panel's wiring)
    write_cmd(0x11); // Sleep out
    sleep_ms(120);
    write_cmd(0x29); // Display on
}

void st7789_fill_rect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    set_window(x, y, x + w - 1, y + h - 1);

    uint8_t pixel[2] = {(uint8_t)(color >> 8), (uint8_t)(color & 0xFF)};
    gpio_put(PIN_DC, 1);
    cs_select();
    for (int i = 0; i < w * h; i++) {
        spi_write_blocking(SPI_PORT, pixel, 2);
    }
    cs_deselect();
}

void st7789_fill_screen(uint16_t color) {
    st7789_fill_rect(0, 0, ST7789_WIDTH, ST7789_HEIGHT, color);
}
