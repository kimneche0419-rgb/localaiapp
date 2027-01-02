#include <stdio.h>
#include <string.h>

#include "gemini_client.h"
#include "https_client.h"

#define GEMINI_HOST "generativelanguage.googleapis.com"
// Picking the cheapest flash-lite model ($0.10/$0.40 per 1M in/out tokens per
// ai.google.dev/gemini-api/docs/pricing, Jan 2027) looked right on paper -- gemini-2.5-flash-lite
// -- but the API itself rejected every real request against this key with "this model ... is no
// longer available to new users. Please update your code to use models/gemini-3.5-flash-lite",
// even though /v1beta/models still lists 2.5-flash-lite as a valid, generateContent-capable
// model name (it's listed but gated off for accounts that never used it before). The API's own
// runtime error is the source of truth here, not the static model list or the pricing table, so
// this is pinned to gemini-3.5-flash-lite ($0.30/$2.50 -- still the cheapest *actually usable*
// flash-lite generation for this key) instead. If this key's access changes later, re-check with
// a real request before trusting either the pricing page or /v1beta/models alone.
#define GEMINI_MODEL "gemini-3.5-flash-lite"

// Finds a top-level JSON string value for `key` (e.g. `"text"`) and decodes the handful of
// escape sequences Gemini's responses actually use. Not a general JSON parser -- just enough to
// pull one known field out of a response shape that doesn't need one.
static bool extract_json_string(const char *json, const char *key, char *out, size_t out_cap) {
    char needle[32];
    snprintf(needle, sizeof(needle), "\"%s\":", key);
    const char *p = strstr(json, needle);
    if (!p) {
        snprintf(needle, sizeof(needle), "\"%s\": ", key);
        p = strstr(json, needle);
        if (!p) return false;
    }
    p = strchr(p, ':') + 1;
    while (*p == ' ') p++;
    if (*p != '"') return false;
    p++;

    size_t out_len = 0;
    while (*p && *p != '"' && out_len + 1 < out_cap) {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
                case 'n': out[out_len++] = '\n'; break;
                case 't': out[out_len++] = '\t'; break;
                case 'r': out[out_len++] = '\r'; break;
                case '"': out[out_len++] = '"'; break;
                case '\\': out[out_len++] = '\\'; break;
                case '/': out[out_len++] = '/'; break;
                default: out[out_len++] = '?'; break; // e.g. \uXXXX -- not decoded, see header
            }
            p++;
        } else {
            out[out_len++] = *p++;
        }
    }
    out[out_len] = '\0';
    return true;
}

bool gemini_chat(const char *api_key, const char *message, char *out_text, size_t out_cap) {
    char body[256];
    // Safe without JSON-escaping `message`: the on-screen keyboard only ever produces
    // a-z/space/period (see firmware/llm/main.c's GRID_ACTUAL), none of which need escaping.
    snprintf(body, sizeof(body), "{\"contents\":[{\"parts\":[{\"text\":\"%s\"}]}]}", message);

    char path[160];
    snprintf(path, sizeof(path), "/v1beta/models/%s:generateContent?key=%s", GEMINI_MODEL, api_key);

    int status;
    char response[2048];
    bool ok = https_post(GEMINI_HOST, path, "application/json", NULL, body, &status,
                          response, sizeof(response));
    if (!ok) {
        snprintf(out_text, out_cap, "%s", response);
        return false;
    }

    char error_msg[160];
    if (extract_json_string(response, "message", error_msg, sizeof(error_msg)) &&
        strstr(response, "\"error\"")) {
        snprintf(out_text, out_cap, "API error: %s", error_msg);
        return false;
    }
    if (extract_json_string(response, "text", out_text, out_cap)) {
        return true;
    }
    snprintf(out_text, out_cap, "couldn't parse response");
    return false;
}
