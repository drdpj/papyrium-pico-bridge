// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later

// Host test for the setup console and settings storage: the real
// console.c and settings.c, typed at through a scripted terminal, saving to
// a fake flash sector.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "console.h"
#include "settings.h"

// ---- Fake flash ------------------------------------------------------------

static uint8_t flash[SETTINGS_RECORD_MAX];
static bool flash_blank = true;
static bool flash_fail;

bool settings_store_read(uint8_t *buf, uint32_t len) {
    if (flash_blank || len > sizeof flash) return false;
    memcpy(buf, flash, len);
    return true;
}
bool settings_store_write(const uint8_t *buf, uint32_t len) {
    if (flash_fail || len > sizeof flash) return false;
    memset(flash, 0xff, sizeof flash);
    memcpy(flash, buf, len);
    flash_blank = false;
    return true;
}
bool settings_store_erase(void) {
    if (flash_fail) return false;
    memset(flash, 0xff, sizeof flash);
    flash_blank = true;
    return true;
}

// ---- Scripted terminal and application hooks ------------------------------

static const char *input;
int console_getc(void) { return (input && *input) ? (unsigned char)*input++ : -1; }

static int changes, wifi_changes, server_changes, scans, statuses, reboots;
void app_settings_changed(bool wifi, bool server) {
    changes++;
    wifi_changes += wifi;
    server_changes += server;
}
void app_print_status(void) { statuses++; }
static const char *fake_scan[] = {"Study Network", "BTHub-12AB", "Cafe Free WiFi"};
static int fake_scan_count;
bool app_start_scan(void) {
    scans++;
    fake_scan_count = 3;    // results arrive "later": see finish_fake_scan()
    return true;
}
int app_scan_count(void) { return fake_scan_count; }
const char *app_scan_ssid(int i) { return fake_scan[i]; }
static void finish_fake_scan(void) {
    for (int i = 0; i < fake_scan_count; i++) printf("  %2d  %s\n", i + 1, fake_scan[i]);
    console_redraw();
}
void app_reboot(void) { reboots++; }

static void type(const char *keys) {
    input = keys;
    console_poll();
}

static void reset_counts(void) { changes = wifi_changes = server_changes = scans = statuses = reboots = 0; }

static int failures;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static void reboot_and_reload(void) {
    settings_init();
    console_init();
}

