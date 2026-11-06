// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#ifndef CENTRONICS_H
#define CENTRONICS_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

// The parallel port feeds a ring buffer through a PIO state machine.
//
// Indices are free-running 32-bit byte counters; position = index % RING_SIZE.
//   head: next byte the port will write   (advanced in the PIO IRQ)
//   tail: oldest byte not yet released     (advanced by the network side,
//         only once the server has acknowledged it)
// The network side keeps its own "sent" counter between the two.

void centronics_init(void);

uint32_t centronics_head(void);
uint32_t centronics_tail(void);

// Pointer to the byte at counter `index`. Valid until released.
const uint8_t *centronics_at(uint32_t index);

// Bytes from `index` that are contiguous in memory (up to `limit`).
uint32_t centronics_contiguous(uint32_t index, uint32_t limit);

// The server has acknowledged `n` more bytes: free them for the port.
void centronics_release(uint32_t n);

// True while the port is being held off because the buffer is full.
bool centronics_stalled(void);

// Status lines shown to the computer.
void centronics_set_online(bool online);

#endif
