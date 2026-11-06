#!/usr/bin/env python3
# Copyright (C) 2026 Daniel Jameson
# SPDX-License-Identifier: GPL-3.0-or-later
"""Send the same mDNS query the bridge sends and show what comes back.

The bridge sends PTR queries for _papyrium._sub._pdl-datastream._tcp.local,
_pdl-datastream._tcp.local and _papyrium._tcp.local, and expects the SRV
record (port + target host) and the target's A record in the same response,
as the additional records RFC 6763 section 12 recommends. Run this on the
LAN to check a server's advertisement before suspecting the Pico.

    pip install zeroconf
    python query_papyrium.py [--save response.bin]
"""

import argparse
import socket
import struct
import sys
import time

from zeroconf import const
from zeroconf._protocol.incoming import DNSIncoming
from zeroconf._protocol.outgoing import DNSOutgoing
from zeroconf._dns import DNSQuestion, DNSAddress, DNSPointer, DNSService, DNSText

SERVICES = ["_papyrium._sub._pdl-datastream._tcp.local.", "_pdl-datastream._tcp.local.",
            "_papyrium._tcp.local."]
GROUP, PORT = "224.0.0.251", 5353


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--save", help="write the first matching response packet here")
    args = parser.parse_args()

    out = DNSOutgoing(const._FLAGS_QR_QUERY)
    for service in SERVICES:
        out.add_question(DNSQuestion(service, const._TYPE_PTR, const._CLASS_IN))
    query = out.packets()[0]

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("", PORT))
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                    struct.pack("4s4s", socket.inet_aton(GROUP), socket.inet_aton("0.0.0.0")))
    sock.settimeout(0.5)
    sock.sendto(query, (GROUP, PORT))

    found = False
    deadline = time.time() + 3
    while time.time() < deadline:
        try:
            data, sender = sock.recvfrom(9000)
        except socket.timeout:
            continue
        msg = DNSIncoming(data)
        if not msg.is_response():
            continue
        records = msg.answers()
        if not any(isinstance(r, DNSPointer) and r.name.lower() in SERVICES for r in records):
            continue
        if args.save and not found:
            open(args.save, "wb").write(data)
        print(f"response from {sender[0]}:")
        for r in records:
            print("  ", r)
        addresses = {r.name.lower(): socket.inet_ntoa(r.address)
                     for r in records if isinstance(r, DNSAddress) and len(r.address) == 4}
        for srv in (r for r in records if isinstance(r, DNSService)):
            instance = srv.name.split("._")[0]
            texts = b" ".join(r.text for r in records if isinstance(r, DNSText) and r.name == srv.name)
            if srv.name.lower().endswith("_pdl-datastream._tcp.local.") and \
                    b"papyrium" not in texts.lower() and "papyrium" not in instance.lower():
                print(f"\"{instance}\" is an ordinary printer: the bridge ignores it")
                continue
            ip = addresses.get(srv.server.lower())
            if ip:
                print(f"OK: \"{instance}\" -> {ip}:{srv.port}")
            else:
                print(f"\"{instance}\" is on {srv.server} port {srv.port}, but its address was "
                      f"not in the packet; the bridge will resolve it separately")
            found = True
    if not found:
        print("no Papyrium server answered")
    return 0 if found else 1


if __name__ == "__main__":
    sys.exit(main())
