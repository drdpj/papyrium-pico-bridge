// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later

// Feeds a real mDNS response (captured from python-zeroconf) through the
// real lwIP mDNS code into the bridge's discovery.c.
#include <stdio.h>
#include <string.h>
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/ip4.h"
#include "lwip/udp.h"
#include "lwip/timeouts.h"
#include "lwip/prot/ip4.h"
#include "lwip/prot/udp.h"
#include "discovery.h"
#include "settings.h"

u32_t sys_now(void) { static u32_t t; return t += 10; }

static int queries_sent;
static int saw_papyrium_query;

static err_t out(struct netif *n, struct pbuf *p, const ip4_addr_t *dst) {
    (void)n;
    u8_t buf[1600];
    u16_t len = pbuf_copy_partial(p, buf, sizeof buf, 0);
    queries_sent++;
    for (u16_t i = 0; i + 9 <= len; i++)
        if (!memcmp(buf + i, "\x09_papyrium", 10)) saw_papyrium_query = 1;
    (void)dst;
    return ERR_OK;
}

static err_t nif_init(struct netif *n) {
    n->name[0] = 't'; n->name[1] = '0';
    n->mtu = 1500;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_IGMP | NETIF_FLAG_LINK_UP;
    n->output = out;
    return ERR_OK;
}

static void inject(struct netif *n, const u8_t *payload, size_t plen) {
    size_t total = IP_HLEN + UDP_HLEN + plen;
    struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)total, PBUF_POOL);
    u8_t pkt[2048] = {0};
    pkt[0] = 0x45; pkt[2] = total >> 8; pkt[3] = total & 0xff;
    pkt[8] = 255; pkt[9] = IP_PROTO_UDP;
    memcpy(pkt + 12, "\xc0\x00\x02\x02", 4);       // 192.0.2.2
    memcpy(pkt + 16, "\xe0\x00\x00\xfb", 4);       // 224.0.0.251
    u8_t *u = pkt + IP_HLEN;
    u[0] = 5353 >> 8; u[1] = 5353 & 0xff; u[2] = 5353 >> 8; u[3] = 5353 & 0xff;
    u[4] = (UDP_HLEN + plen) >> 8; u[5] = (UDP_HLEN + plen) & 0xff;
    memcpy(u + UDP_HLEN, payload, plen);
    pbuf_take(p, pkt, (u16_t)total);
    n->input(p, n);
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    u8_t resp[2048];
    size_t rlen = fread(resp, 1, sizeof resp, f);
    fclose(f);
    int expect_found = argc > 2 && !strcmp(argv[2], "found");

    settings_init();    // instance filter comes from -DPAPYRIUM_INSTANCE
    lwip_init();
    struct netif nif;
    ip4_addr_t ip, mask, gw;
    IP4_ADDR(&ip, 192, 0, 2, 50); IP4_ADDR(&mask, 255, 255, 255, 0); IP4_ADDR(&gw, 192, 0, 2, 1);
    netif_add(&nif, &ip, &mask, &gw, NULL, nif_init, ip4_input);
    netif_set_default(&nif);
    netif_set_up(&nif);

    discovery_init(&nif);
    discovery_start();
    discovery_poll(0);
    printf("query sent: %s\n", saw_papyrium_query ? "yes" : "NO");

    inject(&nif, resp, rlen);
    sys_check_timeouts();

    discovery_state_t s = discovery_state();
    printf("state: %s\n", s == DISCOVERY_FOUND ? "FOUND" : s == DISCOVERY_SEARCHING ? "SEARCHING" : "IDLE");
    if (s == DISCOVERY_FOUND) printf("server: %s\n", discovery_name());

    int ok = saw_papyrium_query &&
             (expect_found ? (s == DISCOVERY_FOUND && discovery_port() == 9100 &&
                              ip4_addr_get_u32(ip_2_ip4(discovery_addr())) == ipaddr_addr(argv[3]))
                           : s == DISCOVERY_SEARCHING);
    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
