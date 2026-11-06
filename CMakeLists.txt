# Copyright (C) 2026 Daniel Jameson
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission for the CYW43 driver: see LICENSE-EXCEPTION.md

cmake_minimum_required(VERSION 3.13)

# Default to the Pico W; pass -DPICO_BOARD=pico2_w for a Pico 2 W.
if (NOT DEFINED PICO_BOARD)
    set(PICO_BOARD pico_w)
endif()

include(pico_sdk_import.cmake)

project(papyrium_pico_bridge C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

# ---- Build-time configuration -------------------------------------------
set(WIFI_SSID      "" CACHE STRING "Default WiFi network name (can be changed over USB)")
set(WIFI_PASSWORD  "" CACHE STRING "WiFi password (empty for an open network)")
set(PAPYRIUM_HOST  "" CACHE STRING "Fixed server hostname or IP; empty = discover via mDNS")
set(PAPYRIUM_PORT  "9100" CACHE STRING "Server port when PAPYRIUM_HOST is set")
set(PAPYRIUM_INSTANCE "" CACHE STRING "Only use a server whose DNS-SD instance name matches; empty = first found")
set(BRIDGE_HOSTNAME   "papyrium-bridge" CACHE STRING "The bridge's own mDNS hostname (.local)")

if (WIFI_SSID STREQUAL "")
    message(STATUS "No WIFI_SSID built in: set the network over USB with the 'wifi' command")
endif()

add_executable(papyrium_pico_bridge
    src/main.c
    src/centronics.c
    src/discovery.c
    src/link.c
    src/settings.c
    src/settings_flash.c
    src/console.c
)

target_compile_options(papyrium_pico_bridge PRIVATE -Wall -Wextra -Wno-format-truncation)

pico_generate_pio_header(papyrium_pico_bridge ${CMAKE_CURRENT_LIST_DIR}/src/centronics.pio)

target_include_directories(papyrium_pico_bridge PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}        # lwipopts.h
    ${CMAKE_CURRENT_LIST_DIR}/src
)

target_compile_definitions(papyrium_pico_bridge PRIVATE
    WIFI_SSID="${WIFI_SSID}"
    WIFI_PASSWORD="${WIFI_PASSWORD}"
    PAPYRIUM_HOST="${PAPYRIUM_HOST}"
    PAPYRIUM_PORT=${PAPYRIUM_PORT}
    PAPYRIUM_INSTANCE="${PAPYRIUM_INSTANCE}"
    BRIDGE_HOSTNAME="${BRIDGE_HOSTNAME}"
)

target_link_libraries(papyrium_pico_bridge
    pico_stdlib
    hardware_pio
    pico_cyw43_arch_lwip_poll
    pico_lwip_mdns
    hardware_flash
    hardware_watchdog
    pico_flash
)

pico_enable_stdio_usb(papyrium_pico_bridge 1)
pico_enable_stdio_uart(papyrium_pico_bridge 1)   # GP0/GP1 debug UART
pico_add_extra_outputs(papyrium_pico_bridge)
