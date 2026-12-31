/*
 * AiChat Gadget -- Raspberry Pi Pico WH (RP2040 + CYW43 WiFi) on a SEENGREAT
 * Pico-1.3inch-LCD-Display carrier (ST7789 240x240 IPS LCD, 5-way joystick
 * + 4 user buttons K1-K4).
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
#include <string.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"
#include "wifi_config.h"
#include "st7789.h"
#include "buttons.h"
#include "http_client.h"

// Quadrant layout: each button lights up its own 100x100 square while held,
// matching the board's physical UP/DOWN/LEFT/RIGHT layout well enough for a
// bring-up test (UP top, DOWN bottom, LEFT/RIGHT sides), with a 40px status
// bar across the top showing WiFi state.
#define STATUS_BAR_H 40
#define SQ 44

static void draw_status_bar(bool wifi_ok, const ip4_addr_t *ip) {
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H,
                      wifi_ok ? ST7789_GREEN : ST7789_RED);
    if (wifi_ok && ip) {
        printf("Screen: WiFi OK, IP %s\n", ip4addr_ntoa(ip));
    }
}

// Flashes the status bar white while a request is in flight, then green on success (a response
// was received at all, even a non-2xx one -- proves the round trip works) or red on failure
// (couldn't connect/timed out), before restoring the normal WiFi-status color. The full reply
// is only printed to serial for now: this firmware doesn't have a text renderer for the LCD yet.
static void run_test_chat_request(bool wifi_ok, const ip4_addr_t *ip) {
    if (!wifi_ok) {
        printf("Chat request skipped: WiFi not connected\n");
        return;
    }
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, ST7789_WHITE);

    printf("POST %s:%d/chat ...\n", SERVER_IP, SERVER_PORT);
    int status = -1;
    static char response_body[2048];
    bool ok = http_request(SERVER_IP, SERVER_PORT, "POST", "/chat", SERVER_TOKEN,
                            "{\"message\":\"ping from pico gadget\"}",
                            &status, response_body, sizeof(response_body));
    if (ok) {
        printf("Response status=%d body=%s\n", status, response_body);
    } else {
        printf("Request failed (no response / connect error)\n");
    }

    bool success = ok && status == 200;
    st7789_fill_rect(0, 0, ST7789_WIDTH, STATUS_BAR_H, success ? ST7789_GREEN : ST7789_RED);
    sleep_ms(800);
    draw_status_bar(wifi_ok, ip);
}

static void draw_button_quadrant(button_t b, bool pressed) {
    int x, y;
    // Joystick drawn as a cross cluster in the left/center area, K1-K4 drawn
    // as a vertical stack on the right edge -- an approximate match to the
    // physical layout, good enough to visually confirm each input works.
    int cy = STATUS_BAR_H + (ST7789_HEIGHT - STATUS_BAR_H) / 2;
    int cx = 70;
    switch (b) {
        case BTN_UP:     x = cx;              y = cy - SQ - 6; break;
        case BTN_DOWN:   x = cx;              y = cy + SQ + 6; break;
        case BTN_LEFT:   x = cx - SQ - 6;     y = cy;          break;
        case BTN_RIGHT:  x = cx + SQ + 6;     y = cy;          break;
        case BTN_CENTER: x = cx;              y = cy;          break;
        case BTN_K1:     x = ST7789_WIDTH - SQ - 10; y = STATUS_BAR_H + 10;  break;
        case BTN_K2:     x = ST7789_WIDTH - SQ - 10; y = STATUS_BAR_H + 60;  break;
        case BTN_K3:     x = ST7789_WIDTH - SQ - 10; y = STATUS_BAR_H + 110; break;
        case BTN_K4:     x = ST7789_WIDTH - SQ - 10; y = STATUS_BAR_H + 160; break;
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

    // Unmistakable self-test: flash the whole screen through a few solid
    // colors before settling into the status-bar UI. If this step isn't
    // visible, the problem is in SPI/ST7789 init itself, not the UI design.
    printf("Display self-test: RED\n");
    st7789_fill_screen(ST7789_RED);
    sleep_ms(1000);
    printf("Display self-test: GREEN\n");
    st7789_fill_screen(ST7789_GREEN);
    sleep_ms(1000);
    printf("Display self-test: BLUE\n");
    st7789_fill_screen(ST7789_BLUE);
    sleep_ms(1000);
    printf("Display self-test: WHITE\n");
    st7789_fill_screen(ST7789_WHITE);
    sleep_ms(1000);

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
                static const char *names[BTN_COUNT] = {
                    "UP", "DOWN", "LEFT", "RIGHT", "CENTER", "K1", "K2", "K3", "K4"};
                printf("Button %s: %s\n", names[i], pressed ? "pressed" : "released");
                if (i == BTN_CENTER && pressed) {
                    run_test_chat_request(wifi_ok, ip);
                }
            }
        }
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, wifi_ok);
        sleep_ms(30);
    }
}
