// Copyright (C) 2026 Daniel Jameson
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

// Papyrium Pico bridge: a Centronics printer port on a Pico W that forwards
// every byte to a Papyrium virtual printer over raw TCP.

#include <stdio.h>
#include <string.h>

#include "hardware/watchdog.h"
#include "pico/cyw43_arch.h"
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"
#include "lwip/netif.h"

#include "centronics.h"
#include "config.h"
#include "console.h"
#include "discovery.h"
#include "link.h"
#include "settings.h"

#define WIFI_RETRY_MS 10000

static struct netif *netif;
static bool wifi_up;
static bool rejoin_now;
static int last_link_status = CYW43_LINK_DOWN;

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// ---- LED ---------------------------------------------------------------------
// Slow blink = no WiFi, fast blink = looking for the server, steady = ready,
// flicker = data moving, double blink = buffer full.

static void update_led(uint32_t t, uint32_t delivered) {
    static uint32_t last_delivered;
    static uint32_t flicker_until;
    bool on;
    if (delivered != last_delivered) {
        last_delivered = delivered;
        flicker_until = t + 60;
    }
    if (!wifi_up) {
        on = (t % 1000) < 100;
    } else if (discovery_state() != DISCOVERY_FOUND) {
        on = (t % 250) < 125;
    } else if (centronics_stalled()) {
        uint32_t p = t % 1000;
        on = p < 80 || (p >= 160 && p < 240);
    } else if (t < flicker_until) {
        on = (t % 40) < 20;
    } else {
        on = true;
    }
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
}

// ---- WiFi ----------------------------------------------------------------------

static void join_wifi(void) {
    const settings_t *s = settings_get();
    if (!s->ssid[0]) return;
    printf("wifi: joining \"%s\"\n", s->ssid);
    uint32_t auth = s->password[0] ? CYW43_AUTH_WPA2_AES_PSK : CYW43_AUTH_OPEN;
    int err = cyw43_arch_wifi_connect_async(s->ssid, s->password[0] ? s->password : NULL, auth);
    if (err) printf("wifi: connect request failed (%d)\n", err);
}

static const char *link_status_text(int status) {
    switch (status) {
    case CYW43_LINK_UP: return "connected";
    case CYW43_LINK_JOIN: return "joining";
    case CYW43_LINK_NOIP: return "joined, waiting for an address (DHCP)";
    case CYW43_LINK_BADAUTH: return "the password was refused";
    case CYW43_LINK_NONET: return "the network wasn't found";
    case CYW43_LINK_FAIL: return "joining failed";
    default: return "not connected";
    }
}

static void handle_wifi(uint32_t t) {
    static uint32_t last_join;
    int status = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    if (status != last_link_status) {
        if (status < 0) printf("wifi: %s\n", link_status_text(status));
        last_link_status = status;
    }
    if (status == CYW43_LINK_UP && !wifi_up) {
        wifi_up = true;
        printf("wifi: up, %s.local is %s\n", BRIDGE_HOSTNAME, ip4addr_ntoa(netif_ip4_addr(netif)));
        discovery_start();
    } else if (status != CYW43_LINK_UP && wifi_up) {
        wifi_up = false;
        printf("wifi: down (%d)\n", status);
        link_reset();
    }
    bool joining = status == CYW43_LINK_JOIN || status == CYW43_LINK_NOIP;
    if (!wifi_up && settings_get()->ssid[0] &&
        (rejoin_now || (!joining && t - last_join >= WIFI_RETRY_MS))) {
        rejoin_now = false;
        last_join = t;
        join_wifi();
    }
}

// ---- Console hooks -------------------------------------------------------------

int console_getc(void) {
    int c = getchar_timeout_us(0);
    return c < 0 ? -1 : c;
}

void app_settings_changed(bool wifi_changed, bool server_changed) {
    if (wifi_changed) {
        link_reset();
        if (wifi_up || last_link_status == CYW43_LINK_JOIN || last_link_status == CYW43_LINK_NOIP) {
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        }
        wifi_up = false;
        rejoin_now = true;      // the next pass of the main loop joins the new network
        if (!settings_get()->ssid[0]) printf("No WiFi network set.\n");
    } else if (server_changed) {
        link_reset();
        if (wifi_up) discovery_start();
    }
}

void app_print_status(void) {
    const settings_t *s = settings_get();
    if (!s->ssid[0]) {
        printf("WiFi:     no network set ('wifi' to choose one)\n");
    } else if (wifi_up) {
        printf("WiFi:     connected to \"%s\", address %s (%s.local)\n", s->ssid,
               ip4addr_ntoa(netif_ip4_addr(netif)), BRIDGE_HOSTNAME);
    } else {
        printf("WiFi:     \"%s\": %s\n", s->ssid, link_status_text(last_link_status));
    }

    if (!wifi_up) {
        printf("Server:   waiting for WiFi\n");
    } else if (discovery_state() == DISCOVERY_FOUND) {
        printf("Server:   %s\n", discovery_name());
    } else if (s->host[0]) {
        printf("Server:   looking up %s\n", s->host);
    } else {
        printf("Server:   looking for a Papyrium printer%s%s%s\n", s->instance[0] ? " named \"" : "",
               s->instance, s->instance[0] ? "\"" : "");
    }

    static const char *const link_names[] = {"idle", "connecting", "connected", "waiting to retry"};
    printf("Link:     %s\n", link_names[link_state()]);
    printf("Printing: %lu bytes delivered, %lu waiting%s\n", (unsigned long)link_bytes_delivered(),
           (unsigned long)(centronics_head() - centronics_tail()),
           centronics_stalled() ? " (buffer full: computer held off)" : "");
}

