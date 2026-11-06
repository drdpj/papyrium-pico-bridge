// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

// Settings that can be changed over USB and saved to flash.
//
// At boot the bridge uses the saved settings if there are any, otherwise
// the values it was built with (-DWIFI_SSID=... etc.), which may be empty.

#define SETTINGS_SSID_MAX      32      // 802.11 limit
#define SETTINGS_PASSWORD_MAX  64      // 8-63 characters, or 64 hex digits
#define SETTINGS_HOST_MAX      63
#define SETTINGS_INSTANCE_MAX  63

typedef struct {
    char ssid[SETTINGS_SSID_MAX + 1];
    char password[SETTINGS_PASSWORD_MAX + 1];   // empty = open network
    char host[SETTINGS_HOST_MAX + 1];           // empty = discover over mDNS
    uint16_t port;                              // used with host
    char instance[SETTINGS_INSTANCE_MAX + 1];   // empty = first Papyrium found
} settings_t;

typedef enum {
    SETTINGS_FROM_BUILD,    // nothing saved; build-time values
    SETTINGS_FROM_FLASH,
} settings_source_t;

// Load saved settings, or the build-time defaults. Call once at boot.
void settings_init(void);

// The settings in use.
const settings_t *settings_get(void);
settings_source_t settings_source(void);

// Replace the settings in use (not saved).
void settings_set(const settings_t *s);

// The build-time defaults.
void settings_defaults(settings_t *out);

// Save the settings in use to flash. False if the write failed.
bool settings_save(void);

// Erase saved settings and go back to the build-time defaults.
bool settings_forget(void);

// Validation. NULL if fine, otherwise a reason.
const char *settings_check_ssid(const char *ssid);
const char *settings_check_password(const char *password);

// ---- Storage backend (settings_flash.c on the Pico; a fake in tests) ----
// One record of at most 256 bytes. read returns false if nothing is stored.
#define SETTINGS_RECORD_MAX 256
bool settings_store_read(uint8_t *buf, uint32_t len);
bool settings_store_write(const uint8_t *buf, uint32_t len);
bool settings_store_erase(void);

#endif
