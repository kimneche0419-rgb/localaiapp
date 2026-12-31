#include <stdio.h>
#include <string.h>

#include "log_client.h"
#include "https_client.h"

#define LOG_PATH "/api/log"

// Minimal JSON string escaper for arbitrary text -- unlike gemini_chat()'s outgoing message
// (always a-z/space/period from the on-screen keyboard), an AI reply or the role string here can
// contain quotes, newlines, or other bytes that need escaping to stay valid JSON.
static void json_escape(const char *in, char *out, size_t out_cap) {
    size_t len = 0;
    for (const char *p = in; *p && len + 2 < out_cap; p++) {
        unsigned char c = (unsigned char)*p;
        switch (c) {
            case '"': out[len++] = '\\'; out[len++] = '"'; break;
            case '\\': out[len++] = '\\'; out[len++] = '\\'; break;
            case '\n': out[len++] = '\\'; out[len++] = 'n'; break;
            case '\r': out[len++] = '\\'; out[len++] = 'r'; break;
            case '\t': out[len++] = '\\'; out[len++] = 't'; break;
            default:
                if (c < 0x20) break; // drop other control bytes rather than emit invalid JSON
                out[len++] = (char)c;
        }
    }
    out[len] = '\0';
}

bool log_message(const char *host, const char *token, const char *role, const char *text) {
    char escaped_role[16], escaped_text[1024];
    json_escape(role, escaped_role, sizeof(escaped_role));
    json_escape(text, escaped_text, sizeof(escaped_text));

    char body[1200];
    int written = snprintf(body, sizeof(body), "{\"role\":\"%s\",\"text\":\"%s\"}",
                            escaped_role, escaped_text);
    if (written <= 0 || (size_t)written >= sizeof(body)) return false;

    char header[160];
    snprintf(header, sizeof(header), "X-Log-Token: %s\r\n", token);

    int status;
    char response[256];
    bool ok = https_post(host, LOG_PATH, "application/json", header, body, &status,
                          response, sizeof(response));
    return ok && status >= 200 && status < 300;
}
