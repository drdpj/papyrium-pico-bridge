// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#include "discovery.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "settings.h"
#include "lwip/apps/mdns.h"
#include "lwip/apps/mdns_domain.h"
#include "lwip/dns.h"
#include "lwip/prot/dns.h"

static struct netif *the_netif;
static discovery_state_t state = DISCOVERY_IDLE;

static ip_addr_t found_addr;
static uint16_t found_port;
static char found_name[160];

static uint32_t last_attempt_ms;
static bool attempt_due;
static bool dns_pending;

// What the bridge browses for. A Papyrium server may advertise itself:
//   * as an ordinary raw-port printer (_pdl-datastream._tcp, port 9100) with
//     a "_papyrium" DNS-SD subtype, which picks out Papyrium exactly;
//   * as an ordinary raw-port printer without the subtype, in which case it
//     is accepted only if its instance name or a TXT value mentions
//     "papyrium", so the bridge never sends ESC/P to a real network printer;
//   * under the bridge's own _papyrium._tcp type (papyrium-advertise.py,
//     papyrium.service).
typedef struct {
    const char *service;        // passed to mdns_search_service, without ._tcp
    bool needs_papyrium_tag;
} browse_t;

static const browse_t browses[] = {
    {"_papyrium._sub._pdl-datastream", false},
    {"_pdl-datastream", true},
    {"_papyrium", false},
};
#define N_BROWSES (sizeof browses / sizeof browses[0])
static bool search_active[N_BROWSES];
static uint8_t search_id[N_BROWSES];

// Records gathered from one mDNS response packet. Responders put the SRV,
// TXT and A records in the additional section of the PTR answer, so one
// packet normally carries everything. A host may advertise several services.
#define MAX_SERVICES 4
#define MAX_A_RECORDS 4
typedef struct {
    struct mdns_domain name;    // instance._pdl-datastream._tcp.local
    bool have_srv;
    bool tagged;                // TXT mentions papyrium
    uint16_t port;
    struct mdns_domain target;
} service_rec_t;

static struct {
    int n_svc;
    service_rec_t svc[MAX_SERVICES];
    int n_a;
    struct {
        struct mdns_domain host;
        ip4_addr_t ip;
    } a[MAX_A_RECORDS];
} pkt;

// ---- Encoded-name helpers ------------------------------------------------

// "\x07myhost\x05local\x00" -> "myhost.local"
static void domain_to_str(const uint8_t *enc, size_t len, char *out, size_t outlen) {
    size_t o = 0, i = 0;
    while (i < len && enc[i] && o + 1 < outlen) {
        uint8_t l = enc[i++];
        if (o) out[o++] = '.';
        for (uint8_t k = 0; k < l && i < len && o + 1 < outlen; k++) out[o++] = (char)enc[i++];
    }
    out[o] = '\0';
}

static void first_label(const uint8_t *enc, size_t len, char *out, size_t outlen) {
    size_t n = (len && enc[0] < len) ? enc[0] : 0;
    if (n >= outlen) n = outlen - 1;
    memcpy(out, enc + 1, n);
    out[n] = '\0';
}

