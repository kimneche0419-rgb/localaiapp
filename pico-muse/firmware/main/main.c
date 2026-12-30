/*
 * AiChat Gadget -- minimal Raspberry Pi Pico W (RP2040 + CYW43 WiFi) bring-up
 * firmware.
 *
 * Milestone 1 (this file): join WiFi and print the assigned IP over USB
 * serial, proving the radio/antenna work on real hardware. No mic/speaker/
 * display yet, and no HTTP call either -- there is no cloud backend in this
 * project (local-only, like the phone app). The next step points this link
 * at the AiChat phone app's own local HTTP server on the LAN, once that
 * exists, instead of a generic test host.
 */
#include <stdio.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"
#include "wifi_config.h"

int main(void) {
    stdio_init_all();

    // Give a USB-serial terminal time to attach before the first prints.
    sleep_ms(3000);
    printf("AiChat Gadget booting on Raspberry Pi Pico W (RP2040 + CYW43)\n");

    if (cyw43_arch_init()) {
        printf("cyw43_arch_init failed\n");
        return 1;
    }
    cyw43_arch_enable_sta_mode();

    printf("Connecting to SSID '%s'...\n", WIFI_SSID);
    int err = cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD,
                                                  CYW43_AUTH_WPA2_AES_PSK, 20000);
    if (err) {
        printf("WiFi connect failed: %d\n", err);
    } else {
        const ip4_addr_t *ip = netif_ip4_addr(netif_default);
        printf("WiFi connected. IP: %s\n", ip4addr_ntoa(ip));
    }

    while (true) {
        // Onboard LED (on the CYW43 chip on Pico W, not a plain GPIO) blinks
        // to show the firmware is alive even without a serial monitor open.
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
        sleep_ms(500);
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
        sleep_ms(500);
    }
}
