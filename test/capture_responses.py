#!/usr/bin/env python3
# Copyright (C) 2026 Daniel Jameson
# SPDX-License-Identifier: GPL-3.0-or-later
"""Capture real mDNS responses for the host discovery test.

Registers services with python-zeroconf the way a Papyrium server (or a real
printer) might advertise itself, sends the PTR queries the bridge sends, and
saves each response packet to test/packets/<case>.bin.

    pip install zeroconf
    python capture_responses.py
"""

import socket
import struct
import time
from pathlib import Path

from zeroconf import IPVersion, ServiceInfo, Zeroconf, const
from zeroconf._protocol.incoming import DNSIncoming
from zeroconf._protocol.outgoing import DNSOutgoing
from zeroconf._dns import DNSQuestion

OUT = Path(__file__).parent / "packets"
GROUP, PORT = "224.0.0.251", 5353
PDL = "_pdl-datastream._tcp.local."

# case name -> (service type to register, instance name, TXT, query name)
CASES = {
    # Papyrium advertising as a printer, with the _papyrium subtype.
    "printer-subtype": (f"_papyrium._sub.{PDL}", "Epson FX-80 (Papyrium)",
                        {"txtvers": "1", "ty": "Epson FX-80", "product": "(Papyrium)"},
                        f"_papyrium._sub.{PDL}"),
    # Papyrium advertising as a printer, no subtype, named only in TXT.
    "printer-txt": (PDL, "Epson FX-80 in the study",
                    {"txtvers": "1", "ty": "Epson FX-80 (Papyrium)"}, PDL),
    # A real network printer: must be ignored.
    "real-printer": (PDL, "HP LaserJet 400",
                     {"txtvers": "1", "ty": "HP LaserJet 400 M401dn"}, PDL),
    # The bridge's own type (papyrium-advertise.py / avahi service file).
    "own-type": ("_papyrium._tcp.local.", "Papyrium test", {"txtvers": "1"},
                 "_papyrium._tcp.local."),
}


def query(name):
    out = DNSOutgoing(const._FLAGS_QR_QUERY)
    out.add_question(DNSQuestion(name, const._TYPE_PTR, const._CLASS_IN))
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("", PORT))
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                    struct.pack("4s4s", socket.inet_aton(GROUP), socket.inet_aton("0.0.0.0")))
    sock.settimeout(0.5)
    sock.sendto(out.packets()[0], (GROUP, PORT))
    deadline = time.time() + 3
    try:
        while time.time() < deadline:
            try:
                data, _ = sock.recvfrom(9000)
            except socket.timeout:
                continue
            msg = DNSIncoming(data)
            if msg.is_response() and any(r.name.lower() == name.lower() for r in msg.answers()):
                return data, msg
    finally:
        sock.close()
    return None, None


def main():
    OUT.mkdir(exist_ok=True)
    import ifaddr  # comes with zeroconf
    addr = next(ip.ip for a in ifaddr.get_adapters() for ip in a.ips
                if ip.is_IPv4 and not ip.ip.startswith("127."))
    for case, (stype, instance, txt, qname) in CASES.items():
        zc = Zeroconf(ip_version=IPVersion.V4Only)
        base = stype.split("._sub.")[-1]
        info = ServiceInfo(stype, f"{instance}.{base}", port=9100, parsed_addresses=[addr],
                           server="papyrium-host.local.", properties=txt)
        zc.register_service(info)
        data, msg = query(qname)
        zc.unregister_service(info)
        zc.close()
        if data is None:
            print(f"{case}: no response")
            continue
        (OUT / f"{case}.bin").write_bytes(data)
        print(f"{case}: {len(data)} bytes")
        for r in msg.answers():
            print("   ", r)


if __name__ == "__main__":
    main()
