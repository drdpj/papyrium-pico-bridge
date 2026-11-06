// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

// Settings storage in the last 4 KiB sector of the Pico's flash.
//
// The firmware image starts at the bottom of flash and is far smaller than
// the 2 MiB (Pico W) or 4 MiB (Pico 2 W) chip, so the top sector is free.
// It survives reflashing with a new .uf2 unless that image is large enough
// to reach it; "picotool erase" or flash_nuke.uf2 clears it.

#include <string.h>

#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/flash.h"

#include "settings.h"

#define SETTINGS_OFFSET (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)

_Static_assert(SETTINGS_RECORD_MAX <= FLASH_PAGE_SIZE, "record must fit one flash page");

static const uint8_t *stored(void) {
    return (const uint8_t *)(XIP_BASE + SETTINGS_OFFSET);
}

bool settings_store_read(uint8_t *buf, uint32_t len) {
    if (len > FLASH_PAGE_SIZE) return false;
    const uint8_t *p = stored();
    // An erased sector reads as all 0xff: nothing stored.
    bool blank = true;
    for (uint32_t i = 0; i < len && blank; i++) blank = (p[i] == 0xff);
    if (blank) return false;
    memcpy(buf, p, len);
    return true;
}

typedef struct {
    const uint8_t *page;    // FLASH_PAGE_SIZE bytes; NULL = erase only
} flash_job_t;

// Runs with interrupts off. The Centronics state machine keeps going on its
// own: if its 8-byte FIFO fills meanwhile, it simply holds BUSY until the
// interrupt is back, a few tens of milliseconds later.
static void __no_inline_not_in_flash_func(do_flash)(void *param) {
    const flash_job_t *job = param;
    flash_range_erase(SETTINGS_OFFSET, FLASH_SECTOR_SIZE);
    if (job->page) flash_range_program(SETTINGS_OFFSET, job->page, FLASH_PAGE_SIZE);
}

static bool run(const uint8_t *data, uint32_t len) {
    static uint8_t page[FLASH_PAGE_SIZE];
    if (len > FLASH_PAGE_SIZE) return false;
    memset(page, 0xff, sizeof page);
    if (data) memcpy(page, data, len);
    flash_job_t job = {data ? page : NULL};
    return flash_safe_execute(do_flash, &job, 500) == PICO_OK;
}

bool settings_store_write(const uint8_t *buf, uint32_t len) { return run(buf, len); }
bool settings_store_erase(void) { return run(NULL, 0); }
