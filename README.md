# papyrium-pico-bridge

A Raspberry Pi Pico 2 W that acts as a printer on a vintage computer's
parallel printer port and sends every byte over WiFi to a
[Papyrium](https://github.com/rob-smallshire/papyrium) virtual printer, which
renders the output as PNG and PDF.

```
 BBC Micro / PC / …  ──parallel──▶  Pico 2 W  ──WiFi, raw TCP──▶  papyrium serve
                     ◀─BUSY/ACK──             (found by mDNS)      (Epson FX-80, …)
```

It has been built and tested with a Pico 2 W wired directly to a BBC Micro's
printer port. The firmware also builds for the original Pico W, but that
needs level shifting between the Pico and the computer, and that version of
the hardware hasn't been built yet. Wiring for both is in
[`HARDWARE.md`](HARDWARE.md).

## How it works

* **Parallel port (PIO).** A state machine waits for nSTROBE, latches D0–D7,
  raises BUSY, pushes the byte to the CPU, then pulses nACK for 5 µs. The
  whole handshake is in hardware, so it keeps up with any host. An interrupt
  moves bytes into a 64 KiB ring buffer.
* **Back-pressure.** When the ring buffer is full (the server is slow or
  unreachable), the interrupt stops draining the PIO FIFO, so the state
  machine stalls with BUSY high and no ACK. To the computer that looks like
  a busy printer, and nothing is lost.
* **Network.** A byte is released from the ring buffer only after the server
  has acknowledged it over TCP. If a connection fails, everything
  unacknowledged is sent again on the next one. The bridge connects when there
  is data and closes after 15 s idle. Papyrium doesn't end a job on
  disconnect, and short connections keep its single input free for other
  clients such as Beebium.
* **Discovery.** The bridge looks for the server over mDNS/DNS-SD (see
  [Finding the server](#finding-the-server)). A fixed host can be set
  instead.
* **Setup.** Plug the bridge into any computer's USB and open a terminal to
  choose the WiFi network. The settings are saved in flash (see
  [Setting up over USB](#setting-up-over-usb)).

## Building and flashing

### Prebuilt firmware

Prebuilt firmware for both boards is in `firmware/`, with no WiFi settings
built in:

| Board | File |
|-------|------|
| Pico 2 W (RP2350) | `firmware/papyrium_pico_bridge-pico2_w.uf2` |
| Pico W (RP2040)   | `firmware/papyrium_pico_bridge-pico_w.uf2` |

### Building from source

You need:

* the [Pico SDK](https://github.com/raspberrypi/pico-sdk) 2.x, for lwIP
  2.2's mDNS search (the prebuilt firmware uses 2.3.1), with its submodules;
* an ARM toolchain (`arm-none-eabi-gcc`), CMake 3.13 or later, and Ninja or
  Make.

```sh
export PICO_SDK_PATH=/path/to/pico-sdk

# Pico 2 W
cmake -S . -B build-pico2_w -G Ninja -DPICO_BOARD=pico2_w
ninja -C build-pico2_w

# Pico W (the default board)
cmake -S . -B build -G Ninja
ninja -C build
```

The firmware is `papyrium_pico_bridge.uf2` in the build directory.

Nothing needs building in: one image suits everyone, and the WiFi network is
chosen over USB. The options below only set defaults, which the bridge uses
until settings are saved over USB, or after `forget`.

Options (all `-D…`):

| Option              | Default            | Meaning |
|---------------------|--------------------|---------|
| `PICO_BOARD`        | `pico_w`           | `pico2_w` for a Pico 2 W |
| `WIFI_SSID`, `WIFI_PASSWORD` | *(empty)* | Default network (WPA2); empty password = open |
| `PAPYRIUM_HOST`     | *(empty)*          | Skip discovery: an IP, a DNS name, or `name.local` |
| `PAPYRIUM_PORT`     | `9100`             | Port used with `PAPYRIUM_HOST` |
| `PAPYRIUM_INSTANCE` | *(empty)*          | Use only the server advertised under this instance name |
| `BRIDGE_HOSTNAME`   | `papyrium-bridge`  | The bridge answers to `papyrium-bridge.local` |

### Flashing

Hold the **BOOTSEL** button while plugging the Pico into USB. It appears as a
USB drive (`RP2350` or `RPI-RP2`). Copy the `.uf2` for your board onto it.
The Pico restarts into the bridge by itself.

With [picotool](https://github.com/raspberrypi/picotool) you don't need the
button: `picotool load -x -f papyrium_pico_bridge.uf2` restarts a running
bridge into BOOTSEL, loads the firmware and starts it.

Saved settings survive reflashing (see [Setting up over USB](#setting-up-over-usb)).

## Setting up over USB

Plug the bridge into a computer's USB port and open its serial port in any
terminal. It appears as `/dev/ttyACM0` on Linux, `/dev/tty.usbmodem…` on a
Mac, and a COM port on Windows. The speed doesn't matter. Examples:
`screen /dev/ttyACM0`, `picocom /dev/ttyACM0`, `tio /dev/ttyACM0`, or PuTTY.

The bridge greets you when the terminal connects (press Enter if you missed
it):

```
papyrium-pico-bridge setup console. Type 'help' for commands.
No WiFi network is set: type 'wifi' to choose one.
bridge> wifi
Set up WiFi. Type the network's name, or 'scan' to list the networks in
range and pick one by number. Ctrl-C gives up.
Network name (SSID): scan
Scanning...
   1   -48 dBm  ch  6  WPA   Study Network
   2   -71 dBm  ch 11  WPA   BTHub-12AB
Network name (SSID): 1
Network: "Study Network"
Password (blank for an open network): *********************
Saved.
Joining "Study Network"; 'status' shows how it's going.
bridge> status
WiFi:     connected to "Study Network", address 192.168.1.42 (papyrium-bridge.local)
Server:   Epson FX-80 (Papyrium) (192.168.1.10:9100)
Link:     idle
Printing: 0 bytes delivered, 0 waiting
```

The new network is used straight away; no restart is needed. The bridge keeps
taking bytes from the parallel port throughout, and they wait in its buffer.

| Command | |
|---------|-|
| `wifi` | choose a network and password, then save and connect. At the network prompt, `scan` lists what's in range and a number picks from the list; put a name in quotes if it really is "scan" or a number. A blank password asks you to confirm it's an open network |
| `scan` | list nearby networks, strongest first |
| `status` | WiFi, server, link and printing status |
| `show` | settings in use (password hidden), and any unsaved edits |
| `set ssid\|password\|host\|port\|instance <value>` | edit one setting. The rest of the line is the value; quote it to keep leading or trailing spaces; blank clears it |
| `apply` | use the edits now without saving (lost on restart) |
| `save` | save the edits, or the settings in use, to flash and use them |
| `revert` | throw away unsaved edits |
| `forget` | erase saved settings; back to the built-in defaults |
| `reboot` | restart |

`set host` fixes the server (an IP, a DNS name, or `name.local`), and a blank
`set host` goes back to discovery. `set instance` picks one Papyrium printer
by name when there are several.

Settings live in the last 4 KiB sector of flash, in a CRC-checked record.
They survive power cycles and reflashing a new `.uf2`. `flash_nuke.uf2` or
`picotool erase` clears them. The password is stored in plain text, as on any
WiFi device without a secure element: treat the bridge like a key to your
network. It's hidden on screen (typed as `*`, and `show` gives only its
length). Saving pauses interrupts while the flash sector is erased, typically
about 50 ms. The parallel port's state
machine holds BUSY through that, so no bytes are lost.

The same console also works on the debug UART (GP0/GP1, 115200 baud).

## LED

| Pattern              | Meaning |
|----------------------|---------|
| slow blink           | no WiFi (or none set: see [Setting up over USB](#setting-up-over-usb)) |
| fast blink           | WiFi up, looking for the server |
| steady               | ready |
| flicker              | data being delivered |
| double blink         | buffer full; computer is being held off |

## Server side

With Papyrium 0.2.0 or later (0.4.0 is current), one flag does it all:

```sh
uvx papyrium serve --advertise -M auto-line-feed=yes
```

`--advertise` announces the printer over mDNS and makes it listen on every
interface. The bridge finds it within a couple of seconds. Any of
Papyrium's printer models works (`--model`, default `epson-fx80`); the
bridge just passes the bytes through.

For Papyrium before 0.2.0, run it with `-T host=0.0.0.0` (it listens on
`localhost` by default) and advertise it by one of these:

* **Linux with avahi:** `sudo cp server/papyrium.service /etc/avahi/services/`
* **Any OS:** `pip install zeroconf`, then either run
  `python server/papyrium-advertise.py` alongside Papyrium, or let it run
  Papyrium and advertise only while it's up:
  `python server/papyrium-advertise.py -- uv run papyrium serve -T host=0.0.0.0`
* **macOS one-liner:**
  `dns-sd -R "Epson FX-80 (Papyrium)" _pdl-datastream._tcp local 9100 ty="Epson FX-80 (Papyrium)" note="Papyrium virtual printer"`

Check what the bridge will see with `python test/query_papyrium.py`, which
sends the same mDNS queries.

Raise `--idle-timeout` (default 5 s) if a program pauses for longer than that
mid-printout. Otherwise Papyrium splits it into two jobs.

### Finding the server

A Papyrium server is a raw port-9100 printer, so it is advertised like one:
`_pdl-datastream._tcp` (Apple's Bonjour Printing spec), where it shows up in
printer browsers alongside real printers. Papyrium puts "(Papyrium)" in the
TXT `ty` and "Papyrium virtual printer" in `note`, even when it's given its
own `--name`. The bridge must never pick a real printer by mistake and send
it ESC/P, so it browses three ways at once and takes the first acceptable
answer:

| Browse | Accepted when |
|--------|---------------|
| `_pdl-datastream._tcp` | the instance name or a TXT value contains "papyrium" (Papyrium's own advertising); other printers are ignored |
| `_papyrium._sub._pdl-datastream._tcp` (DNS-SD subtype) | always (only Papyrium would register it; avahi handles subtypes properly) |
| `_papyrium._tcp` | always (early advertisements of this project) |

`set instance` (or `-DPAPYRIUM_INSTANCE`) narrows any of these to one named
printer.

Papyrium deliberately has no `_papyrium` subtype. python-zeroconf indexes a
service under a single type, so a service registered under a subtype stops
answering browses for the plain type once its announcements end
(python-zeroconf issues 1287 and 1093). That would hide it from printer
dialogs and CUPS. The TXT record does the job instead.

### Keepalive patch for Papyrium

Papyrium's raw TCP transport (still, as of 0.4.0) reads one connection at a
time and never times it out. If the bridge loses power or WiFi
mid-connection, the server waits on the dead socket forever, and the
bridge's next connection queues behind it. The bridge's short connections
make this rare. The real fix is on the server, and
`server/papyrium-raw-tcp-keepalive.patch` enables TCP keepalive (dead peer
dropped after about 25 s). It applies cleanly to Papyrium 0.2.0 to 0.4.0;
Papyrium's full test suite passed with it on 0.2.0. It's worth proposing
upstream.

```sh
cd papyrium && git apply /path/to/papyrium-raw-tcp-keepalive.patch
```

## BBC Micro

The BBC's printer port carries only the strobe, eight data lines, acknowledge
and ground. That's all the bridge needs, and it has been tested working on a
real BBC Micro. Wiring is in [`HARDWARE.md`](HARDWARE.md).

* **Strobe and data.** The MOS writes each byte to PA0–7 of the user VIA,
  which pulses STB low for about 1 µs (CA2 pulse mode). The data is already
  stable when STB falls. The bridge samples every 100 ns.
* **ACK.** The BBC waits for a falling edge on ACK (CA1) before sending the
  next byte. The bridge's 5 µs nACK pulse provides it.
* **No BUSY.** The BBC doesn't have one. When the bridge's buffer is full it
  withholds ACK instead, and the BBC simply waits, as it would for a slow
  printer.
* **Power-up noise.** While the BBC is off, in reset or just powering up, its
  strobe line can sit low or dip low while the data lines float high. Left
  alone, that gives the bridge stray `0xFF` bytes, each of which would reach
  Papyrium as an empty one-byte job. Two things deal with it:
  - at start-up the PIO waits for nSTROBE to be high before it will accept
    the first strobe, so a Pico that boots while the BBC is off isn't fooled;
  - a burst of at most 4 bytes that are all `0xFF`, with nothing else
    following for 300 ms, is dropped instead of sent (the console says
    `link: dropped power-up noise`). Any other byte is sent at once. The
    limits are `LINK_NOISE_*` in `src/config.h`; set `LINK_NOISE_FILTER` to 0
    to turn it off.

**Line feeds.** By default the BBC doesn't send line feeds to the printer
(`*FX6,10`), so lines overprint. Either run `*FX6,0` on the BBC, or start
Papyrium with `-M auto-line-feed=yes`. `*FX5,1` selects the parallel printer,
which is the default. `VDU2` (or Ctrl-B) starts printing and `VDU3` (Ctrl-C)
stops it.

## Tests

* `test/pio_sim.py build/centronics.pio.h` decodes the assembled PIO program
  and runs it cycle by cycle against a BBC-style host (1 µs strobe, waits
  for ACK) and a PC-style host (waits for BUSY). It checks that every byte
  arrives once and in order, including across a 3 ms stall with the FIFO full,
  and that the ACK pulse is 4–6 µs.
* `test/host/build_and_run.sh` (needs `PICO_SDK_PATH`) builds the real lwIP
  mDNS code with `src/discovery.c` on the host and feeds it response packets
  that python-zeroconf sent on the wire (`test/packets/`, made by
  `test/capture_responses.py`). It checks that each case is handled:
  - Papyrium 0.2.0's own `serve --advertise`, captured live: found.
  - Papyrium as a printer with the subtype: found.
  - Papyrium as a printer tagged only in TXT: found.
  - A real HP printer: ignored.
  - The older `_papyrium._tcp` type: found.
  - The instance-name filter: honoured both ways.

  It also builds the real `console.c` and `settings.c` against a fake flash
  sector and types at them through a scripted terminal (`test_console.c`).
  This covers:
  - the `wifi` walkthrough, with backspace, arrow keys and a refused password;
  - Ctrl-C, CR/LF endings and quoted values;
  - `set`/`apply`/`save`/`revert`/`forget`, and the settings surviving a
    simulated reboot;
  - a corrupted record being ignored, and a failed flash write being reported;
  - over-long values being refused, not truncated;
  - passwords never being echoed in clear.

## Not done yet

* The buffered hardware for the Pico W and for computers with a standard
  36-pin Centronics port is designed (see [`HARDWARE.md`](HARDWARE.md)) but
  not built or tested.
* WPA2 (and WPA2/WPA3 transition networks) only; a WPA3-only network won't
  join. Enterprise (802.1X) networks aren't supported.
* nINIT (reset) and nAUTOFD from the host are not wired. nINIT could inject
  `ESC @` into the stream.
* SELECT and nERROR are static. They could signal "offline" to hosts that
  check them, but the buffer covers short outages anyway.

## Licence

Copyright (C) 2026 Daniel Jameson.

papyrium-pico-bridge is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by the Free
Software Foundation, either version 3 of the License, or (at your option) any
later version. See [`LICENSE`](LICENSE). Every file says so in an SPDX
header.

It is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE. See the GNU General Public License for more details.

The firmware has to be combined with the Pico SDK's CYW43 WiFi driver, which
is used under its Raspberry Pi licence ([`LICENSE.RP`](LICENSE.RP)) and only
for Raspberry Pi devices, and with the WiFi chip's own firmware, which is only
available in binary form. A GPL section 7 additional permission,
[`LICENSE-EXCEPTION.md`](LICENSE-EXCEPTION.md), allows the combined `.uf2`
to be distributed. Everything else it links with (the Pico SDK and lwIP,
both BSD-3-Clause, and TinyUSB, MIT) is GPL-compatible.

The prebuilt `.uf2` files in `firmware/` are built from this repository with
Pico SDK 2.3.1. Their Corresponding Source is this repository at the same
commit plus the
[Pico SDK 2.3.1 release](https://github.com/raspberrypi/pico-sdk/tree/2.3.1)
and its submodules.

Two exceptions:

* `pico_sdk_import.cmake` is copied unchanged from the Pico SDK and keeps
  its BSD-3-Clause licence.
* `server/papyrium-raw-tcp-keepalive.patch` is a change to Papyrium, offered
  under Papyrium's own licence (MIT) so that it can be merged upstream.
