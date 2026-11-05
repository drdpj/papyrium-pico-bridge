# Additional permission for the CYW43 WiFi driver

papyrium-pico-bridge is free software, licensed under the GNU General Public
License, version 3 or (at your option) any later version. See `LICENSE`.

The firmware has to be combined with the Pico SDK's `cyw43-driver` and the
Infineon CYW43439 WiFi firmware it carries, to use the radio on the Pico W
and Pico 2 W. Their licence lets them be used only with Raspberry Pi
devices. That condition is not compatible with the GPL on its own, so the
copyright holders grant this additional permission, under section 7 of the
GNU GPL version 3:

> If you modify this Program, or any covered work, by linking or combining
> it with the Raspberry Pi `cyw43-driver` library, or with the Infineon (formerly
> Cypress) CYW43439 WiFi and Bluetooth firmware it includes, or with modified
> versions of either, containing parts covered by the terms of their
> licences, the licensors of this Program grant you additional permission
> to convey the resulting work. Corresponding Source for a non-source form of
> such a combination shall include the source code for the parts of
> papyrium-pico-bridge used, as well as that of the covered work, but need
> not include the source code, nor a binary only form, of `cyw43-driver` or
> that firmware beyond what their own licences require.

The rest of the Pico SDK (BSD-3-Clause) and lwIP (BSD-3-Clause) are
GPL-compatible and need no exception. `pico_sdk_import.cmake` is copied
from the Pico SDK and keeps its BSD-3-Clause licence.

You may remove this permission from your own copies or modified versions
of the files; it is optional and does not affect the GPL.
