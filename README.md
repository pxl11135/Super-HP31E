# Super-HP31E

[日本語](README_JP.md)

Restoring a vintage HP-31E scientific calculator with a Raspberry Pi Pico (RP2040), retaining the original LED display, keyboard and enclosure. The prototype uses point-to-point wiring rather than a custom PCB.

![Working prototype](images/super31e_front.webp)

## Features

- ACT microcode emulation derived from NP25 / Nonpareil
- Original ten-digit LED display and sign indicator
- Full 7 × 5 keyboard matrix mapping (30 populated positions)
- Original-speed and turbo modes, setup menu and game mode
- Automatic power-off and dormant sleep with physical-key wake
- USB serial diagnostic console and LittleFS ROM/configuration storage

## Getting started

Use Arduino IDE with an RP2040 Arduino-Pico board package and select Raspberry Pi Pico. Open `firmware/ACT_Emulator_V0_11_5/ACT_Emulator_V0_11_5.ino`. The exact board package version has not been recorded or independently build-tested for this package.

Connect the USB serial console at 9600 baud. Enter `help` for commands. A legally obtained HP-31E ROM text file is required; it is not included. Enter `load`, send 2048 lines of sequential octal address and 10-bit word pairs, then enter `romcheck`, `save`, and `boot`. Both ROM CRC checks should report PASS. If LittleFS is unavailable, `fsformat YES` erases its contents; use only when appropriate.

See [GPIO mapping](hardware/pinout.md) before wiring. The power and battery circuit is not yet documented as a validated design.

![Internal prototype wiring](images/super31e_internal.webp)

## License and credits

Firmware: GPL-2.0-only, as stated in the source headers. See [LICENSE](LICENSE). Original notices are preserved, including Eric L. Smith and Chris Chung. ROM material is excluded pending redistribution review. HP and Raspberry Pi names identify the original hardware; this is an independent restoration project.

## Status

Development snapshot V0.11.5. Photos show a working prototype, not a finished production unit. Hardware documentation is preliminary.
