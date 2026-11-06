// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#ifndef LINK_H
#define LINK_H

#include <stdint.h>

// TCP connection to the Papyrium server.
//
// Connects when the parallel port has data waiting, streams it, and closes
// again after LINK_IDLE_CLOSE_MS of quiet. Papyrium serves one connection at
// a time and does not end a job on disconnect, so short-lived connections
// keep the printer free for other clients without splitting jobs.
//
// Bytes are released back to the port only once the server has ACKed them;
// anything unacknowledged when a connection fails is sent again on the next.

typedef enum {
    LINK_IDLE,
    LINK_CONNECTING,
    LINK_CONNECTED,
    LINK_BACKOFF,
} link_state_t;

void link_init(void);
void link_poll(uint32_t now_ms);
void link_reset(void);              // WiFi went away: drop everything
link_state_t link_state(void);
uint32_t link_bytes_delivered(void);

#endif
