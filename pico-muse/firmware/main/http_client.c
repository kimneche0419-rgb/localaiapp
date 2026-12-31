#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "http_client.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "lwip/tcp.h"

// Big enough for our tiny JSON requests/responses (status checks and short chat replies) --
// not a general-purpose HTTP client. Response bytes past this are silently dropped (the status
// line, which is what matters most, always arrives first and is never truncated in practice).
#define RESPONSE_BUF_SIZE 4096
#define REQUEST_BUF_SIZE   2048
#define POLL_TIME_S 5
#define MAX_POLLS_BEFORE_TIMEOUT 6 // ~30s total, generous for on-device LLM generation time

typedef struct {
    struct tcp_pcb *pcb;
    ip_addr_t remote_addr;
    uint16_t port;
    char request[REQUEST_BUF_SIZE];
    size_t request_len;
    size_t request_sent;
    char response[RESPONSE_BUF_SIZE];
    size_t response_len;
    bool complete;
    bool connect_failed;
    int poll_count;
} http_state_t;

static err_t close_pcb(http_state_t *s) {
    err_t err = ERR_OK;
    if (s->pcb != NULL) {
        tcp_arg(s->pcb, NULL);
        tcp_poll(s->pcb, NULL, 0);
        tcp_sent(s->pcb, NULL);
        tcp_recv(s->pcb, NULL);
        tcp_err(s->pcb, NULL);
        err = tcp_close(s->pcb);
        if (err != ERR_OK) {
            tcp_abort(s->pcb);
            err = ERR_ABRT;
        }
        s->pcb = NULL;
    }
    return err;
}

static err_t on_sent(void *arg, struct tcp_pcb *pcb, u16_t len) {
    http_state_t *s = (http_state_t *)arg;
    s->request_sent += len;
    return ERR_OK;
}

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    http_state_t *s = (http_state_t *)arg;
    if (!p) {
        // Remote closed the connection -- with "Connection: close" (which we always send) this
        // is the normal, successful end of the response, not an error.
        s->complete = true;
        close_pcb(s);
        return ERR_OK;
    }
    cyw43_arch_lwip_check();
    if (p->tot_len > 0) {
        size_t space = RESPONSE_BUF_SIZE - 1 - s->response_len;
        size_t to_copy = p->tot_len > space ? space : p->tot_len;
        if (to_copy > 0) {
            s->response_len += pbuf_copy_partial(p, s->response + s->response_len, to_copy, 0);
        }
        tcp_recved(pcb, p->tot_len);
    }
    pbuf_free(p);
    return ERR_OK;
}

static err_t on_poll(void *arg, struct tcp_pcb *pcb) {
    http_state_t *s = (http_state_t *)arg;
    s->poll_count++;
    if (s->poll_count >= MAX_POLLS_BEFORE_TIMEOUT) {
        s->complete = true;
        s->connect_failed = true;
        close_pcb(s);
    }
    return ERR_OK;
}

static void on_err(void *arg, err_t err) {
    http_state_t *s = (http_state_t *)arg;
    if (err != ERR_ABRT) {
        s->complete = true;
        if (s->response_len == 0) s->connect_failed = true;
        s->pcb = NULL; // lwIP has already freed the pcb when on_err fires
    }
}

static err_t on_connected(void *arg, struct tcp_pcb *pcb, err_t err) {
    http_state_t *s = (http_state_t *)arg;
    if (err != ERR_OK) {
        s->complete = true;
        s->connect_failed = true;
        return ERR_OK;
    }
    cyw43_arch_lwip_begin();
    err_t w = tcp_write(pcb, s->request, s->request_len, TCP_WRITE_FLAG_COPY);
    if (w == ERR_OK) tcp_output(pcb);
    cyw43_arch_lwip_end();
    if (w != ERR_OK) {
        s->complete = true;
        s->connect_failed = true;
    }
    return ERR_OK;
}

static void parse_response(http_state_t *s, int *out_status, char *out_body, size_t out_body_cap) {
    s->response[s->response_len] = '\0';
    *out_status = -1;
    if (out_body_cap > 0) out_body[0] = '\0';
    if (s->response_len == 0) return;

    // Status line: "HTTP/1.1 200 OK\r\n"
    const char *first_space = strchr(s->response, ' ');
    if (first_space) *out_status = atoi(first_space + 1);

    const char *header_end = strstr(s->response, "\r\n\r\n");
    if (!header_end) return;
    const char *body = header_end + 4;
    size_t n = out_body_cap > 0 ? out_body_cap - 1 : 0;
    strncpy(out_body, body, n);
    if (out_body_cap > 0) out_body[n] = '\0';
}

bool http_request(const char *host_ip, uint16_t port, const char *method, const char *path,
                   const char *token, const char *body, int *out_status,
                   char *out_body, size_t out_body_cap) {
    http_state_t *s = calloc(1, sizeof(http_state_t));
    if (!s) {
        *out_status = -1;
        return false;
    }
    ip4addr_aton(host_ip, &s->remote_addr);
    s->port = port;

    size_t body_len = body ? strlen(body) : 0;
    char token_header[160] = "";
    if (token && token[0]) {
        snprintf(token_header, sizeof(token_header), "X-AiChat-Token: %s\r\n", token);
    }
    int written;
    if (body_len > 0) {
        written = snprintf(s->request, REQUEST_BUF_SIZE,
            "%s %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "%s"
            "Content-Type: application/json\r\n"
            "Content-Length: %zu\r\n"
            "Connection: close\r\n\r\n"
            "%s",
            method, path, host_ip, token_header, body_len, body);
    } else {
        written = snprintf(s->request, REQUEST_BUF_SIZE,
            "%s %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "%s"
            "Connection: close\r\n\r\n",
            method, path, host_ip, token_header);
    }
    s->request_len = written > 0 && (size_t)written < REQUEST_BUF_SIZE ? (size_t)written : 0;
    if (s->request_len == 0) {
        free(s);
        *out_status = -1;
        return false;
    }

    s->pcb = tcp_new_ip_type(IP_GET_TYPE(&s->remote_addr));
    if (!s->pcb) {
        free(s);
        *out_status = -1;
        return false;
    }
    tcp_arg(s->pcb, s);
    tcp_poll(s->pcb, on_poll, POLL_TIME_S * 2);
    tcp_sent(s->pcb, on_sent);
    tcp_recv(s->pcb, on_recv);
    tcp_err(s->pcb, on_err);

    cyw43_arch_lwip_begin();
    err_t err = tcp_connect(s->pcb, &s->remote_addr, s->port, on_connected);
    cyw43_arch_lwip_end();
    if (err != ERR_OK) {
        free(s);
        *out_status = -1;
        return false;
    }

    while (!s->complete) {
#if PICO_CYW43_ARCH_POLL
        cyw43_arch_poll();
        cyw43_arch_wait_for_work_until(make_timeout_time_ms(200));
#else
        sleep_ms(50);
#endif
    }

    bool ok = !s->connect_failed;
    if (ok) {
        parse_response(s, out_status, out_body, out_body_cap);
    } else {
        *out_status = -1;
        if (out_body_cap > 0) out_body[0] = '\0';
    }
    free(s);
    return ok;
}
