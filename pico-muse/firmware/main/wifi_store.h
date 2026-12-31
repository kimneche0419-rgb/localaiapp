// Persists a user-entered WiFi SSID/password in the last flash sector so a network change made
// from the on-screen Settings UI survives a reboot, instead of reverting to whatever's compiled
// into wifi_config.h every time. If nothing valid has been saved yet (first boot, or a
// corrupted/erased sector), wifi_store_load() reports that and the caller should fall back to
// the compiled WIFI_SSID/WIFI_PASSWORD -- this module never invents credentials.
#pragma once
#include <stdbool.h>

#define WIFI_STORE_SSID_MAX 33     // 32 chars + NUL, matches the real 802.11 SSID limit
#define WIFI_STORE_PASSWORD_MAX 64 // 63 chars + NUL, matches WPA2-PSK's max passphrase length

// Returns true and fills ssid/password if a valid saved network was found, false otherwise
// (caller should use its compiled-in defaults in that case).
bool wifi_store_load(char *ssid, char *password);

// Erases and reprograms the reserved flash sector with this SSID/password. Blocking, and
// disables interrupts for the duration of the actual flash erase+program (tens of ms) -- only
// meant to be called from a dedicated "save WiFi settings" UI action, never during an active
// network exchange.
void wifi_store_save(const char *ssid, const char *password);
