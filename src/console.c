// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

#include "console.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "settings.h"

#define CONSOLE_LINE_MAX 128

typedef enum {
    MODE_COMMAND,
    MODE_ASK_SSID,
    MODE_ASK_PASSWORD,
    MODE_CONFIRM_OPEN,      // blank password: really an open network?
} console_mode_t;

static console_mode_t mode = MODE_COMMAND;
static char line[CONSOLE_LINE_MAX];
static size_t len;
static bool last_was_cr;
static int escape;          // inside a terminal escape sequence (arrow keys etc.)
static bool skip_prompt;    // something else will print the prompt (a scan)

// Edits made with `set`, not yet applied or saved.
static settings_t pending;
static bool dirty;
// The settings in use were applied but never saved.
static bool unsaved_in_use;

// ---- Output helpers --------------------------------------------------------

static void prompt(void) {
    switch (mode) {
    case MODE_COMMAND: printf("bridge> "); break;
    case MODE_ASK_SSID: printf("Network name (SSID): "); break;
    case MODE_ASK_PASSWORD: printf("Password (blank for an open network): "); break;
    case MODE_CONFIRM_OPEN: printf("Join \"%s\" with no password, as an open network? (y/n): ", pending.ssid); break;
    }
    fflush(stdout);
}

static void show_value(const char *label, const char *value, const char *if_empty) {
    printf("  %-9s %s\n", label, value[0] ? value : if_empty);
}

static void show_settings(const settings_t *s, const char *title) {
    printf("%s\n", title);
    show_value("ssid", s->ssid, "(not set)");
    if (s->password[0]) printf("  %-9s set (%u characters)\n", "password", (unsigned)strlen(s->password));
    else printf("  %-9s (none: open network)\n", "password");
    if (s->host[0]) printf("  %-9s %s port %u\n", "server", s->host, s->port);
    else printf("  %-9s found automatically over mDNS\n", "server");
    show_value("instance", s->instance, "(any Papyrium printer)");
}

static void help(void) {
    printf(
        "Commands:\n"
        "  wifi                 choose a WiFi network, then save and connect\n"
        "  scan                 list nearby networks (then 'wifi' and a number)\n"
        "  status               WiFi, server and printing status\n"
        "  show                 settings in use, and any unsaved edits\n"
        "  set ssid <name>      edit a setting (quote a value to keep leading or\n"
        "  set password <pw>    trailing spaces; leave it blank to clear it)\n"
        "  set host <name|ip>   fixed server; blank = find it over mDNS\n"
        "  set port <n>         port for a fixed server (9100)\n"
        "  set instance <name>  only use the Papyrium printer with this name\n"
        "  apply                use the edits now, without saving\n"
        "  save                 save the edits (or settings in use) and use them\n"
        "  revert               throw away unsaved edits\n"
        "  forget               erase saved settings; back to the built-in ones\n"
        "  reboot               restart the bridge\n");
}

void console_banner(void) {
    const settings_t *s = settings_get();
    printf("\n\npapyrium-pico-bridge setup console. Type 'help' for commands.\n");
    if (!s->ssid[0]) {
        printf("No WiFi network is set: type 'wifi' to choose one.\n");
    } else {
        printf("WiFi network: \"%s\" (%s). Type 'wifi' to change it.\n", s->ssid,
               settings_source() == SETTINGS_FROM_FLASH ? "saved" : "built in");
    }
    prompt();
}

// ---- Applying settings -----------------------------------------------------

static void apply(const settings_t *next) {
    const settings_t *cur = settings_get();
    bool wifi_changed = strcmp(cur->ssid, next->ssid) || strcmp(cur->password, next->password);
    bool server_changed = strcmp(cur->host, next->host) || cur->port != next->port ||
                          strcmp(cur->instance, next->instance);
    settings_set(next);
    dirty = false;
    if (wifi_changed || server_changed) unsaved_in_use = true;
    if (wifi_changed || server_changed) app_settings_changed(wifi_changed, server_changed);
}

static void save(void) {
    if (dirty) apply(&pending);
    if (settings_save()) {
        unsaved_in_use = false;
        printf("Saved.\n");
    } else {
        printf("Could not save to flash: the settings are in use, but only until a restart.\n");
    }
}

// ---- The `wifi` walkthrough -----------------------------------------------

static void take_value(const char *src, char *dst, size_t size);

static void wizard_finish(void) {
    mode = MODE_COMMAND;
    char ssid[SETTINGS_SSID_MAX + 1];
    snprintf(ssid, sizeof ssid, "%s", pending.ssid);
    save();
    printf("Joining \"%s\"; 'status' shows how it's going.\n", ssid);
}

static bool all_digits(const char *s) {
    if (!*s) return false;
    for (; *s; s++)
        if (!isdigit((unsigned char)*s)) return false;
    return true;
}

