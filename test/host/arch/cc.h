// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ARCH_CC_H
#define ARCH_CC_H
#include <stdio.h>
#include <stdlib.h>
#define LWIP_PLATFORM_DIAG(x) do { printf x; } while (0)
#define LWIP_PLATFORM_ASSERT(x) do { printf("ASSERT: %s\n", x); abort(); } while (0)
#define LWIP_RAND() ((u32_t)rand())
#endif
