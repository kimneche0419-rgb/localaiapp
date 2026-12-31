// Logs one chat message to the AiChat conversation-log server (see server/pico-log/README.md)
// over HTTPS, using the same shared TLS client as gemini_client.c.
#pragma once
#include <stdbool.h>

// `host` is just the hostname (e.g. "aichat-pico-log.vercel.app", no scheme/path -- matches
// GEMINI_HOST's convention in wifi_config.h). `role` is "user" or "ai". `text` may contain any
// bytes (JSON-escaped internally) -- unlike gemini_chat()'s request body, an AI reply isn't
// limited to the on-screen keyboard's a-z/space/period charset.
// Returns false on any failure (network, non-2xx status, etc) -- logging failure is non-fatal to
// the chat itself, callers should just note it and carry on (the conversation is still shown on
// screen either way).
bool log_message(const char *host, const char *token, const char *role, const char *text);
