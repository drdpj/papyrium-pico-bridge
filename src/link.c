// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#include "link.h"

#include <stdbool.h>
#include <stdio.h>

#include "centronics.h"
#include "config.h"
#include "discovery.h"
#include "lwip/tcp.h"
#include "pico/time.h"

static struct tcp_pcb *pcb;
static link_state_t state = LINK_IDLE;
static uint32_t sent;               // counter: bytes handed to lwIP
static uint32_t state_since_ms;
static uint32_t last_activity_ms;
static uint32_t backoff_ms = LINK_BACKOFF_MIN_MS;
static unsigned failures;
static bool waiting;                // unsent bytes are being held for batching
static uint32_t waiting_since_ms;
static uint32_t delivered;

static uint32_t now(void) { return to_ms_since_boot(get_absolute_time()); }

static void enter(link_state_t s) {
    state = s;
    state_since_ms = now();
}

static void detach(void) {
    if (!pcb) return;
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
}

// Close (gracefully, or not) and rewind so unacknowledged bytes go again.
static void drop(bool graceful) {
    if (pcb) {
        detach();
        if (!graceful || tcp_close(pcb) != ERR_OK) tcp_abort(pcb);
        pcb = NULL;
    }
    sent = centronics_tail();
    waiting = false;
}

static void failed(const char *why) {
    printf("link: %s; retrying in %lu ms\n", why, (unsigned long)backoff_ms);
    drop(false);
    enter(LINK_BACKOFF);
    // After a few failures the server may have moved or gone: look again.
    if (++failures >= 3 && discovery_state() == DISCOVERY_FOUND) {
        printf("link: rediscovering server\n");
        discovery_start();
    }
}

// ---- lwIP callbacks --------------------------------------------------------

static void on_err(void *arg, err_t err) {
    (void)arg;
    pcb = NULL;                     // already freed by lwIP
    char why[32];
    snprintf(why, sizeof why, "connection error %d", err);
    failed(why);
}

static err_t on_sent(void *arg, struct tcp_pcb *tpcb, u16_t len) {
    (void)arg; (void)tpcb;
#if LINK_LOG_SHORT
    if (len <= 4) {     // debugging aid: show tiny deliveries (e.g. stray bytes)
        uint32_t t = centronics_tail();
        printf("link: short delivery:");
        for (uint32_t i = 0; i < len; i++) printf(" %02X", *centronics_at(t + i));
        printf("\n");
    }
#endif
    centronics_release(len);
    delivered += len;
    last_activity_ms = now();
    return ERR_OK;
}

static err_t on_recv(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    (void)arg; (void)err;
    if (!p) {                       // server closed its side
        printf("link: server closed the connection\n");
        detach();
        pcb = NULL;
        sent = centronics_tail();
        waiting = false;
        enter(LINK_IDLE);
        if (tcp_close(tpcb) != ERR_OK) {
            tcp_abort(tpcb);
            return ERR_ABRT;
        }
        return ERR_OK;
    }
    tcp_recved(tpcb, p->tot_len);   // Papyrium never sends; discard anything
    pbuf_free(p);
    return ERR_OK;
}

static err_t on_connected(void *arg, struct tcp_pcb *tpcb, err_t err) {
    (void)arg;
    if (err != ERR_OK) return err;
    // Keepalive spots a server that vanished without closing.
    ip_set_option(tpcb, SOF_KEEPALIVE);
    tpcb->keep_idle = 10000;
    tpcb->keep_intvl = 2000;
    tpcb->keep_cnt = 4;
    printf("link: connected to %s\n", discovery_name());
    failures = 0;
    backoff_ms = LINK_BACKOFF_MIN_MS;
    last_activity_ms = now();
    enter(LINK_CONNECTED);
    return ERR_OK;
}

// ---- Power-up noise filter -------------------------------------------------

#if LINK_NOISE_FILTER
static uint32_t noise_n;            // size of the all-0xFF burst being watched
static uint32_t noise_changed_ms;   // when it last grew

