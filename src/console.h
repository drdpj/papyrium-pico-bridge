#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdbool.h>

// Setup console on the USB serial port (and the debug UART).
//
// Connect any terminal (115200 8N1; the speed doesn't matter over USB) and
// type `help`. `wifi` walks through choosing a network and saves it.

void console_init(void);

// Call from the main loop: reads whatever characters have arrived.
void console_poll(void);

// Greeting and short status, printed when a terminal connects.
void console_banner(void);

// Reprint the prompt and anything typed so far, after other output.
void console_redraw(void);

// True while the `wifi` walkthrough is waiting for an answer.
bool console_busy(void);

// ---- Provided by the application ---------------------------------------

// Next character from the terminal, or -1 if none is waiting.
int console_getc(void);

// The settings in use have changed (already applied with settings_set).
void app_settings_changed(bool wifi_changed, bool server_changed);

void app_print_status(void);
void app_start_scan(void);
void app_reboot(void);

#endif
