// Minimal blocking-style HTTP/1.1 client built on lwIP's raw (callback-based) TCP API, following
// the pattern in pico-examples/pico_w/wifi/tcp_client/picow_tcp_client.c. "Blocking" here means
// http_request() internally polls cyw43_arch_poll() in a loop until the request finishes or
// times out -- it does not return control to the caller mid-request, but it is cooperative with
// the NO_SYS=1 poll-mode WiFi driver this firmware uses elsewhere (see main.c).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Sends one HTTP/1.1 request and waits for the full response (or a timeout/connection error).
//   host_ip: dotted-decimal IPv4 address (not a hostname -- no DNS client here).
//   method:  "GET" or "POST".
//   path:    e.g. "/status" or "/chat".
//   token:   value sent as the X-AiChat-Token header, or NULL to omit it.
//   body:    request body, or NULL/"" for none (also used to set Content-Length).
//   out_status: set to the HTTP status code (e.g. 200), or -1 if no response was parsed.
//   out_body: NUL-terminated response body copied here (truncated to out_body_cap - 1 bytes).
// Returns false only on a connection-level failure (couldn't connect, or no bytes ever received);
// a well-formed non-2xx HTTP response still returns true with out_status/out_body filled in.
bool http_request(const char *host_ip, uint16_t port, const char *method, const char *path,
                   const char *token, const char *body, int *out_status,
                   char *out_body, size_t out_body_cap);
