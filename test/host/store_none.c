// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later

// Settings storage with nothing in it: the build-time defaults apply.
#include "settings.h"
bool settings_store_read(uint8_t *buf, uint32_t len) { (void)buf; (void)len; return false; }
bool settings_store_write(const uint8_t *buf, uint32_t len) { (void)buf; (void)len; return false; }
bool settings_store_erase(void) { return false; }
