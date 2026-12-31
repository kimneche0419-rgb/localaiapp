#include <string.h>
#include "ntp_client.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "lwip/udp.h"
#include "lwip/dns.h"
#include "lwip/ip4_addr.h"

#define NTP_PORT 123
#define NTP_PACKET_LEN 48
// Seconds between the NTP epoch (1900-01-01) and the Unix epoch (1970-01-01).
#define NTP_UNIX_EPOCH_DIFF 2208988800UL
#define TIMEOUT_MS 3000

typedef struct {
    struct udp_pcb *pcb;
    bool done;
    bool ok;
    uint32_t epoch;
} ntp_state_t;

static void ntp_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr,
                     u16_t port) {
    (void)pcb; (void)addr; (void)port;
    ntp_state_t *s = (ntp_state_t *)arg;
    if (p && p->tot_len >= NTP_PACKET_LEN) {
        uint8_t buf[NTP_PACKET_LEN];
        pbuf_copy_partial(p, buf, NTP_PACKET_LEN, 0);
        // Transmit timestamp seconds field: big-endian uint32 at byte offset 40.
        uint32_t secs_since_1900 = ((uint32_t)buf[40] << 24) | ((uint32_t)buf[41] << 16) |
                                    ((uint32_t)buf[42] << 8) | buf[43];
        if (secs_since_1900 > NTP_UNIX_EPOCH_DIFF) {
            s->epoch = secs_since_1900 - NTP_UNIX_EPOCH_DIFF;
            s->ok = true;
        }
    }
    if (p) pbuf_free(p);
    s->done = true;
}

static void send_request(const ip_addr_t *server_ip, ntp_state_t *s) {
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, NTP_PACKET_LEN, PBUF_RAM);
    if (!p) { s->done = true; return; }
    memset(p->payload, 0, NTP_PACKET_LEN);
    // LI=0, VN=3, Mode=3 (client) in the first byte -- the only field a minimal client needs
    // to set for the server to recognize and answer a valid SNTP request.
    ((uint8_t *)p->payload)[0] = 0x1B;
    udp_sendto(s->pcb, p, server_ip, NTP_PORT);
    pbuf_free(p);
}

static void dns_found(const char *hostname, const ip_addr_t *ipaddr, void *arg) {
    (void)hostname;
    ntp_state_t *s = (ntp_state_t *)arg;
    if (ipaddr) {
        send_request(ipaddr, s);
    } else {
        s->done = true;
    }
}

bool ntp_fetch_epoch(const char *server_host, uint32_t *out_epoch_s) {
    ntp_state_t s = {0};
    s.pcb = udp_new();
    if (!s.pcb) return false;
    udp_recv(s.pcb, ntp_recv, &s);

    cyw43_arch_lwip_begin();
    ip_addr_t server_ip;
    err_t err = dns_gethostbyname(server_host, &server_ip, dns_found, &s);
    if (err == ERR_OK) {
        send_request(&server_ip, &s);
    } else if (err != ERR_INPROGRESS) {
        s.done = true;
    }
    cyw43_arch_lwip_end();

    absolute_time_t deadline = make_timeout_time_ms(TIMEOUT_MS);
    while (!s.done && !time_reached(deadline)) {
#if PICO_CYW43_ARCH_POLL
        cyw43_arch_poll();
        cyw43_arch_wait_for_work_until(make_timeout_time_ms(50));
#else
        sleep_ms(20);
#endif
    }

    udp_remove(s.pcb);
    if (s.ok) *out_epoch_s = s.epoch;
    return s.ok;
}
