#!/usr/bin/env python3
# Copyright (C) 2026 Daniel Jameson
# SPDX-License-Identifier: GPL-3.0-or-later
"""Cycle-level check of the Centronics PIO program against simulated hosts.

Decodes the instruction words pioasm generated (build/centronics.pio.h) and
runs them against two host models:

  * BBC Micro style: ~1 us strobe from the 6522's CA2 pulse mode, data and
    strobe together, next byte only after nACK (CA1). Ignores BUSY.
  * PC style: waits for BUSY low, 0.5 us setup, 0.5 us strobe, 0.5 us hold.
    Ignores nACK.

and checks every byte arrives once, in order, including when the CPU stops
draining the FIFO for a while (ring buffer full) and later resumes.

    python pio_sim.py ../build/centronics.pio.h
"""

import re
import sys

NS_PER_CYCLE = 100  # PIO at 10 MHz


def load(header):
    text = open(header).read()
    words = [int(w, 16) for w in re.findall(r"0x([0-9a-f]{4}),\s*//\s*\d+:", text)]
    wrap_target = int(re.search(r"centronics_wrap_target (\d+)", text).group(1))
    wrap = int(re.search(r"centronics_wrap (\d+)", text).group(1))
    return words, wrap_target, wrap


class SM:
    def __init__(self, prog, wrap_target, wrap):
        self.prog, self.wrap_target, self.wrap = prog, wrap_target, wrap
        self.pc = 0     # the program's first instruction runs once, before the loop
        self.x = 0
        self.isr = 0
        self.fifo = []
        self.delay = 0
        self.side = 0b10            # BUSY low, nACK high (initial pin state)

    def step(self, pins):
        """One PIO cycle. pins: int, bit 0..7 data, bit 8 nSTROBE."""
        if self.delay:
            self.delay -= 1
            return
        w = self.prog[self.pc]
        op = w >> 13
        self.side = (w >> 11) & 3
        delay = (w >> 8) & 7
        nxt = self.pc + 1 if self.pc != self.wrap else self.wrap_target
        if op == 0b001:                                         # WAIT pin
            pol, src, idx = (w >> 7) & 1, (w >> 5) & 3, w & 31
            assert src == 1
            if ((pins >> idx) & 1) != pol:
                return                                          # stall
        elif op == 0b010:                                       # IN pins
            n = w & 31 or 32
            self.isr = ((self.isr << n) | (pins & ((1 << n) - 1))) & 0xFFFFFFFF
        elif op == 0b100 and not (w >> 7) & 1:                  # PUSH
            if len(self.fifo) >= 8:
                assert (w >> 5) & 1
                return                                          # block
            self.fifo.append(self.isr)
            self.isr = 0
        elif op == 0b111:                                       # SET
            assert (w >> 5) & 7 == 1
            self.x = w & 31
        elif op == 0b000:                                       # JMP x--
            cond, addr = (w >> 5) & 7, w & 31
            assert cond == 2
            take = self.x != 0
            self.x = (self.x - 1) & 0xFFFFFFFF
            if take:
                nxt = addr
        else:
            raise ValueError(hex(w))
        self.pc = nxt
        self.delay = delay

    busy = property(lambda s: s.side & 1)
    nack = property(lambda s: (s.side >> 1) & 1)


def run(prog, wrap_target, wrap, host, data, drain_pause=None, max_us=200000):
    sm = SM(prog, wrap_target, wrap)
    got = []
    gen = host(data)
    pins = next(gen)
    acks = 0
    prev_nack = 1
    t = 0
    while t < max_us * 1000:
        sm.step(pins)
        # CPU drains the FIFO, except during the pause window (ring "full").
        if not (drain_pause and drain_pause[0] <= t < drain_pause[1]):
            got.extend(v & 0xFF for v in sm.fifo)
            sm.fifo.clear()
        if prev_nack and not sm.nack:
            acks += 1
        prev_nack = sm.nack
        try:
            pins = gen.send((t, sm.busy, sm.nack))
        except StopIteration:
            break
        t += NS_PER_CYCLE
    got.extend(v & 0xFF for v in sm.fifo)
    return got, acks, t


def bbc_host(data):
    """Data + 1 us strobe together; next byte 20 us after nACK falls."""
    pins = 0x100
    for b in data:
        t, busy, nack = yield pins
        pins = b | 0x000                                       # strobe low with data
        start = t
        while t - start < 1000:
            t, busy, nack = yield pins
        pins = b | 0x100                                       # strobe high
        while nack:                                            # wait for CA1
            t, busy, nack = yield pins
        acked = t
        while t - acked < 20000:
            t, busy, nack = yield pins
    for _ in range(100):
        yield pins


def pc_host(data):
    """Wait for BUSY low, 0.5 us setup, 0.5 us strobe, 0.5 us hold."""
    pins = 0x100
    t, busy, nack = yield pins
    for b in data:
        while busy:
            t, busy, nack = yield pins
        for phase, p in ((500, b | 0x100), (500, b), (500, b | 0x100)):
            start = t
            while t - start < phase:
                t, busy, nack = (yield (pins := p))
        t, busy, nack = yield pins       # let BUSY rise before checking again
    for _ in range(100):
        yield pins


def main():
    prog, wt, wr = load(sys.argv[1] if len(sys.argv) > 1 else "../build/centronics.pio.h")
    data = list(range(256)) * 2
    ok = True
    for name, host in (("BBC", bbc_host), ("PC", pc_host)):
        for pause in (None, (100_000, 3_000_000)):
            got, acks, t = run(prog, wt, wr, host, data, pause, max_us=400000)
            good = got == data
            ok &= good
            label = f"{name:3} {'with 3 ms stall' if pause else 'free-running':16}"
            print(f"{label} {len(got)}/{len(data)} bytes, {acks} ACKs, "
                  f"{t / 1000 / len(data):.1f} us/byte  {'PASS' if good else 'FAIL'}")
    # Pulse widths: nACK low time and BUSY time for one byte.
    sm = SM(prog, wt, wr)
    trace = []
    gen = bbc_host([0x55])
    pins = next(gen)
    for i in range(400):
        sm.step(pins)
        sm.fifo.clear()
        trace.append((sm.busy, sm.nack))
        try:
            pins = gen.send((i * NS_PER_CYCLE, sm.busy, sm.nack))
        except StopIteration:
            break
    ack_ns = sum(1 for b, a in trace if not a) * NS_PER_CYCLE
    print(f"nACK pulse width: {ack_ns / 1000:.1f} us")
    ok &= 4000 <= ack_ns <= 6000
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