static void wizard_ssid(const char *answer) {
    char ssid[CONSOLE_LINE_MAX];
    size_t n = strlen(answer);
    bool quoted = n >= 2 && answer[0] == '"' && answer[n - 1] == '"';

    if (!quoted && !strcasecmp(answer, "scan")) {
        if (app_start_scan()) skip_prompt = true;   // the list ends with the prompt
        return;
    }
    if (!quoted && all_digits(answer)) {
        int pick = atoi(answer);
        if (app_scan_count() == 0) {
            printf("Type 'scan' first to list the networks, then pick one by number.\n"
                   "(For a network really called \"%s\", type it in quotes.)\n", answer);
            return;
        }
        if (pick < 1 || pick > app_scan_count()) {
            printf("There's no network %d; pick 1 to %d, or 'scan' again.\n", pick, app_scan_count());
            return;
        }
        snprintf(ssid, sizeof ssid, "%s", app_scan_ssid(pick - 1));
    } else {
        take_value(answer, ssid, sizeof ssid);
    }

    const char *why = settings_check_ssid(ssid);
    if (why) {
        printf("Sorry, %s. Type a network name, or 'scan'. (Ctrl-C to give up.)\n", why);
        return;
    }
    if (!dirty) pending = *settings_get();
    snprintf(pending.ssid, sizeof pending.ssid, "%s", ssid);
    dirty = true;
    printf("Network: \"%s\"\n", pending.ssid);
    mode = MODE_ASK_PASSWORD;
}

static void wizard_password(const char *answer) {
    const char *why = settings_check_password(answer);
    if (why) {
        printf("Sorry, %s. (Ctrl-C to give up.)\n", why);
        return;
    }
    snprintf(pending.password, sizeof pending.password, "%s", answer);
    if (!answer[0]) {
        mode = MODE_CONFIRM_OPEN;
        return;
    }
    wizard_finish();
}

static void wizard_confirm_open(const char *answer) {
    if (answer[0] == 'y' || answer[0] == 'Y') {
        wizard_finish();
    } else if (answer[0] == 'n' || answer[0] == 'N') {
        mode = MODE_ASK_PASSWORD;
    } else {
        printf("Please answer y or n.\n");
    }
}

static void wizard_answer(const char *answer) {
    switch (mode) {
    case MODE_ASK_SSID: wizard_ssid(answer); break;
    case MODE_ASK_PASSWORD: wizard_password(answer); break;
    case MODE_CONFIRM_OPEN: wizard_confirm_open(answer); break;
    default: break;
    }
}

static void wizard_start(void) {
    printf("Set up WiFi. Type the network's name, or 'scan' to list the networks in\n"
           "range and pick one by number. Ctrl-C gives up.\n");
    mode = MODE_ASK_SSID;
}

static void wizard_cancel(void) {
    printf("^C\n");
    if (mode != MODE_COMMAND) {
        printf("WiFi settings left as they were.\n");
        dirty = false;
    }
    mode = MODE_COMMAND;
}

// ---- Commands --------------------------------------------------------------

