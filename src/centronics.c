// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#include "centronics.h"

#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "centronics.pio.h"

#define RING_MASK (RING_SIZE - 1u)

static uint8_t ring[RING_SIZE] __attribute__((aligned(4)));
static volatile uint32_t head;     // written only by the IRQ
static volatile uint32_t tail;     // written only by the main loop
static volatile bool stalled;

static PIO pio = pio0;
static uint sm;

static inline void rx_irq_enable(bool on) {
    pio_set_irq0_source_enabled(pio, (enum pio_interrupt_source)(pis_sm0_rx_fifo_not_empty + sm), on);
}

// Drain the PIO RX FIFO into the ring. If the ring is full, leave bytes in
// the FIFO and mask the interrupt; the state machine then stalls on its
// next `push`, holding BUSY high and withholding ACK.
static void __isr __not_in_flash_func(pio_rx_isr)(void) {
    uint32_t h = head;
    while (!pio_sm_is_rx_fifo_empty(pio, sm)) {
        if (h - tail >= RING_SIZE) {
            stalled = true;
            rx_irq_enable(false);
            break;
        }
        ring[h & RING_MASK] = (uint8_t)pio_sm_get(pio, sm);
        h++;
    }
    __dmb();
    head = h;
}

void centronics_init(void) {
    gpio_init(PIN_SELECT);
    gpio_set_dir(PIN_SELECT, GPIO_OUT);
    gpio_init(PIN_NERROR);
    gpio_set_dir(PIN_NERROR, GPIO_OUT);
    gpio_put(PIN_NERROR, 1);
    centronics_set_online(true);

    sm = (uint)pio_claim_unused_sm(pio, true);
    uint offset = pio_add_program(pio, &centronics_program);

    irq_set_exclusive_handler(PIO0_IRQ_0, pio_rx_isr);
    irq_set_enabled(PIO0_IRQ_0, true);
    rx_irq_enable(true);

    centronics_program_init(pio, sm, offset, PIN_D0, PIN_BUSY, PIO_CLOCK_HZ);
}

uint32_t centronics_head(void) {
    uint32_t h = head;
    __dmb();
    return h;
}

uint32_t centronics_tail(void) { return tail; }

const uint8_t *centronics_at(uint32_t index) { return &ring[index & RING_MASK]; }

uint32_t centronics_contiguous(uint32_t index, uint32_t limit) {
    uint32_t to_end = RING_SIZE - (index & RING_MASK);
    return limit < to_end ? limit : to_end;
}

void centronics_release(uint32_t n) {
    if (!n) return;
    __dmb();
    tail += n;
    if (stalled) {
        stalled = false;
        rx_irq_enable(true);    // level-triggered: fires at once if bytes wait
    }
}

bool centronics_stalled(void) { return stalled; }

void centronics_set_online(bool online) { gpio_put(PIN_SELECT, online); }
