# Super-HP31E V0.11.5 — Build and installation

[日本語](BUILD_JP.md)

## 1. Install Arduino IDE

Install Arduino IDE 2.x from https://www.arduino.cc/en/software . In File → Preferences, add this Additional Boards Manager URL:

`https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json`

In Boards Manager, install Raspberry Pi Pico/RP2040/RP2350 by Earle F. Philhower, III (not Arduino Mbed OS).

## 2. Compile

Download the repository using Code → Download ZIP and extract it. Open `firmware/ACT_Emulator_V0_11_5/ACT_Emulator_V0_11_5.ino` in Arduino IDE. Keep `act_core.h` in the same sketch directory. LittleFS, Pico SDK and TinyUSB are supplied by the board package.

Recommended starting settings (not a recorded, build-tested configuration):

| Setting | Value |
|---|---|
| Board | Raspberry Pi Pico (RP2040) |
| CPU Speed | 133 MHz |
| Flash Size | 2MB with at least 256KB filesystem (e.g. 1MB sketch / 1MB FS) |
| USB Stack | Pico SDK (default; firmware uses TinyUSB APIs) |
| Other settings | Defaults |

Do not select a flash layout without a filesystem. Menu names vary by core version. Click Verify to compile.

## 3. Upload

For the first upload, disconnect USB, hold BOOTSEL, reconnect using a USB data cable and release BOOTSEL when RPI-RP2 appears. Click Upload; select the UF2 board or COM port if necessary. Subsequent uploads normally use the COM port. Repeat BOOTSEL if needed.

## 4. Install the ROM

Close Arduino Serial Monitor. Open the Pico COM port in Tera Term: 9600 baud, 8 data bits, no parity, 1 stop bit, no flow control, CR or CRLF transmit newline, local echo off. USB CDC does not depend on the nominal baud rate.

Enter `help` to check communication and `apo off` to prevent sleep during setup. Enter `load`. When `Send HP31E_ROM.txt now` appears, use File → Send file to send [HP31E_ROM.txt](../rom/HP31E_ROM.txt) as text, not binary. No conversion is required. If transfer fails, add a few milliseconds of line delay and restart with `load`.

Enter `romcheck`. Expected output:

```
ROM 0000 CRC=0170 PASS
ROM 2000 CRC=0170 PASS
```

Enter `save` and check for `ROM SAVED`. If saving fails, check CRC and the filesystem partition. Only if the filesystem needs initialization, enter `fsformat YES`, then retry `save`. **Formatting erases existing ROM and settings in LittleFS.**

Enter `boot`. Check for `ROM CRC : PASS` and `ACT     : READY`. The saved ROM is loaded automatically on subsequent startup.

## 5. Test

Enter `2`, `enter`, `3`, `+` separately and check that the result is 5. Repeat using the physical keyboard. Explore `speed original`, `speed turbo`, `menu`, `game`, `apo 60` and `config save`. Restore your desired APO setting before saving configuration. Use `help` for the command list.

## Verification and rights

The ROM format, commands and CRC were checked against V0.11.5 source. The exact original Arduino core version is not recorded; this guide has not been independently compiled or uploaded to hardware. See [ROM rights notice](../rom/README.md) before public redistribution.