// Scan results, strongest first, one line per network name.
#define MAX_SCAN 20
static struct {
    char ssid[33];
    int16_t rssi;
    uint16_t channel;
    bool secured;
} scan[MAX_SCAN];
static int n_scan;
static bool scanning;

static int scan_cb(void *env, const cyw43_ev_scan_result_t *r) {
    (void)env;
    if (!r->ssid_len || r->ssid_len > 32) return 0;      // hidden network
    char name[33];
    memcpy(name, r->ssid, r->ssid_len);
    name[r->ssid_len] = '\0';
    for (int i = 0; i < n_scan; i++) {
        if (!strcmp(scan[i].ssid, name)) {
            if (r->rssi > scan[i].rssi) {
                scan[i].rssi = r->rssi;
                scan[i].channel = r->channel;
            }
            return 0;
        }
    }
    if (n_scan == MAX_SCAN) return 0;
    snprintf(scan[n_scan].ssid, sizeof scan[n_scan].ssid, "%s", name);
    scan[n_scan].rssi = r->rssi;
    scan[n_scan].channel = r->channel;
    scan[n_scan].secured = r->auth_mode != 0;
    n_scan++;
    return 0;
}

bool app_start_scan(void) {
    if (scanning) {
        printf("Already scanning.\n");
        return false;
    }
    cyw43_wifi_scan_options_t opts = {0};
    n_scan = 0;
    int err = cyw43_wifi_scan(&cyw43_state, &opts, NULL, scan_cb);
    if (err) {
        printf("Couldn't start a scan (%d); try again in a moment.\n", err);
        return false;
    }
    scanning = true;
    printf("Scanning...\n");
    return true;
}

int app_scan_count(void) { return scanning ? 0 : n_scan; }
const char *app_scan_ssid(int i) { return (i >= 0 && i < n_scan) ? scan[i].ssid : ""; }

static void finish_scan(void) {
    scanning = false;
    // Strongest first.
    for (int i = 1; i < n_scan; i++)
        for (int j = i; j > 0 && scan[j].rssi > scan[j - 1].rssi; j--) {
            __typeof__(scan[0]) tmp = scan[j];
            scan[j] = scan[j - 1];
            scan[j - 1] = tmp;
        }
    if (!n_scan) printf("No networks found.\n");
    for (int i = 0; i < n_scan; i++)
        printf("  %2d  %4d dBm  ch %2u  %-4s  %s\n", i + 1, scan[i].rssi, scan[i].channel,
               scan[i].secured ? "WPA" : "open", scan[i].ssid);
    console_redraw();
}

void app_reboot(void) {
    stdio_flush();
    sleep_ms(50);
    watchdog_reboot(0, 0, 0);
    for (;;) tight_loop_contents();
}

// ---- Main ----------------------------------------------------------------------

int main(void) {
    stdio_init_all();

    // Accept bytes from the computer straight away; they wait in the ring
    // buffer until the network is ready.
    centronics_init();
    settings_init();
    console_init();
    printf("\npapyrium-pico-bridge\n");

    if (cyw43_arch_init_with_country(CYW43_COUNTRY_UK)) {
        printf("wifi: chip init failed\n");
        for (;;) tight_loop_contents();
    }
    cyw43_arch_enable_sta_mode();

    netif = &cyw43_state.netif[CYW43_ITF_STA];
    netif_set_hostname(netif, BRIDGE_HOSTNAME);
    discovery_init(netif);
    link_init();
    rejoin_now = true;
    console_banner();

    bool usb_was_connected = false;
    uint32_t usb_connected_at = 0;
    bool banner_due = false;
    uint32_t last_report = 0, last_reported_bytes = 0;

    for (;;) {
        cyw43_arch_poll();
        uint32_t t = now_ms();

        handle_wifi(t);
        if (wifi_up) {
            discovery_poll(t);
            link_poll(t);
        }

        // Greet a terminal when one opens the USB serial port, after a moment
        // for it to settle.
        bool usb_connected = stdio_usb_connected();
        if (usb_connected && !usb_was_connected) {
            usb_connected_at = t;
            banner_due = true;
        }
        usb_was_connected = usb_connected;
        if (banner_due && t - usb_connected_at >= 200) {
            banner_due = false;
            console_banner();
        }

        console_poll();
        if (scanning && !cyw43_wifi_scan_active(&cyw43_state)) finish_scan();

        uint32_t delivered = link_bytes_delivered();
        update_led(t, delivered);

        if (t - last_report >= 10000 && delivered != last_reported_bytes) {
            last_report = t;
            last_reported_bytes = delivered;
            printf("stats: %lu bytes delivered, %lu buffered\n", (unsigned long)delivered,
                   (unsigned long)(centronics_head() - centronics_tail()));
        }

        // Sleep until the WiFi chip has work or 1 ms passes. The parallel
        // port runs on PIO + interrupt and is unaffected.
        cyw43_arch_wait_for_work_until(make_timeout_time_ms(1));
    }
}
