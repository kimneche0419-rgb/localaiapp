/*
 * AiChat Gadget -- Raspberry Pi Pico WH (RP2040 + CYW43 WiFi) on a Waveshare
 * Pico-LCD-1.3 carrier (ST7789VW 240x240 IPS LCD, 4 directional buttons).
 *
 * Milestone 1 (WiFi): join WiFi, print the assigned IP over USB serial --
 * confirmed working on real hardware.
 * Milestone 2 (this file adds): draw WiFi status on the LCD, and show each
 * of the 4 buttons being pressed in real time, proving the display/button
 * I/O works on real hardware. No cloud backend in this project -- once the
 * AiChat phone app has its own local HTTP server, this gadget calls that
 * over the LAN instead of a generic test host, and the screen moves from
 * "status + button demo" to showing actual chat replies.
 */
#include <stdio.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"
#include "wifi_config.h"
#include "st7789.h"
#include "buttons.h"

// Quadrant layout: each button lights up its own 100x100 square while held,
// matching the board's physical UP/DOWN/LEFT/RIGHT layout well enough for a
// bring-up test (UP top, DOWN bottom, LEFT/RIGHT sides), with a 40px status
// bar across the top showing WiFi state.
#define STATUS_BAR_H 40
#define SQ 90

static void draw_status_bar(bool wifi_ok, const ip4_addr_t *ip) {
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H,
                      wifi_ok ? ST7789_GREEN : ST7789_RED);
    if (wifi_ok && ip) {
        printf("Screen: WiFi OK, IP %s\n", ip4addr_ntoa(ip));
    }
}

static void draw_button_quadrant(button_t b, bool pressed) {
    int x, y;
    switch (b) {
        case BTN_UP:    x = (ST7789_WIDTH - SQ) / 2; y = STATUS_BAR_H + 10; break;
        case BTN_DOWN:  x = (ST7789_WIDTH - SQ) / 2; y = ST7789_HEIGHT - SQ - 10; break;
        case BTN_LEFT:  x = 10; y = (ST7789_HEIGHT + STATUS_BAR_H - SQ) / 2; break;
        case BTN_RIGHT: x = ST7789_WIDTH - SQ - 10; y = (ST7789_HEIGHT + STATUS_BAR_H - SQ) / 2; break;
        default: return;
    }
    st7789_fill_rect(x, y, SQ, SQ, pressed ? ST7789_BLUE : ST7789_BLACK);
}

int main(void) {
    stdio_init_all();
    sleep_ms(3000); // give a USB-serial terminal time to attach
    printf("AiChat Gadget booting on Raspberry Pi Pico W (RP2040 + CYW43)\n");

    st7789_init();
    buttons_init();
    st7789_fill_screen(ST7789_BLACK);
    draw_status_bar(false, NULL);

    if (cyw43_arch_init()) {
        printf("cyw43_arch_init failed\n");
        return 1;
    }
    cyw43_arch_enable_sta_mode();

    printf("Connecting to SSID '%s'...\n", WIFI_SSID);
    int err = cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD,
                                                  CYW43_AUTH_WPA2_AES_PSK, 20000);
    bool wifi_ok = (err == 0);
    const ip4_addr_t *ip = wifi_ok ? netif_ip4_addr(netif_default) : NULL;
    if (wifi_ok) {
        printf("WiFi connected. IP: %s\n", ip4addr_ntoa(ip));
    } else {
        printf("WiFi connect failed: %d\n", err);
    }
    draw_status_bar(wifi_ok, ip);

    bool last_state[BTN_COUNT] = {false};
    while (true) {
        for (int i = 0; i < BTN_COUNT; i++) {
            bool pressed = button_pressed((button_t)i);
            if (pressed != last_state[i]) {
                draw_button_quadrant((button_t)i, pressed);
                last_state[i] = pressed;
                static const char *names[BTN_COUNT] = {"UP", "DOWN", "LEFT", "RIGHT"};
                printf("Button %s: %s\n", names[i], pressed ? "pressed" : "released");
            }
        }
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, wifi_ok);
        sleep_ms(30);
    }
}