int main(void) {
    // Fresh board, nothing built in.
    reboot_and_reload();
    CHECK(settings_source() == SETTINGS_FROM_BUILD);
    CHECK(settings_get()->ssid[0] == '\0');
    CHECK(settings_get()->port == 9100);
    console_banner();

    // The walkthrough, with a typo fixed by backspace, an arrow key, a short
    // password that is refused, then the right one.
    type("wifx\bi\r");
    CHECK(console_busy());
    type("Study Netw\x1b[Dork\r");
    CHECK(console_busy());
    type("short\r");
    CHECK(console_busy());                       // refused, asked again
    type("correct horse battery\r");
    CHECK(!console_busy());
    CHECK(!strcmp(settings_get()->ssid, "Study Network"));
    CHECK(!strcmp(settings_get()->password, "correct horse battery"));
    CHECK(settings_source() == SETTINGS_FROM_FLASH);
    CHECK(wifi_changes == 1 && server_changes == 0);

    // Survives a reboot.
    reboot_and_reload();
    CHECK(settings_source() == SETTINGS_FROM_FLASH);
    CHECK(!strcmp(settings_get()->ssid, "Study Network"));
    CHECK(!strcmp(settings_get()->password, "correct horse battery"));

    // Ctrl-C part-way through leaves things alone. CR LF line endings work.
    reset_counts();
    type("wifi\r\nOther\r\n\x03");
    CHECK(!console_busy());
    CHECK(!strcmp(settings_get()->ssid, "Study Network"));
    CHECK(changes == 0);

    // set + apply changes what's in use but not what's saved.
    reset_counts();
    type("set host 192.168.1.20\rset port 9101\r");
    CHECK(!strcmp(settings_get()->host, ""));    // not yet in use
    type("SET port 70000\r");                    // refused, upper-case command ok
    type("apply\r");
    CHECK(!strcmp(settings_get()->host, "192.168.1.20") && settings_get()->port == 9101);
    CHECK(server_changes == 1 && wifi_changes == 0);
    reboot_and_reload();
    CHECK(!strcmp(settings_get()->host, ""));    // wasn't saved

    // set + save persists; quotes keep spaces; blank clears.
    reset_counts();
    type("set instance \" Epson FX-80 (Papyrium) \"\rset password\rsave\r");
    CHECK(!strcmp(settings_get()->instance, " Epson FX-80 (Papyrium) "));
    CHECK(settings_get()->password[0] == '\0');  // open network
    CHECK(wifi_changes == 1 && server_changes == 1);
    reboot_and_reload();
    CHECK(!strcmp(settings_get()->instance, " Epson FX-80 (Papyrium) "));
    CHECK(settings_get()->password[0] == '\0');

    // revert throws edits away.
    type("set ssid Somewhere Else\rrevert\rsave\r");
    reboot_and_reload();
    CHECK(!strcmp(settings_get()->ssid, "Study Network"));

    // Bad values are refused.
    type("set ssid 123456789012345678901234567890123\rset password abc\rapply\r");
    CHECK(!strcmp(settings_get()->ssid, "Study Network"));

    // A corrupted record is ignored, not half-used.
    flash[20] ^= 0x55;
    reboot_and_reload();
    CHECK(settings_source() == SETTINGS_FROM_BUILD);
    CHECK(settings_get()->ssid[0] == '\0');

    // forget erases and goes back to the built-in settings.
    type("wifi\rHome\rpassword1\r");
    CHECK(settings_source() == SETTINGS_FROM_FLASH);
    reset_counts();
    type("forget\r");
    CHECK(settings_source() == SETTINGS_FROM_BUILD && flash_blank);
    CHECK(settings_get()->ssid[0] == '\0' && wifi_changes == 1);

    // A failed flash write is reported, and nothing claims to be saved.
    flash_fail = true;
    type("set ssid Garage\rsave\rshow\r");
    CHECK(settings_source() == SETTINGS_FROM_BUILD);
    flash_fail = false;

    // What went wrong on real hardware: 'scan' at the SSID prompt was taken
    // as the network name, and a blank password saved without asking.
    reset_counts();
    type("wifi\r");
    type("3\r");                                 // no scan yet: refused
    CHECK(console_busy() && scans == 0);
    type("scan\r");
    CHECK(scans == 1 && console_busy());         // scanned, still asking for the SSID
    finish_fake_scan();
    type("7\r");                                 // out of range: asked again
    CHECK(console_busy());
    type("2\r");                                 // picks "BTHub-12AB"
    type("\r");                                  // blank password...
    CHECK(console_busy());                       // ...must be confirmed
    type("n\r");                                 // no: asked for the password again
    CHECK(console_busy());
    type("hub password\r");
    CHECK(!console_busy());
    CHECK(!strcmp(settings_get()->ssid, "BTHub-12AB"));
    CHECK(!strcmp(settings_get()->password, "hub password"));

    // An open network, confirmed; and a network really called "scan".
    type("wifi\r\"scan\"\r\ry\r");
    CHECK(!console_busy());
    CHECK(!strcmp(settings_get()->ssid, "scan"));
    CHECK(settings_get()->password[0] == '\0');
    CHECK(settings_source() == SETTINGS_FROM_FLASH);

    // The other commands reach the application.
    reset_counts();
    type("scan\rstatus\rshow\rhelp\rbogus\rreboot\r");
    CHECK(scans == 1 && statuses == 1 && reboots == 1);
    finish_fake_scan();

    printf("\n%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
