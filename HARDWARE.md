# Hardware

| Build | Status |
|-------|--------|
| [Pico 2 W wired directly to a BBC Micro](#pico-2-w-direct-to-a-bbc-micro) | **Built and tested** on a real BBC Micro |
| [Buffered, for the Pico W or any Centronics host](#buffered-pico-w-or-any-centronics-host) | **Not built yet**: the design below is untested |

## Pinout

The Pico W and Pico 2 W have the same header pinout, so the pin numbers are
the same for both boards. "Pin" is the physical pin on the 40-pin header: pin
1 is top left with the USB socket at the top, numbered down the left side
(1–20), then up the right (21–40).

| Signal  | Dir | GPIO | Pin | Notes |
|---------|-----|------|-----|-------|
| D0–D7   | in  | GP2–GP9 | 4, 5, 6, 7, 9, 10, 11, 12 | |
| nSTROBE | in  | GP10 | 14 | |
| BUSY    | out | GP11 | 15 | PIO side-set |
| nACK    | out | GP12 | 16 | PIO side-set, 5 µs pulse |
| SELECT  | out | GP13 | 17 | held high (online) |
| nERROR  | out | GP14 | 19 | held high (no error) |
| GND     |     | GND  | 3, 8, 13, 18 (any) | common ground |

Other useful pins:

| Function | GPIO | Pin |
|----------|------|-----|
| Debug UART TX (115200 baud) | GP0 | 1 |
| Debug UART RX | GP1 | 2 |
| 3V3(OUT) | — | 36 |
| VSYS (power in, 1.8–5.5 V, if not powered from USB) | — | 39 |
| VBUS (5 V when powered from USB) | — | 40 |

Everything on the parallel side, grounds included, is on the left-hand row
(pins 1–20). Pins are set in `src/config.h`. D0–D7 and nSTROBE must stay
consecutive, as must BUSY and nACK.

## Pico 2 W direct to a BBC Micro

This is the build that has been made and tested. The BBC's printer port is a
26-way IDC header under the machine, and a plain 26-way ribbon from it to a
26-way header on the bridge does the whole job. The BBC has no BUSY, so BUSY,
SELECT and nERROR are left unconnected.

The odd pins are on one row and the even pins on the other. Pin 1 is
marked with a triangle on IDC connectors and is at one end of the odd row.

| BBC pin | Signal | GPIO | Pico pin | In series |
|---------|--------|------|----------|-----------|
| 1       | STB    | GP10 | 14       | 1–2.2 kΩ (optional, see below) |
| 3       | PA0    | GP2  | 4        | 1–2.2 kΩ (optional) |
| 5       | PA1    | GP3  | 5        | 1–2.2 kΩ (optional) |
| 7       | PA2    | GP4  | 6        | 1–2.2 kΩ (optional) |
| 9       | PA3    | GP5  | 7        | 1–2.2 kΩ (optional) |
| 11      | PA4    | GP6  | 9        | 1–2.2 kΩ (optional) |
| 13      | PA5    | GP7  | 10       | 1–2.2 kΩ (optional) |
| 15      | PA6    | GP8  | 11       | 1–2.2 kΩ (optional) |
| 17      | PA7    | GP9  | 12       | 1–2.2 kΩ (optional) |
| 19      | ACK    | GP12 | 16       | none (see below) |
| 2–18 even, 20, 22, 24 | 0V | GND | 3, 8, 13, 18 | — |
| 21, 23, 25, 26 | N/C | — | — | — |

### Why it can be connected directly, and being careful

The BBC drives its printer port with 5 V TTL. The Pico 2 W's RP2350 has
5 V tolerant digital GPIOs, which is why no level shifter is needed. The
tolerance only holds **while the Pico is powered** (IOVDD at 3.3 V), though.
5 V on the pins of an unpowered or still-starting Pico can damage it. So:

* power the Pico **before** the BBC, and switch the BBC off **first**;
* better, fit the series resistors in the table on STB and the data lines.
  They limit the current if you get the order wrong, and they make no
  difference to timing at the BBC's speeds;
* or power the Pico from the BBC itself (below), so it's always on when the
  BBC is.

**ACK** is an output from the Pico at 3.3 V, which is a solid high for the
6522. **Don't put a large series resistor in this line.** The BBC pulls its
ACK input (CA1) up to 5 V, so a series resistor forms a divider with that
pull-up and the low pulse may not get below the 6522's threshold. A 1.2 kΩ
resistor was tried on a real BBC: it received the first byte, then never saw
an ACK and stopped. Connect ACK directly, or if you want some protection use
a much smaller resistor (100–220 Ω, which is untested).

**This does not apply to the Pico W.** The RP2040's GPIOs are not 5 V
tolerant even when powered, so a Pico W needs the
[buffered build](#buffered-pico-w-or-any-centronics-host).

### Powering from the BBC

The printer port has no supply, but the User Port next to it has +5 V on
pins 1 and 3 (0 V on the odd pins 5–19). Feed it through a Schottky diode
(such as a 1N5817 or BAT54, anode to the BBC) into the Pico's VSYS, pin 39.
The diode stops the BBC and a USB cable powering each other when both are
plugged in. A Pico 2 W typically draws under 100 mA, which the BBC's 5 V
supply has plenty of room for.

## Buffered: Pico W, or any Centronics host

> **Not built or tested yet.** This is the intended design for a Pico W
> (whose RP2040 is not 5 V tolerant) and for computers with a standard 36-pin
> Centronics printer port. Treat it as a starting point, not a proven
> circuit.

Every input from the computer goes through a 74LVC245 (or '541) powered from
3V3. LVC inputs accept 5 V. The outputs can drive TTL inputs directly at
3.3 V, since V_IH is 2.0 V. If you have 5 V available and want proper levels,
use a 74HCT245 at 5 V.

| Signal  | Dir | GPIO | Pico pin | Centronics 36-pin | Notes |
|---------|-----|------|----------|-------------------|-------|
| D0      | in  | GP2  | 4        | 2                 | via 74LVC245 |
| D1      | in  | GP3  | 5        | 3                 | via 74LVC245 |
| D2      | in  | GP4  | 6        | 4                 | via 74LVC245 |
| D3      | in  | GP5  | 7        | 5                 | via 74LVC245 |
| D4      | in  | GP6  | 9        | 6                 | via 74LVC245 |
| D5      | in  | GP7  | 10       | 7                 | via 74LVC245 |
| D6      | in  | GP8  | 11       | 8                 | via 74LVC245 |
| D7      | in  | GP9  | 12       | 9                 | via 74LVC245 |
| nSTROBE | in  | GP10 | 14       | 1                 | via 74LVC245 |
| BUSY    | out | GP11 | 15       | 11                | |
| nACK    | out | GP12 | 16       | 10                | |
| SELECT  | out | GP13 | 17       | 13                | |
| nERROR  | out | GP14 | 19       | 32                | |
| PE      | —   | —    | —        | 12                | tie to GND (paper present) |
| GND     |     | GND  | 3, 8, 13, 18 (any) | 19–30, 33 | common ground |
| 3V3     |     | 3V3(OUT) | 36   | —                 | powers the 74LVC245 (VCC); not to the cable |

With a 36-pin Centronics socket on the bridge, a computer's standard printer
lead should plug straight in. That includes the BBC Micro's
26-way-IDC-to-Centronics lead.
