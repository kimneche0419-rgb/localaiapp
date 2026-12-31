#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "https_client.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "lwip/altcp_tcp.h"
#include "lwip/altcp_tls.h"
#include "lwip/dns.h"
#include "lwip/ip4_addr.h"

#define TLS_PORT 443
#define REQUEST_BUF_SIZE 1280
#define RESPONSE_BUF_SIZE 4096
// Gemini responses alone can take 15-30s and occasionally longer under heavy "thinking" load,
// plus the Pico's software TLS handshake (no hardware crypto acceleration) adds more on top --
// give the whole exchange plenty of headroom.
#define TIMEOUT_S 90

typedef struct {
    struct altcp_pcb *pcb;
    char request[REQUEST_BUF_SIZE];
    size_t request_len;
    char response[RESPONSE_BUF_SIZE];
    size_t response_len;
    bool complete;
    bool connect_failed;
    absolute_time_t deadline; // wall-clock, not altcp_poll's interval-tick count (see on_poll)
} https_state_t;

static err_t close_pcb(https_state_t *s) {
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
    https_state_t *s = (https_state_t *)arg;
    printf("DIAG https: on_connected err=%d\n", err);
    if (err != ERR_OK) {
        s->connect_failed = true;
        return close_pcb(s);
    }
    err_t w = altcp_write(s->pcb, s->request, s->request_len, TCP_WRITE_FLAG_COPY);
    printf("DIAG https: altcp_write returned %d (request_len=%u)\n", w, (unsigned)s->request_len);
    if (w != ERR_OK) {
        s->connect_failed = true;
        return close_pcb(s);
    }
    altcp_output(s->pcb);
    return ERR_OK;
}

static err_t on_poll(void *arg, struct altcp_pcb *pcb) {
    https_state_t *s = (https_state_t *)arg;
    // altcp_poll's "interval" parameter is a single byte (max 255 ticks), and how long each
    // tick actually is in wall-clock ms turned out not to match the 500ms this code originally
    // assumed (observed timing out around 30s when it was set up to wait 60s) -- rather than
    // chase the exact tick duration this SDK/lwIP build uses, just check real elapsed time
    // every time this fires (which with a small fixed interval still happens often enough to be
    // a responsive timeout) and only give up once the wall-clock deadline has actually passed.
    if (!time_reached(s->deadline)) return ERR_OK;
    printf("DIAG https: on_poll timeout (wall-clock), response_len=%u\n", (unsigned)s->response_len);
    if (s->response_len == 0) s->connect_failed = true;
    close_pcb(s);
    return ERR_OK;
}

static void on_err(void *arg, err_t err) {
    https_state_t *s = (https_state_t *)arg;
    printf("DIAG https: on_err called with err=%d\n", err);
    if (s->response_len == 0) s->connect_failed = true;
    s->complete = true;
    s->pcb = NULL;
}

