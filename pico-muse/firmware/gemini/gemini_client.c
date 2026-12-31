#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gemini_client.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "lwip/altcp_tcp.h"
#include "lwip/altcp_tls.h"
#include "lwip/dns.h"

#define GEMINI_HOST "generativelanguage.googleapis.com"
#define GEMINI_MODEL "gemini-3.8-flash" // gemini-2.0-flash was retired; the API's own error
                                         // response pointed at this replacement.
#define TLS_PORT 443
#define REQUEST_BUF_SIZE 1024
#define RESPONSE_BUF_SIZE 4096
#define TIMEOUT_S 20

typedef struct {
    struct altcp_pcb *pcb;
    char request[REQUEST_BUF_SIZE];
    size_t request_len;
    char response[RESPONSE_BUF_SIZE];
    size_t response_len;
    bool complete;
    bool connect_failed;
} gemini_state_t;

static err_t close_pcb(gemini_state_t *s) {
    err_t err = ERR_OK;
    s->complete = true;
    if (s->pcb != NULL) {
        altcp_arg(s->pcb, NULL);
        altcp_poll(s->pcb, NULL, 0);
        altcp_recv(s->pcb, NULL);
        altcp_err(s->pcb, NULL);
        err = altcp_close(s->pcb);
        if (err != ERR_OK) {
            altcp_abort(s->pcb);
            err = ERR_ABRT;
        }
        s->pcb = NULL;
    }
    return err;
}

static err_t on_connected(void *arg, struct altcp_pcb *pcb, err_t err) {
    gemini_state_t *s = (gemini_state_t *)arg;
    if (err != ERR_OK) {
        s->connect_failed = true;
        return close_pcb(s);
    }
    err_t w = altcp_write(s->pcb, s->request, s->request_len, TCP_WRITE_FLAG_COPY);
    if (w != ERR_OK) {
        s->connect_failed = true;
        return close_pcb(s);
    }
    altcp_output(s->pcb);
    return ERR_OK;
}

static err_t on_poll(void *arg, struct altcp_pcb *pcb) {
    gemini_state_t *s = (gemini_state_t *)arg;
    if (s->response_len == 0) s->connect_failed = true; // timed out with nothing received at all
    close_pcb(s);
    return ERR_OK;
}

static void on_err(void *arg, err_t err) {
    gemini_state_t *s = (gemini_state_t *)arg;
    if (s->response_len == 0) s->connect_failed = true;
    s->complete = true;
    s->pcb = NULL; // lwIP already freed the pcb by the time this fires
}

static err_t on_recv(void *arg, struct altcp_pcb *pcb, struct pbuf *p, err_t err) {
    gemini_state_t *s = (gemini_state_t *)arg;
    if (!p) {
        // TLS connection closed by the server -- with "Connection: close" this is the normal
        // end of the response, not an error (matches firmware/main/http_client.c's on_recv).
        return close_pcb(s);
    }
    if (p->tot_len > 0) {
        size_t space = RESPONSE_BUF_SIZE - 1 - s->response_len;
        size_t to_copy = p->tot_len > space ? space : p->tot_len;
        if (to_copy > 0) {
            s->response_len += pbuf_copy_partial(p, s->response + s->response_len, to_copy, 0);
        }
        altcp_recved(pcb, p->tot_len);
    }
    pbuf_free(p);
    return ERR_OK;
}

static void connect_to_ip(const ip_addr_t *ipaddr, gemini_state_t *s) {
    err_t err = altcp_connect(s->pcb, ipaddr, TLS_PORT, on_connected);
    if (err != ERR_OK) {
        s->connect_failed = true;
        close_pcb(s);
    }
}

static void dns_found(const char *hostname, const ip_addr_t *ipaddr, void *arg) {
    gemini_state_t *s = (gemini_state_t *)arg;
    if (ipaddr) {
        connect_to_ip(ipaddr, s);
    } else {
        s->connect_failed = true;
        close_pcb(s);
    }
}

// Finds a top-level JSON string value for `key` (e.g. `"text"`) starting the search at or after
// `from`, decodes the handful of escape sequences Gemini's responses actually use, and copies it
// (truncated, NUL-terminated) into out. Not a general JSON parser -- just enough to pull one
// known field out of a response shape that doesn't need one.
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
    gemini_state_t *s = calloc(1, sizeof(gemini_state_t));
    if (!s) {
        snprintf(out_text, out_cap, "out of memory");
        return false;
    }

    char body[256];
    // Safe without JSON-escaping `message`: the on-screen keyboard only ever produces
    // a-z/space/period (see firmware/llm/main.c's GRID_ACTUAL), none of which need escaping.
    snprintf(body, sizeof(body), "{\"contents\":[{\"parts\":[{\"text\":\"%s\"}]}]}", message);

    char path[160];
    snprintf(path, sizeof(path), "/v1beta/models/%s:generateContent?key=%s", GEMINI_MODEL, api_key);

    int written = snprintf(s->request, REQUEST_BUF_SIZE,
        "POST %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n"
        "%s",
        path, GEMINI_HOST, strlen(body), body);
    if (written <= 0 || (size_t)written >= REQUEST_BUF_SIZE) {
        free(s);
        snprintf(out_text, out_cap, "request too long");
        return false;
    }
    s->request_len = (size_t)written;

    // No CA certificate loaded -> no certificate verification (see gemini_client.h's security
    // note). Matches the official pico-examples tls_common.c's "no CA certificate checking" path.
    struct altcp_tls_config *tls_config = altcp_tls_create_config_client(NULL, 0);
    if (!tls_config) {
        free(s);
        snprintf(out_text, out_cap, "tls config failed");
        return false;
    }

    s->pcb = altcp_tls_new(tls_config, IPADDR_TYPE_ANY);
    if (!s->pcb) {
        altcp_tls_free_config(tls_config);
        free(s);
        snprintf(out_text, out_cap, "tls pcb failed");
        return false;
    }
    altcp_arg(s->pcb, s);
    altcp_poll(s->pcb, on_poll, TIMEOUT_S * 2);
    altcp_recv(s->pcb, on_recv);
    altcp_err(s->pcb, on_err);
    mbedtls_ssl_set_hostname(altcp_tls_context(s->pcb), GEMINI_HOST);

    cyw43_arch_lwip_begin();
    ip_addr_t server_ip;
    err_t err = dns_gethostbyname(GEMINI_HOST, &server_ip, dns_found, s);
    if (err == ERR_OK) {
        connect_to_ip(&server_ip, s);
    } else if (err != ERR_INPROGRESS) {
        s->connect_failed = true;
        close_pcb(s);
    }
    cyw43_arch_lwip_end();

    while (!s->complete) {
#if PICO_CYW43_ARCH_POLL
        cyw43_arch_poll();
        cyw43_arch_wait_for_work_until(make_timeout_time_ms(500));
#else
        sleep_ms(100);
#endif
    }
    altcp_tls_free_config(tls_config);

    bool ok = false;
    if (s->connect_failed || s->response_len == 0) {
        snprintf(out_text, out_cap, "connection failed (check WiFi / API key)");
    } else {
        s->response[s->response_len] = '\0';
        char error_msg[160];
        if (extract_json_string(s->response, "message", error_msg, sizeof(error_msg)) &&
            strstr(s->response, "\"error\"")) {
            snprintf(out_text, out_cap, "API error: %s", error_msg);
        } else if (extract_json_string(s->response, "text", out_text, out_cap)) {
            ok = true;
        } else {
            snprintf(out_text, out_cap, "couldn't parse response");
        }
    }
    free(s);
    return ok;
}
