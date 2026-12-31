// HTTPS client for the Gemini API's generateContent REST endpoint, built on lwIP's altcp_tls
// (mbedtls backend) -- the TLS connection handling follows the pattern in the official
// pico-examples' pico_w/wifi/tls_client/tls_common.c (BSD-3-Clause), adapted into one blocking-
// style call (like firmware/main/http_client.c's plain-HTTP equivalent) instead of that example's
// free-standing test harness, and pointed at Gemini's actual request/response shape instead of a
// generic URL fetch.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// Sends `message` to the Gemini API (model hardcoded to gemini-2.0-flash) using `api_key`, and
// waits for the reply. On success, copies the model's response text (NUL-terminated, truncated
// to out_cap - 1 bytes) into `out_text` and returns true. On any failure (no WiFi route, TLS/DNS
// error, non-200 HTTP status, or a Gemini-side error response), copies a short human-readable
// reason into `out_text` instead and returns false -- callers don't need a separate error path,
// just always show out_text.
//
// Security note: certificate verification is NOT performed (MBEDTLS_SSL_VERIFY_OPTIONAL, no CA
// cert loaded) -- acceptable for a hobby project on a trusted home network, but it means a
// malicious actor on the same WiFi could intercept the API key and replies. See README.md.
bool gemini_chat(const char *api_key, const char *message, char *out_text, size_t out_cap);
