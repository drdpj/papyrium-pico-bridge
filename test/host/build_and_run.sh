#!/bin/sh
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
        test_discovery.c ../../src/discovery.c $SRC -o "/tmp/test_discovery_$1"
    echo "== $1"
    "/tmp/test_discovery_$1" "../packets/$3.bin" "$4" "$ADDR"
}
run printer-subtype   '""'                           printer-subtype found
run printer-txt       '""'                           printer-txt     found
run real-printer      '""'                           real-printer    searching
run own-type          '""'                           own-type        found
run instance-match    '"Epson FX-80 in the study"'   printer-txt     found
run instance-mismatch '"Somebody else"'              own-type        searching
