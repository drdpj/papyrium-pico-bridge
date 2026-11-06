// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later

/* Host build of the bridge's lwIP configuration, for the discovery test. */
#ifndef HOST_LWIPOPTS_H
#define HOST_LWIPOPTS_H
#include "../../lwipopts.h"
#undef LWIP_DHCP
#define LWIP_DHCP 0
#undef LWIP_ETHERNET
#define LWIP_ETHERNET 0
#undef LWIP_ARP
#define LWIP_ARP 0
#define SYS_LIGHTWEIGHT_PROT 0
#define CHECKSUM_CHECK_IP  0
#define CHECKSUM_CHECK_UDP 0
#define LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS 0
#endif