// The value after "set <key> ": the rest of the line, optionally quoted.
static void take_value(const char *src, char *dst, size_t size) {
    size_t n = strlen(src);
    if (n >= 2 && src[0] == '"' && src[n - 1] == '"') {
        src++;
        n -= 2;
    }
    if (n >= size) n = size - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void cmd_set(char *args) {
    char *key = args;
    while (*key == ' ') key++;
    char *value = key;
    while (*value && *value != ' ') value++;
    if (*value) *value++ = '\0';    // exactly one space separates key and value

    if (!dirty) pending = *settings_get();
    settings_t next = pending;

    // Read into a buffer longer than any setting, so an over-long value is
    // refused rather than quietly cut short.
    char v[CONSOLE_LINE_MAX];
    take_value(value, v, sizeof v);
    const char *why = NULL;

    if (!strcmp(key, "ssid")) {
        if (!(why = settings_check_ssid(v))) snprintf(next.ssid, sizeof next.ssid, "%s", v);
    } else if (!strcmp(key, "password")) {
        if (!(why = settings_check_password(v))) snprintf(next.password, sizeof next.password, "%s", v);
    } else if (!strcmp(key, "host")) {
        if (strlen(v) > SETTINGS_HOST_MAX) why = "host names here are at most 63 characters";
        else snprintf(next.host, sizeof next.host, "%s", v);
    } else if (!strcmp(key, "port")) {
        char *end;
        long port = strtol(v, &end, 10);
        if (end == v || *end || port < 1 || port > 65535) {
            printf("Not changed: the port is a number from 1 to 65535.\n");
            return;
        }
        next.port = (uint16_t)port;
    } else if (!strcmp(key, "instance")) {
        if (strlen(v) > SETTINGS_INSTANCE_MAX) why = "instance names are at most 63 characters";
        else snprintf(next.instance, sizeof next.instance, "%s", v);
    } else {
        printf("Settings are ssid, password, host, port and instance.\n");
        return;
    }
    if (why) {
        printf("Not changed: %s.\n", why);
        return;
    }
    pending = next;
    dirty = true;
    printf("Changed (not yet in use): 'apply' to try it, 'save' to keep it.\n");
}

static void run_command(char *cmd) {
    while (*cmd == ' ') cmd++;
    char *end = cmd + strlen(cmd);
    while (end > cmd && end[-1] == ' ') *--end = '\0';
    if (!*cmd) return;

    char *args = cmd;
    while (*args && *args != ' ') args++;
    if (*args) *args++ = '\0';
    for (char *p = cmd; *p; p++) *p = (char)tolower((unsigned char)*p);

    if (!strcmp(cmd, "help") || !strcmp(cmd, "?")) {
        help();
    } else if (!strcmp(cmd, "wifi")) {
        wizard_start();
    } else if (!strcmp(cmd, "scan")) {
        if (app_start_scan()) skip_prompt = true;
    } else if (!strcmp(cmd, "status")) {
        app_print_status();
    } else if (!strcmp(cmd, "show")) {
        show_settings(settings_get(), unsaved_in_use ? "In use (not saved; lost on restart):"
                                      : settings_source() == SETTINGS_FROM_FLASH ? "In use (saved):"
                                      : "In use (built in):");
        if (dirty) show_settings(&pending, "Unsaved edits ('apply', 'save' or 'revert'):");
    } else if (!strcmp(cmd, "set")) {
        cmd_set(args);
    } else if (!strcmp(cmd, "apply")) {
        if (!dirty) printf("No edits to apply.\n");
        else { apply(&pending); printf("In use now, but not saved.\n"); }
    } else if (!strcmp(cmd, "save")) {
        save();
    } else if (!strcmp(cmd, "revert")) {
        dirty = false;
        printf("Edits thrown away.\n");
    } else if (!strcmp(cmd, "forget")) {
        settings_t before = *settings_get();
        if (settings_forget()) {
            printf("Saved settings erased; using the built-in ones.\n");
            unsaved_in_use = false;
            settings_t now = *settings_get();
            settings_set(&before);      // so apply() sees what changed
            apply(&now);
        } else {
            printf("Could not erase the saved settings.\n");
        }
    } else if (!strcmp(cmd, "reboot")) {
        printf("Restarting.\n");
        app_reboot();
    } else {
        printf("Unknown command '%s'. Type 'help'.\n", cmd);
    }
}

// ---- Line editing ----------------------------------------------------------

static void end_of_line(void) {
    printf("\n");
    line[len] = '\0';
    len = 0;
    skip_prompt = false;
    if (mode == MODE_COMMAND) run_command(line);
    else wizard_answer(line);
    memset(line, 0, sizeof line);     // don't leave passwords lying about
    if (!skip_prompt) prompt();
}

void console_init(void) {
    len = 0;
    dirty = unsaved_in_use = false;
    mode = MODE_COMMAND;
}

void console_redraw(void) {
    prompt();
    for (size_t i = 0; i < len; i++) putchar(mode == MODE_ASK_PASSWORD ? '*' : line[i]);
    fflush(stdout);
}

bool console_busy(void) { return mode != MODE_COMMAND; }

void console_poll(void) {
    int c;
    while ((c = console_getc()) >= 0) {
        bool cr = (c == '\r');
        if (c == '\n' && last_was_cr) {     // CR LF: already handled
            last_was_cr = false;
            continue;
        }
        last_was_cr = cr;

        if (escape) {                       // ESC [ ... final byte, or ESC x
            if (escape == 1) escape = (c == '[' || c == 'O') ? 2 : 0;
            else if (c >= 0x40 && c <= 0x7e) escape = 0;
            continue;
        }
        if (c == 27) {
            escape = 1;
            continue;
        }

        if (c == '\r' || c == '\n') {
            end_of_line();
        } else if (c == 3) {                // Ctrl-C
            len = 0;
            wizard_cancel();
            prompt();
        } else if (c == 21) {               // Ctrl-U: clear the line
            while (len) { printf("\b \b"); len--; }
        } else if (c == 8 || c == 127) {    // backspace / delete
            if (len) { printf("\b \b"); len--; }
        } else if (c >= 32 && c < 127) {
            if (len < CONSOLE_LINE_MAX - 1) {
                line[len++] = (char)c;
                putchar(mode == MODE_ASK_PASSWORD ? '*' : c);
            }
        }
        // Other control characters and escape sequences are ignored.
        fflush(stdout);
    }
}
