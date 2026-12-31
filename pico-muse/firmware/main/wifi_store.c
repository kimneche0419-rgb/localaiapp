#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "wifi_store.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

// Reserve the very last sector of flash -- nothing this firmware links ever gets placed there
// (it's under 1MB; the chip has 2MB), so it's safe to dedicate wholesale to this one blob.
#define STORE_OFFSET (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
#define STORE_MAGIC 0x57494649u // "WIFI"

typedef struct {
    uint32_t magic;
    char ssid[WIFI_STORE_SSID_MAX];
    char password[WIFI_STORE_PASSWORD_MAX];
    uint32_t checksum; // sum of all preceding bytes, not cryptographic -- just catches a
                        // partially-written or erased (all-0xFF) sector
} wifi_store_blob_t;

static uint32_t checksum_of(const wifi_store_blob_t *b) {
    uint32_t sum = 0;
    const uint8_t *p = (const uint8_t *)b;
    size_t n = offsetof(wifi_store_blob_t, checksum);
    for (size_t i = 0; i < n; i++) sum = sum * 31 + p[i];
    return sum;
}

bool wifi_store_load(char *ssid, char *password) {
    const wifi_store_blob_t *blob =
        (const wifi_store_blob_t *)(XIP_BASE + STORE_OFFSET);
    if (blob->magic != STORE_MAGIC) return false;
    if (checksum_of(blob) != blob->checksum) return false;
    // Defend against a corrupted blob that's missing its NUL terminator -- never read past the
    // field's own fixed size regardless of what's in flash.
    if (memchr(blob->ssid, '\0', WIFI_STORE_SSID_MAX) == NULL) return false;
    if (memchr(blob->password, '\0', WIFI_STORE_PASSWORD_MAX) == NULL) return false;
    memcpy(ssid, blob->ssid, WIFI_STORE_SSID_MAX);
    memcpy(password, blob->password, WIFI_STORE_PASSWORD_MAX);
    return true;
}

void wifi_store_save(const char *ssid, const char *password) {
    wifi_store_blob_t blob = {0};
    blob.magic = STORE_MAGIC;
    strncpy(blob.ssid, ssid, WIFI_STORE_SSID_MAX - 1);
    strncpy(blob.password, password, WIFI_STORE_PASSWORD_MAX - 1);
    blob.checksum = checksum_of(&blob);

    // flash_range_program requires page-aligned (256-byte) writes -- pad the whole struct up
    // to one page, zero-filled beyond its real size (harmless, never read back).
    uint8_t page[FLASH_PAGE_SIZE] = {0};
    memcpy(page, &blob, sizeof(blob));

    uint32_t ints = save_and_disable_interrupts();
    flash_range_erase(STORE_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(STORE_OFFSET, page, sizeof(page));
    restore_interrupts(ints);
}