// True while the unsent bytes could be power-up noise (a short run of 0xFF):
// they are held back, and dropped once nothing more has arrived for
// LINK_NOISE_WAIT_MS. Only call with nothing in flight (sent == tail).
static bool noise_hold(uint32_t t) {
    uint32_t tail = centronics_tail();
    uint32_t n = centronics_head() - tail;
    if (!n || n > LINK_NOISE_MAX_BYTES) {
        noise_n = 0;
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        if (*centronics_at(tail + i) != 0xFF) {
            noise_n = 0;
            return false;
        }
    }
    if (n != noise_n) {
        noise_n = n;
        noise_changed_ms = t;
        return true;
    }
    if (t - noise_changed_ms < LINK_NOISE_WAIT_MS) return true;
    printf("link: dropped power-up noise:");
    for (uint32_t i = 0; i < n; i++) printf(" FF");
    printf("\n");
    centronics_release(n);
    sent = centronics_tail();
    noise_n = 0;
    return true;
}
#else
static bool noise_hold(uint32_t t) { (void)t; return false; }
#endif

// ---- State machine -------------------------------------------------------

static void start_connect(void) {
    pcb = tcp_new_ip_type(IP_GET_TYPE(discovery_addr()));
    if (!pcb) {
        failed("out of memory");
        return;
    }
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, on_recv);
    tcp_sent(pcb, on_sent);
    tcp_err(pcb, on_err);
    sent = centronics_tail();
    err_t err = tcp_connect(pcb, discovery_addr(), discovery_port(), on_connected);
    if (err != ERR_OK) {
        failed("connect refused locally");
        return;
    }
    enter(LINK_CONNECTING);
}

static void pump(uint32_t t) {
    if (sent == centronics_tail() && noise_hold(t)) {
        waiting = false;
        return;
    }
    uint32_t head = centronics_head();
    uint32_t unsent = head - sent;
    if (!unsent) {
        waiting = false;
        return;
    }
    // Batch the trickle from the port into reasonably sized segments.
    if (!waiting) {
        waiting = true;
        waiting_since_ms = t;
    }
    if (unsent < LINK_FLUSH_BYTES && t - waiting_since_ms < LINK_FLUSH_MS) return;

    bool wrote = false;
    while (unsent) {
        uint32_t room = tcp_sndbuf(pcb);
        if (!room || tcp_sndqueuelen(pcb) >= TCP_SND_QUEUELEN - 2) break;
        uint32_t n = centronics_contiguous(sent, unsent);
        if (n > room) n = room;
        if (n > 0xffff) n = 0xffff;
        u8_t flags = TCP_WRITE_FLAG_COPY | ((n < unsent) ? TCP_WRITE_FLAG_MORE : 0);
        // lwIP takes a copy, but the bytes also stay in the ring until
        // on_sent() releases them, so they can be resent on a new connection.
        err_t err = tcp_write(pcb, centronics_at(sent), (u16_t)n, flags);
        if (err == ERR_MEM) break;
        if (err != ERR_OK) {
            failed("write failed");
            return;
        }
        sent += n;
        unsent -= n;
        wrote = true;
    }
    if (wrote) {
        tcp_output(pcb);
        last_activity_ms = t;
    }
    if (!unsent) waiting = false;
}

void link_init(void) {
    sent = centronics_tail();
    enter(LINK_IDLE);
}

void link_poll(uint32_t t) {
    bool pending = centronics_head() != centronics_tail();

    switch (state) {
    case LINK_IDLE:
        if (pending && !noise_hold(t) && discovery_state() == DISCOVERY_FOUND) start_connect();
        break;
    case LINK_CONNECTING:
        if (t - state_since_ms >= LINK_CONNECT_TIMEOUT_MS) failed("connect timed out");
        break;
    case LINK_CONNECTED:
        pump(t);
        if (!pending && t - last_activity_ms >= LINK_IDLE_CLOSE_MS) {
            printf("link: idle, closing (%lu bytes delivered so far)\n", (unsigned long)delivered);
            drop(true);
            enter(LINK_IDLE);
        }
        break;
    case LINK_BACKOFF:
        if (t - state_since_ms >= backoff_ms) {
            backoff_ms = backoff_ms * 2 > LINK_BACKOFF_MAX_MS ? LINK_BACKOFF_MAX_MS : backoff_ms * 2;
            enter(LINK_IDLE);
        }
        break;
    }
}

void link_reset(void) {
    drop(false);
    enter(LINK_IDLE);
}

link_state_t link_state(void) { return state; }
uint32_t link_bytes_delivered(void) { return delivered; }
