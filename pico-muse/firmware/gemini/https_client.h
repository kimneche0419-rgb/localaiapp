// Generic blocking-style HTTPS POST, shared by gemini_client.c (talks to Google) and
// log_client.c (talks to our own conversation-log server) -- both need the exact same
// lwIP altcp_tls connection handling, so it only lives in one place.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Connects to `host` on port 443, sends an HTTP/1.1 POST to `path` with `content_type` and
// `body` (Content-Length is computed automatically), and waits for the response.
// `extra_header` is one optional raw header line (e.g. "X-Log-Token: abc\r\n", including its own
// trailing \r\n), or NULL for none.
// On any response at all, copies the HTTP status into *out_status and the response body
// (NUL-terminated, truncated to out_body_cap - 1) into out_body and returns true. Returns false
// only on a connection-level failure (DNS/TLS/timeout, no bytes ever received).
bool https_post(const char *host, const char *path, const char *content_type,
                 const char *extra_header, const char *body, int *out_status,
                 char *out_body, size_t out_body_cap);
