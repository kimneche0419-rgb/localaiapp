// lwIP config for this firmware, combining the base settings from firmware/main/lwipopts.h with
// the TLS-specific overrides from the official pico-examples' pico_w/wifi/tls_client/lwipopts.h
// (BSD-3-Clause, Copyright (c) 2023 Raspberry Pi (Trading) Ltd.) -- needed because HTTPS to
// Google's API needs DNS (to resolve the hostname) and a much bigger TCP window than our plain
// HTTP gadget firmware does (TLS records are up to 16KB; too small a window deadlocks the
// handshake, per the upstream comment preserved below).
#ifndef _LWIPOPTS_H
#define _LWIPOPTS_H

#define NO_SYS                      1
#define LWIP_SOCKET                 0
#define MEM_LIBC_MALLOC             0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    8000
#define MEMP_NUM_TCP_SEG            32
#define MEMP_NUM_ARP_QUEUE          10
#define PBUF_POOL_SIZE              24
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    1
#define TCP_MSS                     1460
#define TCP_SND_BUF                 (8 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))
#define LWIP_NETIF_STATUS_CALLBACK  1
#define LWIP_NETIF_LINK_CALLBACK    1
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_NETCONN                0
#define MEM_STATS                   0
#define SYS_STATS                   0
#define MEMP_STATS                  0
#define LINK_STATS                  0
#define LWIP_CHKSUM_ALGORITHM       3
#define LWIP_DHCP                   1
#define LWIP_IPV4                   1
#define LWIP_TCP                    1
#define LWIP_UDP                    1
#define LWIP_DNS                    1 // needed to resolve generativelanguage.googleapis.com
#define LWIP_TCP_KEEPALIVE          1
#define LWIP_NETIF_TX_SINGLE_PBUF   1
#define DHCP_DOES_ARP_CHECK         0
#define LWIP_DHCP_DOES_ACD_CHECK    0

/* TCP_WND must be strictly greater than the maximum raw TLS record size (see upstream comment:
   a 16384-byte plaintext TLS record expands to ~16413 raw bytes). Using 2x allows one record in
   flight while the previous one is being acked; too small a window deadlocks the handshake. */
#define TCP_WND  32768

#define LWIP_ALTCP               1
#define LWIP_ALTCP_TLS           1
#define LWIP_ALTCP_TLS_MBEDTLS   1

#endif
