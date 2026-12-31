// Minimal SNTP client: resolves an NTP server over DNS, sends one request, and returns the
// current Unix epoch seconds (UTC) from its reply. No periodic re-sync logic here -- callers
// that want a live clock should call this once after WiFi connects, then add elapsed
// milliseconds (via to_ms_since_boot) to the epoch it returned.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Blocks for up to ~3s waiting for a reply. Returns false (leaving *out_epoch_s untouched) on
// DNS failure, send failure, or timeout.
bool ntp_fetch_epoch(const char *server_host, uint32_t *out_epoch_s);
