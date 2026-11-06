// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#ifndef LWIPOPTS_H
#define LWIPOPTS_H

// lwIP configuration for pico_cyw43_arch_lwip_poll (NO_SYS, single-threaded).

#define NO_SYS                      1
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0
#define MEM_LIBC_MALLOC             0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    24000      // holds TCP_SND_BUF of copied data
#define MEMP_NUM_TCP_SEG            32
#define MEMP_NUM_ARP_QUEUE          10
#define PBUF_POOL_SIZE              24
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    1
#define LWIP_IPV4                   1
#define LWIP_IPV6                   0
#define LWIP_TCP                    1
#define LWIP_UDP                    1
#define LWIP_DNS                    1
#define LWIP_DHCP                   1
#define LWIP_IGMP                   1          // mDNS multicast
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_NETIF_STATUS_CALLBACK  1
#define LWIP_NETIF_LINK_CALLBACK    1
#define LWIP_NETIF_EXT_STATUS_CALLBACK 1
#define LWIP_NETIF_TX_SINGLE_PBUF   1
#define DHCP_DOES_ARP_CHECK         0
#define LWIP_DHCP_DOES_ACD_CHECK    0
#define LWIP_CHKSUM_ALGORITHM       3
#define LWIP_STATS                  0
#define LWIP_STATS_DISPLAY          0

// TCP: room for a good chunk of print data in flight.
#define TCP_MSS                     1460
#define TCP_WND                     (8 * TCP_MSS)
#define TCP_SND_BUF                 (8 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))
#define LWIP_TCP_KEEPALIVE          1          // detect a vanished server

// mDNS: responder (so the bridge is papyrium-bridge.local) and search client.
#define LWIP_MDNS_RESPONDER         1
#define LWIP_MDNS_SEARCH            1
#define MDNS_MAX_SERVICES           1
#define MDNS_MAX_REQUESTS           3          // one per browsed service type
#define LWIP_NUM_NETIF_CLIENT_DATA  1
#define LWIP_DNS_SUPPORT_MDNS_QUERIES 1        // dns_gethostbyname("x.local")
#define MEMP_NUM_UDP_PCB            6
#define MEMP_NUM_SYS_TIMEOUT        (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 8)

#ifndef NDEBUG
#define LWIP_DEBUG                  1
#endif
#define MDNS_DEBUG                  LWIP_DBG_OFF
#define TCP_DEBUG                   LWIP_DBG_OFF

#endif
