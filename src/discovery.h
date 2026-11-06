// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#ifndef DISCOVERY_H
#define DISCOVERY_H

#include <stdbool.h>
#include <stdint.h>
#include "lwip/ip_addr.h"

// Finds the Papyrium server, in order of preference:
//   1. PAPYRIUM_HOST set at build time: an IP literal, a DNS name, or a
//      name.local resolved over mDNS.
//   2. Otherwise browse DNS-SD for a Papyrium server advertised as a printer
//      (_pdl-datastream._tcp, preferably with a _papyrium subtype) or under
//      _papyrium._tcp, optionally only the instance named PAPYRIUM_INSTANCE.

typedef enum {
    DISCOVERY_IDLE,
    DISCOVERY_SEARCHING,
    DISCOVERY_FOUND,
} discovery_state_t;

void discovery_init(struct netif *netif);

// Start (or restart) a search, forgetting any previous result.
void discovery_start(void);

// Call regularly from the main loop.
void discovery_poll(uint32_t now_ms);

discovery_state_t discovery_state(void);

// Valid when discovery_state() == DISCOVERY_FOUND.
const ip_addr_t *discovery_addr(void);
uint16_t discovery_port(void);
const char *discovery_name(void);   // human-readable, for logging

#endif
