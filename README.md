# Super-HP31E

### Bringing a classic HP calculator back to life — and beyond.

[日本語](README_JP.md)

![Super-HP31E working prototype](images/super31e_front.webp)

## Project Overview

What if a vintage HP-31E with failed custom ICs could be brought back to life using a modern, inexpensive microcontroller?

Super-HP31E is a restoration and enhancement project that replaces the original calculator ICs with a Raspberry Pi Pico (RP2040).

The goal is not simply to repair a broken calculator, but to preserve the character of the original HP-31E while adding capabilities that were never available on the original machine.

The original enclosure, keyboard, red LED display and circuit board are retained. No custom replacement PCB is required.

**Classic hardware. Modern technology. A new life for the HP-31E.**

## Beyond the Original HP-31E

| Feature | Super-HP31E |
|---|---|
| Calculation engine | ACT microcode emulation |
| CPU speed | Original-speed / Turbo selectable |
| Display | Original red LED display |
| LED brightness | Five selectable levels |
| Keyboard | Original physical keyboard |
| Automatic power-off | Configurable timeout |
| Low-power mode | Dormant sleep with physical-key wake-up |
| Setup menu | Built-in configuration interface |
| Game | Built-in LED reaction game |
| Configuration storage | Non-volatile flash memory |
| PC interface | USB serial console |

## Enhanced Features

### Selectable CPU Speed

Experience the authentic calculation speed of the original HP-31E, or switch to Turbo mode for faster calculations.

### Adjustable LED Brightness

The original red LED display is one of the most attractive features of this classic calculator.

Super-HP31E provides five brightness levels, allowing the user to adjust the display to suit ambient lighting and personal preference.

### Automatic Power-Off and Low Power Consumption

Automatic Power-Off (APO) helps reduce battery consumption when the calculator is not in use.

Selectable timeout settings:

- 10 seconds
- 30 seconds
- 1 minute
- 5 minutes
- 10 minutes
- 30 minutes
- OFF

The Pico enters dormant sleep mode while retaining the ACT state. A physical key can wake the calculator.

### Built-in Setup Menu

The calculator includes a dedicated setup menu using the original LED display and physical keyboard.

CPU speed, LED brightness and APO settings can be adjusted without a PC. Configuration settings can be saved to flash memory.

### Built-in LED Game

Who says a scientific calculator cannot be fun?

Super-HP31E includes a simple reaction game using the original LED display.

A moving LED segment travels across the display. The player must press ENTER at the correct moment. The game becomes progressively faster as the score increases.

The game operates independently of the ACT calculator registers.

### USB Serial Interface

A USB serial console provides access to diagnostic functions, ROM loading, configuration and calculator operation from a PC.

## Hardware Modification

![Internal wiring](images/super31e_internal.webp)

The original circuit board is reused as the foundation of the restoration.

The following original components are removed:

- One 40-pin ACT LSI
- Three 8-pin ICs
- Original DC-DC converter module

The Raspberry Pi Pico GPIO pins are connected directly to the appropriate pads on the original circuit board.

The original LED display is driven through current-limiting resistors, and the original keyboard matrix is scanned by the Pico.

This point-to-point wiring approach eliminates the need to manufacture a custom PCB.

## Hardware Documentation

- [Modified circuit diagram (PDF)](hardware/Super_HP31E_Schematic_V0.11.5.pdf)
- [GPIO pin assignment](hardware/pinout.md)

Verify the wiring against your actual calculator before applying power. PCB revisions may differ.

## Getting Started

Use Arduino IDE with the Arduino-Pico RP2040 board package.

Select Raspberry Pi Pico and open:

`firmware/ACT_Emulator_V0_11_5/ACT_Emulator_V0_11_5.ino`

Connect the USB serial console at 9600 baud and enter `help` to display the available commands.

A legally obtained HP-31E ROM text file is required and is not included in this repository.

ROM installation:

1. Enter `load`.
2. Transfer the 2048-word ROM text file.
3. Enter `romcheck` and verify that both CRC checks report PASS.
4. Enter `save`.
5. Enter `boot`.

## Project Status

Current development version: V0.11.5

The working prototype demonstrates the feasibility of restoring an HP-31E using a Raspberry Pi Pico while preserving its original appearance and operating experience.

Hardware documentation and battery operation are still being refined.

## License and Acknowledgements

The firmware is distributed under GPL-2.0-only.

The ACT emulation is derived from NP25 / Nonpareil. Original copyright notices, including those of Eric L. Smith and Chris Chung, are retained.

See [LICENSE](LICENSE) for details.

ROM material is not included pending redistribution rights review.

Super-HP31E is an independent restoration project and is not an official HP or Raspberry Pi product.

---

**Preserving the past. Enhancing the experience.**

**Super-HP31E — more than a restoration.**
