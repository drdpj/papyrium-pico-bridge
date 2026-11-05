# papyrium-pico-bridge

A Raspberry Pi Pico W that acts as a printer on a vintage computer's
Centronics parallel port and sends every byte over WiFi to a
[Papyrium](https://github.com/rob-smallshire/papyrium) virtual printer, which
renders the output as PNG and PDF.

```
 BBC Micro / PC / …  ──parallel──▶  Pico W  ──WiFi, raw TCP──▶  papyrium serve
                     ◀─BUSY/ACK──           (found by mDNS)      (Epson FX-80, …)
```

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

## Hardware

The RP2040's GPIOs are **not 5 V tolerant**, so every input from the computer
goes through a 74LVC245 (or '541) powered from 3V3. LVC inputs accept 5 V.
The outputs can drive TTL inputs directly at 3.3 V, since V_IH is 2.0 V. If
you have 5 V available and want proper levels, use a 74HCT245 at 5 V.

The Pico W and Pico 2 W have the same header pinout, so the wiring is
identical. "Pin" is the physical pin on the 40-pin header: pin 1 is top left
with the USB socket at the top, numbered down the left side (1–20), then up
the right (21–40).

| Signal  | Dir | GPIO | Pico W / Pico 2 W pin | Centronics 36-pin | Notes |
|---------|-----|------|-----------------------|-------------------|-------|
| D0      | in  | GP2  | 4                     | 2                 | via 74LVC245 |
| D1      | in  | GP3  | 5                     | 3                 | via 74LVC245 |
| D2      | in  | GP4  | 6                     | 4                 | via 74LVC245 |
| D3      | in  | GP5  | 7                     | 5                 | via 74LVC245 |
| D4      | in  | GP6  | 9                     | 6                 | via 74LVC245 |
| D5      | in  | GP7  | 10                    | 7                 | via 74LVC245 |
| D6      | in  | GP8  | 11                    | 8                 | via 74LVC245 |
| D7      | in  | GP9  | 12                    | 9                 | via 74LVC245 |
| nSTROBE | in  | GP10 | 14                    | 1                 | via 74LVC245 |
| BUSY    | out | GP11 | 15                    | 11                | PIO side-set |
| nACK    | out | GP12 | 16                    | 10                | PIO side-set, 5 µs pulse |
| SELECT  | out | GP13 | 17                    | 13                | held high (online) |
| nERROR  | out | GP14 | 19                    | 32                | held high (no error) |
| PE      | —   | —    | —                     | 12                | tie to GND (paper present) |
| GND     |     | GND  | 3, 8, 13, 18 (any)    | 19–30, 33         | common ground |
| 3V3     |     | 3V3(OUT) | 36                | —                 | powers the 74LVC245 (VCC); not to the cable |

Other useful pins:

| Function | GPIO | Pin |
|----------|------|-----|
| Debug UART TX (115200 baud) | GP0 | 1 |
| Debug UART RX | GP1 | 2 |
| VBUS (5 V when powered from USB) | — | 40 |
| VSYS (power in, 1.8–5.5 V, if not powered from USB) | — | 39 |

Everything on the parallel side, grounds included, is on the left-hand row
(pins 1–20), apart from 3V3(OUT) for the buffer.

The setup console runs on USB serial and on the debug UART.
Pins are set in `src/config.h`. D0–D7 and nSTROBE must stay consecutive, as
must BUSY and nACK.

With a 36-pin Centronics socket on the bridge, a computer's standard printer
lead plugs straight in. That includes the BBC Micro's 26-way-IDC-to-Centronics
lead.

## Building

Needs the [Pico SDK](https://github.com/raspberrypi/pico-sdk) 2.x (for
lwIP 2.2's mDNS search) and an ARM toolchain.

```sh
export PICO_SDK_PATH=/path/to/pico-sdk
cmake -S . -B build -G Ninja
ninja -C build
# hold BOOTSEL, plug in, copy build/papyrium_pico_bridge.uf2 to the drive
```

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

## Server side

With Papyrium 0.2.0 or later, one flag does it all:

```sh
papyrium serve --advertise -M auto-line-feed=yes
```

`--advertise` announces the printer over mDNS and makes it listen on every
interface. The bridge finds it within a couple of seconds.

For older Papyrium, run it with `-T host=0.0.0.0` (it listens on `localhost`
by default) and advertise it by one of these:

* **Linux with avahi:** `sudo cp server/papyrium.service /etc/avahi/services/`
* **Any OS:** `pip install zeroconf`, then either run
  `python server/papyrium-advertise.py` alongside Papyrium, or let it run
  Papyrium and advertise only while it's up:
  `python server/papyrium-advertise.py -- uv run papyrium serve -T host=0.0.0.0`
* **macOS one-liner:**
  `dns-sd -R "Epson FX-80 (Papyrium)" _pdl-datastream._tcp local 9100 ty="Epson FX-80 (Papyrium)" note="Papyrium virtual printer"`

Check what the bridge will see with `python test/query_papyrium.py`, which
sends the same mDNS queries.

### Finding the server

A Papyrium server is a raw port-9100 printer, so it is advertised like one:
`_pdl-datastream._tcp` (Apple's Bonjour Printing spec), where it shows up in
printer browsers alongside real printers. Papyrium 0.2.0 puts "(Papyrium)" in
the TXT `ty` and "Papyrium virtual printer" in `note`. The bridge must never
pick a real printer by mistake and send it ESC/P, so it browses three ways
at once and takes the first acceptable answer:

| Browse | Accepted when |
|--------|---------------|
| `_pdl-datastream._tcp` | the instance name or a TXT value contains "papyrium" (Papyrium 0.2.0's own advertising); other printers are ignored |
| `_papyrium._sub._pdl-datastream._tcp` (DNS-SD subtype) | always (only Papyrium would register it; avahi handles subtypes properly) |
| `_papyrium._tcp` | always (early advertisements of this project) |

`set instance` (or `-DPAPYRIUM_INSTANCE`) narrows any of these to one named
printer.

Papyrium deliberately has no `_papyrium` subtype. python-zeroconf indexes a
service under a single type, so a service registered under a subtype stops
answering browses for the plain type once its announcements end
(python-zeroconf issues 1287 and 1093). That would hide it from printer
dialogs and CUPS. The TXT record does the job instead.

Raise `--idle-timeout` if a program pauses for more than 5 s mid-printout.
Otherwise Papyrium splits it into two jobs.

### Keepalive patch for Papyrium

Papyrium's raw TCP transport (still, as of 0.2.0) reads one connection at a
time and never times it out. If the bridge loses power or WiFi mid-connection, the server waits on
the dead socket forever, and the bridge's next connection queues behind it.
The bridge's short connections make this rare. The real fix is on the server,
and `server/papyrium-raw-tcp-keepalive.patch` enables TCP keepalive (dead peer
dropped after about 25 s). It applies to Papyrium 0.2.0, and Papyrium's full
test suite passes with it; it's worth proposing upstream.

```sh
cd papyrium && git apply /path/to/papyrium-raw-tcp-keepalive.patch
```

## LED

| Pattern              | Meaning |
|----------------------|---------|
| slow blink           | no WiFi (or none set: see [Setting up over USB](#setting-up-over-usb)) |
| fast blink           | WiFi up, looking for the server |
| steady               | ready |
| flicker              | data being delivered |
| double blink         | buffer full; computer is being held off |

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

* WPA2 (and WPA2/WPA3 transition networks) only; a WPA3-only network won't
  join. Enterprise (802.1X) networks aren't supported.
* nINIT (reset) and nAUTOFD from the host are not wired. nINIT could inject
  `ESC @` into the stream.
* SELECT and nERROR are static. They could signal "offline" to hosts that
  check them, but the buffer covers short outages anyway.
