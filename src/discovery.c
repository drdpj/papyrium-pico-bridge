#include "discovery.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "lwip/apps/mdns.h"
#include "lwip/apps/mdns_domain.h"
#include "lwip/dns.h"
#include "lwip/prot/dns.h"

static struct netif *the_netif;
static discovery_state_t state = DISCOVERY_IDLE;

static ip_addr_t found_addr;
static uint16_t found_port;
static char found_name[160];

static bool search_active;
static uint8_t search_id;
static bool dns_pending;
static uint32_t last_attempt_ms;
static bool attempt_due;

// Answers gathered from one mDNS response packet. Responders such as avahi
// put the SRV, TXT and A records in the additional section of the PTR
// answer, so a single packet normally carries everything we need.
#define MAX_A_RECORDS 4
static struct {
    bool have_srv;
    uint16_t port;
    struct mdns_domain target;
    char instance[64];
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

static void set_found(const ip_addr_t *addr, uint16_t port, const char *name) {
    ip_addr_copy(found_addr, *addr);
    found_port = port;
    snprintf(found_name, sizeof found_name, "%s (%s:%u)", name, ipaddr_ntoa(addr), port);
    state = DISCOVERY_FOUND;
    if (search_active) {
        mdns_search_stop(search_id);
        search_active = false;
    }
    printf("discovery: found %s\n", found_name);
}

static void dns_found_cb(const char *name, const ip_addr_t *ipaddr, void *arg) {
    uint16_t port = (uint16_t)(uintptr_t)arg;
    dns_pending = false;
    if (state != DISCOVERY_SEARCHING) return;
    if (ipaddr) {
        set_found(ipaddr, port, name);
    } else {
        printf("discovery: could not resolve %s\n", name);
    }
}

static void resolve_hostname(const char *host, uint16_t port) {
    ip_addr_t addr;
    err_t err = dns_gethostbyname(host, &addr, dns_found_cb, (void *)(uintptr_t)port);
    if (err == ERR_OK) {
        set_found(&addr, port, host);
    } else if (err == ERR_INPROGRESS) {
        dns_pending = true;
    } else {
        printf("discovery: lookup of %s failed (%d)\n", host, err);
    }
}

static void mdns_result_cb(struct mdns_answer *answer, const char *varpart, int varlen,
                           int flags, void *arg) {
    (void)arg;
    if (flags & MDNS_SEARCH_RESULT_FIRST) memset(&pkt, 0, sizeof pkt);

    switch (answer->info.type) {
    case DNS_RRTYPE_SRV: {
        if (pkt.have_srv || varlen <= 6) break;
        char instance[64];
        first_label(answer->info.domain.name, answer->info.domain.length, instance, sizeof instance);
        if (PAPYRIUM_INSTANCE[0] && strcasecmp(instance, PAPYRIUM_INSTANCE) != 0) {
            printf("discovery: ignoring \"%s\"\n", instance);
            break;
        }
        const uint8_t *v = (const uint8_t *)varpart;
        pkt.port = (uint16_t)((v[4] << 8) | v[5]);
        uint16_t tlen = (uint16_t)(varlen - 6);
        if (tlen > sizeof pkt.target.name) tlen = sizeof pkt.target.name;
        memcpy(pkt.target.name, v + 6, tlen);
        pkt.target.length = tlen;
        snprintf(pkt.instance, sizeof pkt.instance, "%s", instance);
        pkt.have_srv = true;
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

    if (!(flags & MDNS_SEARCH_RESULT_LAST) || !pkt.have_srv || state != DISCOVERY_SEARCHING) return;

    for (int i = 0; i < pkt.n_a; i++) {
        if (domain_equal(&pkt.a[i].host, &pkt.target)) {
            ip_addr_t addr;
            ip_addr_copy_from_ip4(addr, pkt.a[i].ip);
            set_found(&addr, pkt.port, pkt.instance);
            return;
        }
    }
    // No address record in the packet: look the target host up separately.
    if (!dns_pending) {
        char host[MDNS_DOMAIN_MAXLEN];
        domain_to_str(pkt.target.name, pkt.target.length, host, sizeof host);
        printf("discovery: \"%s\" is on %s:%u, resolving\n", pkt.instance, host, pkt.port);
        resolve_hostname(host, pkt.port);
    }
}

// ---- Public API ----------------------------------------------------------

void discovery_init(struct netif *netif) {
    the_netif = netif;
    mdns_resp_init();
    mdns_resp_add_netif(netif, BRIDGE_HOSTNAME);
}

void discovery_start(void) {
    if (search_active) {
        mdns_search_stop(search_id);
        search_active = false;
    }
    state = DISCOVERY_SEARCHING;
    attempt_due = true;
}

static void attempt(void) {
    if (PAPYRIUM_HOST[0]) {
        ip_addr_t addr;
        if (ipaddr_aton(PAPYRIUM_HOST, &addr)) {
            set_found(&addr, PAPYRIUM_PORT, PAPYRIUM_HOST);
        } else if (!dns_pending) {
            resolve_hostname(PAPYRIUM_HOST, PAPYRIUM_PORT);
        }
        return;
    }
    if (search_active) mdns_search_stop(search_id);
    err_t err = mdns_search_service(NULL, PAPYRIUM_SERVICE, DNSSD_PROTO_TCP, the_netif,
                                    mdns_result_cb, NULL, &search_id);
    search_active = (err == ERR_OK);
    if (err != ERR_OK) printf("discovery: mdns search failed (%d)\n", err);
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
