// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#include "settings.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

// Build-time defaults. The build normally defines these; the fallbacks keep
// host tests simple.
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
#ifndef PAPYRIUM_HOST
#define PAPYRIUM_HOST ""
#endif
#ifndef PAPYRIUM_PORT
#define PAPYRIUM_PORT 9100
#endif
#ifndef PAPYRIUM_INSTANCE
#define PAPYRIUM_INSTANCE ""
#endif

// Stored record: header, then the settings as fixed-size fields. A new
// version or a bad CRC is treated as "nothing stored".
#define RECORD_MAGIC   0x31425050u     // "PPB1"
#define RECORD_VERSION 1u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t length;        // of the payload
    uint32_t crc;           // CRC-32 of the payload
} record_header_t;

typedef struct {
    record_header_t h;
    settings_t s;
} record_t;

_Static_assert(sizeof(record_t) <= SETTINGS_RECORD_MAX, "settings record too large");

static settings_t current;
static settings_source_t source = SETTINGS_FROM_BUILD;

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xffffffffu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void copy_str(char *dst, size_t size, const char *src) {
    size_t n = strlen(src);
    if (n >= size) n = size - 1;
    memcpy(dst, src, n);
    memset(dst + n, 0, size - n);
}

// Make sure every string is terminated, whatever came out of flash.
static void sanitise(settings_t *s) {
    s->ssid[SETTINGS_SSID_MAX] = '\0';
    s->password[SETTINGS_PASSWORD_MAX] = '\0';
    s->host[SETTINGS_HOST_MAX] = '\0';
    s->instance[SETTINGS_INSTANCE_MAX] = '\0';
    if (!s->port) s->port = 9100;
}

void settings_defaults(settings_t *out) {
    memset(out, 0, sizeof *out);
    copy_str(out->ssid, sizeof out->ssid, WIFI_SSID);
    copy_str(out->password, sizeof out->password, WIFI_PASSWORD);
    copy_str(out->host, sizeof out->host, PAPYRIUM_HOST);
    out->port = PAPYRIUM_PORT;
    copy_str(out->instance, sizeof out->instance, PAPYRIUM_INSTANCE);
}

void settings_init(void) {
    record_t r;
    source = SETTINGS_FROM_BUILD;
    settings_defaults(&current);
    if (!settings_store_read((uint8_t *)&r, sizeof r)) return;
    if (r.h.magic != RECORD_MAGIC || r.h.version != RECORD_VERSION || r.h.length != sizeof r.s) return;
    if (crc32((const uint8_t *)&r.s, sizeof r.s) != r.h.crc) return;
    current = r.s;
    sanitise(&current);
    source = SETTINGS_FROM_FLASH;
}

const settings_t *settings_get(void) { return &current; }
settings_source_t settings_source(void) { return source; }

void settings_set(const settings_t *s) {
    current = *s;
    sanitise(&current);
}

bool settings_save(void) {
    record_t r;
    memset(&r, 0, sizeof r);
    r.s = current;
    r.h.magic = RECORD_MAGIC;
    r.h.version = RECORD_VERSION;
    r.h.length = sizeof r.s;
    r.h.crc = crc32((const uint8_t *)&r.s, sizeof r.s);
    if (!settings_store_write((const uint8_t *)&r, sizeof r)) return false;
    // Read back to be sure.
    record_t check;
    if (!settings_store_read((uint8_t *)&check, sizeof check) || memcmp(&check, &r, sizeof r) != 0) return false;
    source = SETTINGS_FROM_FLASH;
    return true;
}

bool settings_forget(void) {
    if (!settings_store_erase()) return false;
    settings_defaults(&current);
    source = SETTINGS_FROM_BUILD;
    return true;
}

const char *settings_check_ssid(const char *ssid) {
    size_t n = strlen(ssid);
    if (n == 0) return "the network name is empty";
    if (n > SETTINGS_SSID_MAX) return "network names are at most 32 characters";
    return NULL;
}

const char *settings_check_password(const char *pw) {
    size_t n = strlen(pw);
    if (n == 0) return NULL;                    // open network
    if (n < 8) return "WPA passwords are at least 8 characters";
    if (n < 64) return NULL;
    if (n == 64) {
        for (size_t i = 0; i < n; i++)
            if (!isxdigit((unsigned char)pw[i])) return "a 64-character key must be all hex digits";
        return NULL;
    }
    return "WPA passwords are at most 63 characters";
}
