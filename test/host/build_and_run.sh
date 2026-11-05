#!/bin/sh
# Copyright (C) 2026 Daniel
# SPDX-License-Identifier: GPL-3.0-or-later
# Host test: real lwIP mDNS code + the bridge's discovery.c, fed a real
# python-zeroconf response captured on the wire (../zeroconf_response.bin).
set -e
cd "$(dirname "$0")"
L=${PICO_SDK_PATH:?set PICO_SDK_PATH}/lib/lwip/src
SRC="$L/core/def.c $L/core/dns.c $L/core/inet_chksum.c $L/core/init.c $L/core/ip.c $L/core/mem.c $L/core/memp.c $L/core/netif.c $L/core/pbuf.c $L/core/raw.c $L/core/stats.c $L/core/sys.c $L/core/tcp.c $L/core/tcp_in.c $L/core/tcp_out.c $L/core/timeouts.c $L/core/udp.c $L/core/ipv4/icmp.c $L/core/ipv4/igmp.c $L/core/ipv4/ip4.c $L/core/ipv4/ip4_addr.c $L/core/ipv4/ip4_frag.c $L/apps/mdns/mdns.c $L/apps/mdns/mdns_domain.c $L/apps/mdns/mdns_out.c"
ADDR=192.0.2.2   # address the packets were captured with
run() {  # name, instance filter, packet, expectation
    gcc -w -I. -I../../src -I"$L/include" -DPAPYRIUM_HOST='""' -DPAPYRIUM_PORT=9100 \
        -DPAPYRIUM_INSTANCE="$2" -DBRIDGE_HOSTNAME='"papyrium-bridge"' \
        test_discovery.c store_none.c ../../src/discovery.c ../../src/settings.c $SRC -o "/tmp/test_discovery_$1"
    echo "== $1"
    "/tmp/test_discovery_$1" "../packets/$3.bin" "$4" "$ADDR"
}
run printer-subtype   '""'                           printer-subtype found
run printer-txt       '""'                           printer-txt     found
run real-printer      '""'                           real-printer    searching
run own-type          '""'                           own-type        found
run papyrium-0.2.0    '""'                           papyrium-0.2.0  found
run instance-match    '"Epson FX-80 in the study"'   printer-txt     found
run instance-mismatch '"Somebody else"'              own-type        searching

# Setup console + settings storage, typed at through a scripted terminal.
echo "== console"
gcc -Wall -Wextra -Wno-format-truncation -I../../src test_console.c ../../src/console.c ../../src/settings.c -o /tmp/test_console
/tmp/test_console > /tmp/test_console.out
tail -1 /tmp/test_console.out
# Passwords are echoed as stars, never in clear.
if grep -qE "correct horse|hub password" /tmp/test_console.out; then echo "FAIL: password echoed"; exit 1; fi
# After a failed save, 'show' says the settings in use won't survive a restart.
grep -q "In use (not saved; lost on restart):" /tmp/test_console.out || { echo "FAIL: unsaved label"; exit 1; }
grep -q "Not changed: network names are at most 32 characters" /tmp/test_console.out || { echo "FAIL: long ssid accepted"; exit 1; }
echo "console transcript checks: PASS"