static err_t on_recv(void *arg, struct altcp_pcb *pcb, struct pbuf *p, err_t err) {
    https_state_t *s = (https_state_t *)arg;
    if (!p) return close_pcb(s); // "Connection: close" -> normal end of response, not an error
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

static void connect_to_ip(const ip_addr_t *ipaddr, https_state_t *s) {
    err_t err = altcp_connect(s->pcb, ipaddr, TLS_PORT, on_connected);
    printf("DIAG https: altcp_connect returned %d\n", err);
    if (err != ERR_OK) {
        s->connect_failed = true;
        close_pcb(s);
    }
}

static void dns_found(const char *hostname, const ip_addr_t *ipaddr, void *arg) {
    https_state_t *s = (https_state_t *)arg;
    printf("DIAG https: dns_found for %s, ipaddr=%s\n", hostname,
           ipaddr ? ipaddr_ntoa(ipaddr) : "(null)");
    if (ipaddr) {
        connect_to_ip(ipaddr, s);
    } else {
        s->connect_failed = true;
        close_pcb(s);
    }
}

bool https_post(const char *host, const char *path, const char *content_type,
                 const char *extra_header, const char *body, int *out_status,
                 char *out_body, size_t out_body_cap) {
    https_state_t *s = calloc(1, sizeof(https_state_t));
    if (!s) {
        if (out_body_cap > 0) snprintf(out_body, out_body_cap, "out of memory");
        *out_status = -1;
        return false;
    }
    s->deadline = make_timeout_time_ms(TIMEOUT_S * 1000);

    int written = snprintf(s->request, REQUEST_BUF_SIZE,
        "POST %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Content-Type: %s\r\n"
        "%s"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n"
        "%s",
        path, host, content_type, extra_header ? extra_header : "", strlen(body), body);
    if (written <= 0 || (size_t)written >= REQUEST_BUF_SIZE) {
        free(s);
        if (out_body_cap > 0) snprintf(out_body, out_body_cap, "request too long");
        *out_status = -1;
        return false;
    }
    s->request_len = (size_t)written;

    struct altcp_tls_config *tls_config = altcp_tls_create_config_client(NULL, 0);
    if (!tls_config) {
        free(s);
        if (out_body_cap > 0) snprintf(out_body, out_body_cap, "tls config failed");
        *out_status = -1;
        return false;
    }
    // Without ALPN, this client's TLS handshake doesn't advertise any application protocol.
    // Gemini's API host tolerates that and happily falls back to HTTP/1.1. The conversation-log
    // server (hosted on Vercel, whose edge network is HTTP/2-first) did not: the connection
    // succeeded but the peer immediately closed it (lwIP err -15 / ERR_CLSD) before ever
    // reaching on_connected, confirmed by curl against the same URL negotiating HTTP/2 by
    // default. Explicitly offering (and only offering) "http/1.1" makes the server's TLS
    // termination pick the protocol this raw-HTTP/1.1 client actually speaks, instead of either
    // side guessing.
    static const char *alpn_protos[] = {"http/1.1", NULL};
    altcp_tls_configure_alpn_protocols(tls_config, alpn_protos);

    s->pcb = altcp_tls_new(tls_config, IPADDR_TYPE_ANY);
    if (!s->pcb) {
        altcp_tls_free_config(tls_config);
        free(s);
        if (out_body_cap > 0) snprintf(out_body, out_body_cap, "tls pcb failed");
        *out_status = -1;
        return false;
    }
    altcp_arg(s->pcb, s);
    // The interval value itself barely matters now (on_poll just checks the wall-clock
    // deadline every time it fires) -- 4 is a conservative "fires at least a few times a
    // second" cadence so the deadline check is always responsive.
    altcp_poll(s->pcb, on_poll, 4);
    altcp_recv(s->pcb, on_recv);
    altcp_err(s->pcb, on_err);
    mbedtls_ssl_set_hostname(altcp_tls_context(s->pcb), host);

    cyw43_arch_lwip_begin();
    ip_addr_t server_ip;
    err_t err = dns_gethostbyname(host, &server_ip, dns_found, s);
    printf("DIAG https: dns_gethostbyname(%s) returned %d (OK=%d INPROGRESS=%d)\n",
           host, err, ERR_OK, ERR_INPROGRESS);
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

    bool ok = !s->connect_failed && s->response_len > 0;
    if (ok) {
        s->response[s->response_len] = '\0';
        const char *first_space = strchr(s->response, ' ');
        *out_status = first_space ? atoi(first_space + 1) : -1;
        const char *header_end = strstr(s->response, "\r\n\r\n");
        const char *response_body = header_end ? header_end + 4 : s->response;
        size_t n = out_body_cap > 0 ? out_body_cap - 1 : 0;
        strncpy(out_body, response_body, n);
        if (out_body_cap > 0) out_body[n] = '\0';
    } else {
        *out_status = -1;
        if (out_body_cap > 0) snprintf(out_body, out_body_cap, "connection failed");
    }
    free(s);
    return ok;
}
