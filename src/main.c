// Papyrium Pico bridge: a Centronics printer port on a Pico W that forwards
// every byte to a Papyrium virtual printer over raw TCP.

#include <stdio.h>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "lwip/netif.h"

#include "centronics.h"
#include "config.h"
#include "discovery.h"
#include "link.h"

#define WIFI_RETRY_MS 10000

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// LED: slow blink = no WiFi, fast blink = looking for the server,
// steady = ready, flicker = data moving, double blink = buffer full.
static void update_led(uint32_t t, bool wifi_up, uint32_t delivered) {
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

static void join_wifi(void) {
    printf("wifi: joining \"%s\"\n", WIFI_SSID);
    uint32_t auth = WIFI_PASSWORD[0] ? CYW43_AUTH_WPA2_AES_PSK : CYW43_AUTH_OPEN;
    int err = cyw43_arch_wifi_connect_async(WIFI_SSID, WIFI_PASSWORD[0] ? WIFI_PASSWORD : NULL, auth);
    if (err) printf("wifi: connect request failed (%d)\n", err);
}

int main(void) {
    stdio_init_all();
    printf("\npapyrium-pico-bridge\n");

    // Accept bytes from the computer straight away; they wait in the ring
    // buffer until the network is ready.
    centronics_init();

    if (cyw43_arch_init_with_country(CYW43_COUNTRY_UK)) {
        printf("wifi: chip init failed\n");
        for (;;) tight_loop_contents();
    }
    cyw43_arch_enable_sta_mode();

    struct netif *netif = &cyw43_state.netif[CYW43_ITF_STA];
    netif_set_hostname(netif, BRIDGE_HOSTNAME);
    discovery_init(netif);
    link_init();

    bool wifi_up = false;
    uint32_t last_join = now_ms();
    join_wifi();

    uint32_t last_report = 0, last_reported_bytes = 0;

    for (;;) {
        cyw43_arch_poll();
        uint32_t t = now_ms();

        int status = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
        if (status == CYW43_LINK_UP && !wifi_up) {
            wifi_up = true;
            printf("wifi: up, %s.local is %s\n", BRIDGE_HOSTNAME, ip4addr_ntoa(netif_ip4_addr(netif)));
            discovery_start();
        } else if (status != CYW43_LINK_UP && wifi_up) {
            wifi_up = false;
            printf("wifi: down (%d)\n", status);
            link_reset();
        }
        if (!wifi_up && status != CYW43_LINK_JOIN && status != CYW43_LINK_NOIP &&
            t - last_join >= WIFI_RETRY_MS) {
            last_join = t;
            join_wifi();
        }

        if (wifi_up) {
            discovery_poll(t);
            link_poll(t);
        }

        uint32_t delivered = link_bytes_delivered();
        update_led(t, wifi_up, delivered);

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
