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
  [Finding the server](#finding-the-server)). A fixed host can be set at
  build time instead.

## Hardware

The RP2040's GPIOs are **not 5 V tolerant**, so every input from the computer
goes through a 74LVC245 (or '541) powered from 3V3. LVC inputs accept 5 V.
The outputs can drive TTL inputs directly at 3.3 V, since V_IH is 2.0 V. If
you have 5 V available and want proper levels, use a 74HCT245 at 5 V.

| Signal  | Dir | Pico GPIO | Centronics 36-pin | Notes |
|---------|-----|-----------|-------------------|-------|
| D0–D7   | in  | GP2–GP9   | 2–9               | via 74LVC245 |
| nSTROBE | in  | GP10      | 1                 | via 74LVC245 |
| BUSY    | out | GP11      | 11                | PIO side-set |
| nACK    | out | GP12      | 10                | PIO side-set, 5 µs pulse |
| SELECT  | out | GP13      | 13                | held high (online) |
| nERROR  | out | GP14      | 32                | held high (no error) |
| PE      | —   | —         | 12                | tie to GND (paper present) |
| GND     |     | GND       | 19–30, 33         | common ground |

GP0/GP1 carry the debug UART (115200 baud); there is also USB serial.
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
cmake -S . -B build -G Ninja \
    -DWIFI_SSID="MyNetwork" -DWIFI_PASSWORD="secret"
ninja -C build
# hold BOOTSEL, plug in, copy build/papyrium_pico_bridge.uf2 to the drive
```

Options (all `-D…`):

| Option              | Default            | Meaning |
|---------------------|--------------------|---------|
| `PICO_BOARD`        | `pico_w`           | `pico2_w` for a Pico 2 W |
| `WIFI_SSID`, `WIFI_PASSWORD` | —         | WPA2; empty password = open network |
| `PAPYRIUM_HOST`     | *(empty)*          | Skip discovery: an IP, a DNS name, or `name.local` |
| `PAPYRIUM_PORT`     | `9100`             | Port used with `PAPYRIUM_HOST` |
| `PAPYRIUM_INSTANCE` | *(empty)*          | Use only the server advertised under this instance name |
| `BRIDGE_HOSTNAME`   | `papyrium-bridge`  | The bridge answers to `papyrium-bridge.local` |

## Server side

Papyrium listens on `localhost` by default, so make it listen on the LAN:

```sh
uv run papyrium serve -T host=0.0.0.0 -M auto-line-feed=yes
```

Then advertise it (until Papyrium advertises itself), by one of these:

* **Linux with avahi:** `sudo cp server/papyrium.service /etc/avahi/services/`
* **Any OS:** `pip install zeroconf`, then either run
  `python server/papyrium-advertise.py` alongside Papyrium, or let it run
  Papyrium and advertise only while it's up:
  `python server/papyrium-advertise.py -- uv run papyrium serve -T host=0.0.0.0`
* **macOS one-liner:**
  `dns-sd -R "Epson FX-80 (Papyrium)" _pdl-datastream._tcp,_papyrium local 9100 ty="Epson FX-80 (Papyrium)"`

Check what the bridge will see with `python test/query_papyrium.py`, which
sends the same mDNS queries.

### Finding the server

A Papyrium server is a raw port-9100 printer, so it is advertised like one:
`_pdl-datastream._tcp` (Apple's Bonjour Printing spec), where it shows up in
printer browsers alongside real printers. The bridge must never pick a real
printer by mistake and send it ESC/P, so it browses three ways at once and
takes the first acceptable answer:

| Browse | Accepted when |
|--------|---------------|
| `_papyrium._sub._pdl-datastream._tcp` (DNS-SD subtype) | always: only Papyrium registers this subtype |
| `_pdl-datastream._tcp` | the instance name or a TXT value contains "papyrium"; other printers are ignored |
| `_papyrium._tcp` | always (older advertisements) |

`PAPYRIUM_INSTANCE` narrows any of these to one named server.

**For Papyrium's own advertising**, the bridge needs either of these, and
ideally both:

* register the `_papyrium` subtype alongside `_pdl-datastream._tcp`
  (python-zeroconf: pass `_papyrium._sub._pdl-datastream._tcp.local.` as the
  `ServiceInfo` type; avahi: `<subtype>`; Bonjour: `_pdl-datastream._tcp,_papyrium`);
* put "Papyrium" in a TXT value. `ty=Epson FX-80 (Papyrium)` and
  `product=(Epson FX-80)` follow the Bonjour Printing spec.

`server/papyrium-advertise.py` is a working reference for exactly this.

Raise `--idle-timeout` if a program pauses for more than 5 s mid-printout.
Otherwise Papyrium splits it into two jobs.

### Keepalive patch for Papyrium

Papyrium's raw TCP transport reads one connection at a time and never times
it out. If the bridge loses power or WiFi mid-connection, the server waits on
the dead socket forever, and the bridge's next connection queues behind it.
The bridge's short connections make this rare. The real fix is on the server,
and `server/papyrium-raw-tcp-keepalive.patch` enables TCP keepalive (dead peer
dropped after about 25 s). Papyrium's transport tests pass with it applied;
it's worth proposing upstream.

```sh
cd papyrium && git apply /path/to/papyrium-raw-tcp-keepalive.patch
```

## LED

| Pattern              | Meaning |
|----------------------|---------|
| slow blink           | no WiFi |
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
  - Papyrium as a printer with the subtype: found.
  - Papyrium as a printer tagged only in TXT: found.
  - A real HP printer: ignored.
  - The older `_papyrium._tcp` type: found.
  - The instance-name filter: honoured both ways.

## Not done yet

* WiFi credentials are compiled in. A USB-serial setup menu storing to
  flash would be nicer.
* nINIT (reset) and nAUTOFD from the host are not wired. nINIT could inject
  `ESC @` into the stream.
* SELECT and nERROR are static. They could signal "offline" to hosts that
  check them, but the buffer covers short outages anyway.
