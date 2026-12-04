# Additional permission for the cyw43-driver

papyrium-pico-bridge is free software, licensed under the GNU General Public
License, version 3 or (at your option) any later version. See `LICENSE`.

## Additional permission under GNU GPL version 3 section 7

If you modify this Program, or any covered work, by linking or combining it
with the cyw43-driver software originally published by George Robotics Pty
Ltd, or a modified version of that software, under the terms of the Raspberry
Pi Ltd licence reproduced in LICENSE.RP accompanying this Program, together
with the CYW43xx WiFi and Bluetooth chip firmware and NVRAM images that are
distributed with that driver, the copyright holders granting this additional
permission permit you to convey the resulting work.

Corresponding Source for a non-source form of such a combination shall include
the source code for the parts of cyw43-driver used, including any
modifications, as well as the Corresponding Source for the covered work. The
chip firmware and NVRAM images are only distributed in binary form, and run on
the WiFi chip rather than on the RP2040 or RP2350. For them, Corresponding
Source need only include them in the form in which they are distributed with
the driver (the header files in its `firmware/` directory). The driver source
and the firmware images remain subject to their own applicable licences.

This additional permission does not alter the licence terms applicable to
cyw43-driver or grant any rights in that software. Except as expressly
permitted above, all requirements of the GNU General Public License version 3
remain applicable to the covered work.

If you modify this Program, you may extend this additional permission to your
modifications, provided you have the necessary copyright authority to do so,
but you are not obliged to do so. You may remove this additional permission
from your version in accordance with section 7 of the GNU General Public
License version 3.

## Source of LICENSE.RP

`LICENSE.RP` is copied unchanged from `lib/cyw43-driver/LICENSE.RP` in Pico
SDK 2.3.1 (cyw43-driver commit `055d64274b014dd7b1c2fc94d26e8a18face7124`),
the version the firmware in `firmware/` is built with. Check it again when
moving to a new SDK.

## Other components

The rest of the Pico SDK (BSD-3-Clause), lwIP (BSD-3-Clause), TinyUSB (MIT)
and the toolchain's C runtime (newlib, and libgcc under the GCC Runtime Library
Exception) are GPL-compatible and need no exception. `pico_sdk_import.cmake`
is copied from the Pico SDK and keeps its BSD-3-Clause licence.
