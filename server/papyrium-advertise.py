#!/usr/bin/env python3
# Copyright (C) 2026 Daniel Jameson
# SPDX-License-Identifier: GPL-3.0-or-later
"""Advertise a Papyrium server over DNS-SD so the Pico bridge can find it.

Papyrium 0.2.0 and later do this themselves: run `papyrium serve --advertise`
and you don't need this script. It is for older versions.

It advertises the way Papyrium does: as a network printer on port 9100
(_pdl-datastream._tcp, per Apple's Bonjour Printing spec), so it also shows
up in printer browsers, with "Papyrium" in the TXT record, which is how the
bridge tells it from a real printer. No DNS-SD subtype: python-zeroconf
indexes a service under one type, so one registered under a subtype stops
answering browses for the plain type once its announcements end.

Works on Linux, macOS and Windows (needs `pip install zeroconf`).

Advertise only, while you run Papyrium separately:

    python papyrium-advertise.py

Or run Papyrium as a child process and advertise exactly while it is up:

    python papyrium-advertise.py -- uv run papyrium serve -T host=0.0.0.0

Use --name to tell several servers apart; the bridge can be built to use only
one of them with -DPAPYRIUM_INSTANCE="that name".
"""

from __future__ import annotations

import argparse
import signal
import socket
import subprocess
import sys
import threading

from zeroconf import IPVersion, ServiceInfo, Zeroconf

SERVICE_TYPE = "_pdl-datastream._tcp.local."


def lan_addresses() -> list[str]:
    """IPv4 addresses of this machine's non-loopback interfaces."""
    import ifaddr  # a dependency of zeroconf

    found = []
    for adapter in ifaddr.get_adapters():
        for ip in adapter.ips:
            if ip.is_IPv4 and not ip.ip.startswith(("127.", "169.254.")):
                found.append(ip.ip)
    return found


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--name", default=None,
                        help="DNS-SD instance name (default: \"<model> (Papyrium on <host>)\")")
    parser.add_argument("--model", default="Epson FX-80", help="printer model shown in TXT ty= (default: %(default)s)")
    parser.add_argument("--port", type=int, default=9100, help="Papyrium's TCP port (default: %(default)s)")
    parser.add_argument("--address", action="append",
                        help="address to advertise (repeatable; default: all LAN IPv4 addresses)")
    parser.add_argument("command", nargs=argparse.REMAINDER,
                        help="optional: -- followed by the command that runs Papyrium")
    args = parser.parse_args()

    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    addresses = args.address or lan_addresses()
    if not addresses:
        print("no LAN IPv4 address found; pass --address", file=sys.stderr)
        return 1

    host = socket.gethostname().split(".")[0]
    name = args.name or f"{args.model} (Papyrium on {host})"
    info = ServiceInfo(
        SERVICE_TYPE,
        f"{name}.{SERVICE_TYPE}",
        port=args.port,
        parsed_addresses=addresses,
        server=f"{host}.local.",
        properties={
            "txtvers": "1",
            "qtotal": "1",
            "ty": f"{args.model} (Papyrium)",
            "product": f"({args.model})",
            "note": "Papyrium virtual printer",
        },
    )

    zc = Zeroconf(ip_version=IPVersion.V4Only)
    zc.register_service(info)
    print(f"advertising \"{name}\" on {', '.join(addresses)} port {args.port}", flush=True)

    child = None
    try:
        if command:
            child = subprocess.Popen(command)
            return child.wait()
        stop = threading.Event()
        for sig in (signal.SIGINT, signal.SIGTERM):
            signal.signal(sig, lambda *_: stop.set())
        while not stop.wait(1):
            pass
        return 0
    except KeyboardInterrupt:
        return 0
    finally:
        if child and child.poll() is None:
            child.terminate()
            child.wait()
        zc.unregister_service(info)
        zc.close()


if __name__ == "__main__":
    sys.exit(main())