static bool domain_equal(const struct mdns_domain *a, const struct mdns_domain *b) {
    if (a->length != b->length) return false;
    for (uint16_t i = 0; i < a->length; i++) {
        uint8_t x = a->name[i], y = b->name[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return false;
    }
    return true;
}

// ---- Result handling -----------------------------------------------------

static void stop_searches(void) {
    for (size_t i = 0; i < N_BROWSES; i++) {
        if (search_active[i]) {
            mdns_search_stop(search_id[i]);
            search_active[i] = false;
        }
    }
}

static void set_found(const ip_addr_t *addr, uint16_t port, const char *name) {
    ip_addr_copy(found_addr, *addr);
    found_port = port;
    snprintf(found_name, sizeof found_name, "%s (%s:%u)", name, ipaddr_ntoa(addr), port);
    state = DISCOVERY_FOUND;
    stop_searches();
    printf("discovery: found %s\n", found_name);
}

// Bumped by discovery_start(), so a lookup from before a settings change
// can't supply the answer to the new search.
static uint16_t generation;

static void dns_found_cb(const char *name, const ip_addr_t *ipaddr, void *arg) {
    uint16_t port = (uint16_t)(uintptr_t)arg;
    uint16_t gen = (uint16_t)((uintptr_t)arg >> 16);
    dns_pending = false;
    if (state != DISCOVERY_SEARCHING || gen != generation) return;
    if (ipaddr) {
        set_found(ipaddr, port, name);
    } else {
        printf("discovery: could not resolve %s\n", name);
    }
}

static void resolve_hostname(const char *host, uint16_t port) {
    ip_addr_t addr;
    err_t err = dns_gethostbyname(host, &addr, dns_found_cb,
                                  (void *)(((uintptr_t)generation << 16) | port));
    if (err == ERR_OK) {
        set_found(&addr, port, host);
    } else if (err == ERR_INPROGRESS) {
        dns_pending = true;
    } else {
        printf("discovery: lookup of %s failed (%d)\n", host, err);
    }
}

static service_rec_t *service_for(const struct mdns_domain *name) {
    for (int i = 0; i < pkt.n_svc; i++)
        if (domain_equal(&pkt.svc[i].name, name)) return &pkt.svc[i];
    if (pkt.n_svc == MAX_SERVICES) return NULL;
    service_rec_t *s = &pkt.svc[pkt.n_svc++];
    memset(s, 0, sizeof *s);
    s->name = *name;
    return s;
}

static bool mentions_papyrium(const uint8_t *p, size_t len) {
    static const char word[] = "papyrium";
    for (size_t i = 0; i + 8 <= len; i++) {
        size_t k = 0;
        while (k < 8 && (p[i + k] | 0x20) == (uint8_t)word[k]) k++;
        if (k == 8) return true;
    }
    return false;
}

// Pick the first acceptable service in the packet and find its address.
static void conclude(const browse_t *browse) {
    for (int i = 0; i < pkt.n_svc; i++) {
        service_rec_t *s = &pkt.svc[i];
        if (!s->have_srv) continue;
        char instance[64];
        first_label(s->name.name, s->name.length, instance, sizeof instance);
        const char *wanted = settings_get()->instance;
        if (wanted[0] && strcasecmp(instance, wanted) != 0) {
            printf("discovery: ignoring \"%s\" (not the configured instance)\n", instance);
            continue;
        }
        if (browse->needs_papyrium_tag && !s->tagged &&
            !mentions_papyrium((const uint8_t *)instance, strlen(instance))) {
            printf("discovery: ignoring printer \"%s\" (not Papyrium)\n", instance);
            continue;
        }
        for (int j = 0; j < pkt.n_a; j++) {
            if (domain_equal(&pkt.a[j].host, &s->target)) {
                ip_addr_t addr;
                ip_addr_copy_from_ip4(addr, pkt.a[j].ip);
                set_found(&addr, s->port, instance);
                return;
            }
        }
        // No address record in the packet: look the target host up separately.
        if (!dns_pending) {
            char host[MDNS_DOMAIN_MAXLEN];
            domain_to_str(s->target.name, s->target.length, host, sizeof host);
            printf("discovery: \"%s\" is on %s:%u, resolving\n", instance, host, s->port);
            resolve_hostname(host, s->port);
        }
        return;
    }
}

static void mdns_result_cb(struct mdns_answer *answer, const char *varpart, int varlen,
                           int flags, void *arg) {
    const browse_t *browse = arg;
    if (flags & MDNS_SEARCH_RESULT_FIRST) memset(&pkt, 0, sizeof pkt);

    switch (answer->info.type) {
    case DNS_RRTYPE_SRV: {
        if (varlen <= 6) break;
        service_rec_t *s = service_for(&answer->info.domain);
        if (!s || s->have_srv) break;
        const uint8_t *v = (const uint8_t *)varpart;
        s->port = (uint16_t)((v[4] << 8) | v[5]);
        uint16_t tlen = (uint16_t)(varlen - 6);
        if (tlen > sizeof s->target.name) tlen = sizeof s->target.name;
        memcpy(s->target.name, v + 6, tlen);
        s->target.length = tlen;
        s->have_srv = true;
        break;
    }
    case DNS_RRTYPE_TXT: {
        service_rec_t *s = service_for(&answer->info.domain);
        if (s && mentions_papyrium((const uint8_t *)varpart, (size_t)varlen)) s->tagged = true;
        break;
    }
    case DNS_RRTYPE_A:
        if (varlen == 4 && pkt.n_a < MAX_A_RECORDS) {
            pkt.a[pkt.n_a].host = answer->info.domain;
            memcpy(&pkt.a[pkt.n_a].ip, varpart, 4);
            pkt.n_a++;
        }
        break;
    default:
        break;
    }

    if ((flags & MDNS_SEARCH_RESULT_LAST) && state == DISCOVERY_SEARCHING) conclude(browse);
}

// ---- Public API ----------------------------------------------------------

void discovery_init(struct netif *netif) {
    the_netif = netif;
    mdns_resp_init();
    mdns_resp_add_netif(netif, BRIDGE_HOSTNAME);
}

void discovery_start(void) {
    stop_searches();
    generation++;
    dns_pending = false;
    state = DISCOVERY_SEARCHING;
    attempt_due = true;
}

static void attempt(void) {
    const settings_t *cfg = settings_get();
    if (cfg->host[0]) {
        ip_addr_t addr;
        if (ipaddr_aton(cfg->host, &addr)) {
            set_found(&addr, cfg->port, cfg->host);
        } else if (!dns_pending) {
            resolve_hostname(cfg->host, cfg->port);
        }
        return;
    }
    stop_searches();
    for (size_t i = 0; i < N_BROWSES; i++) {
        err_t err = mdns_search_service(NULL, browses[i].service, DNSSD_PROTO_TCP, the_netif,
                                        mdns_result_cb, (void *)&browses[i], &search_id[i]);
        search_active[i] = (err == ERR_OK);
        if (err != ERR_OK) printf("discovery: mdns search for %s failed (%d)\n", browses[i].service, err);
    }
}

void discovery_poll(uint32_t now_ms) {
    if (state != DISCOVERY_SEARCHING) return;
    if (attempt_due || now_ms - last_attempt_ms >= DISCOVERY_RETRY_MS) {
        attempt_due = false;
        last_attempt_ms = now_ms;
        attempt();
    }
}

discovery_state_t discovery_state(void) { return state; }
const ip_addr_t *discovery_addr(void) { return &found_addr; }
uint16_t discovery_port(void) { return found_port; }
const char *discovery_name(void) { return found_name; }
