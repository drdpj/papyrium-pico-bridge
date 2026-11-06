// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#ifndef CONFIG_H
#define CONFIG_H

// ---- Pin assignment ------------------------------------------------------
// All parallel-port inputs must pass through a 5V-tolerant buffer powered
// from 3V3 (74LVC245 / 74LVC541): RP2040 GPIOs are not 5V tolerant.
//
// D0..D7 and nSTROBE must be consecutive: the PIO reads them as one group.
#define PIN_D0          2       // D0..D7 = GP2..GP9
#define PIN_NSTROBE     (PIN_D0 + 8)   // GP10
// BUSY and nACK must be consecutive, BUSY first (PIO side-set pins).
#define PIN_BUSY        11
#define PIN_NACK        12
// Static status lines, driven by firmware. PE (paper end) should be tied
// low in hardware.
#define PIN_SELECT      13      // high = printer selected / online
#define PIN_NERROR      14      // high = no error

// ---- Parallel timing -----------------------------------------------------
#define PIO_CLOCK_HZ    10000000u   // 100 ns per PIO cycle; ACK pulse ~5 us

// ---- Buffering -----------------------------------------------------------
// Bytes held between the parallel port and the network. When full, the
// port holds BUSY and withholds ACK until the server catches up.
#define RING_SIZE_LOG2  16          // 64 KiB
#define RING_SIZE       (1u << RING_SIZE_LOG2)

// ---- Network behaviour ---------------------------------------------------
#define LINK_IDLE_CLOSE_MS   15000  // close the TCP connection after this much idle
#define LINK_CONNECT_TIMEOUT_MS 5000
#define LINK_BACKOFF_MIN_MS  500
#define LINK_BACKOFF_MAX_MS  10000
#define LINK_FLUSH_BYTES     512    // send as soon as this much is waiting...
#define LINK_FLUSH_MS        10     // ...or when the oldest byte is this old
// Power-up noise filter. When a computer is switched on (or reset) its
// strobe line can dip low a few times while the data lines sit undriven and
// pulled high, so the port latches stray 0xFF bytes. A burst of at most
// LINK_NOISE_MAX_BYTES bytes that are all 0xFF, with nothing else following
// for LINK_NOISE_WAIT_MS, is dropped instead of sent. Any other byte, or a
// longer burst, goes out at once. Set LINK_NOISE_FILTER to 0 to turn it off.
#define LINK_NOISE_FILTER    1
#define LINK_NOISE_MAX_BYTES 4
#define LINK_NOISE_WAIT_MS   300
// Debugging: print the hex of any delivery of 4 bytes or fewer. Typing at the
// computer makes plenty of these, so it is off by default.
#define LINK_LOG_SHORT       0
#define DISCOVERY_RETRY_MS   2000   // re-send the mDNS query this often until found

#endif
