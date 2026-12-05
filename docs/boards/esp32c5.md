# ESP32-C5 boards

Environment: `esp32c5`. Profile: [`src/hal/boards/esp32c5.h`](../../src/hal/boards/esp32c5.h).

> **Status:** the firmware builds for the ESP32-C5 and runs the core (console, `info`, `board`).
> The pin map of the external parts and the list of reserved pins are completed when the board
> has been tested on the bench.

## Why the ESP32-C5

It is the first ESP32 with **dual-band Wi-Fi**: it sees networks on 2.4 GHz and on 5 GHz. Many
home and office networks today run on 5 GHz, invisible to the ESP32-S3.

| | |
|---|---|
| Chip | ESP32-C5: 1 RISC-V core at 240 MHz, 384 KB of internal RAM |
| Radios | Wi-Fi 6 (802.11 ax) at 2.4 GHz and 5 GHz, Bluetooth LE 5 |
| USB | USB Serial/JTAG of the chip |

## Boards

| Board | Pins | Use |
|-------|------|-----|
| ESP32-C5 "mini" boards | Few | Tests of the radio tools, small devices |
| ESP32-C5-DevKitC-1 | Many | Display, SD card and modules together |

## Build and flash

```sh
pio run -e esp32c5 -t upload
pio device monitor
```

The environment uses the 4 MB partition table, the smallest flash found on these boards: the
same image runs on boards with 8 or 16 MB.

The console runs on the USB of the chip (`ARDUINO_USB_CDC_ON_BOOT=1`). Boards that have a USB to
serial chip (CH340, CP2102) and wire the console to it need `-DARDUINO_USB_CDC_ON_BOOT=0` in
`boards/esp32c5.ini`.

## Check

`info` must show `ESP32-C5` and list `Wi-Fi 5 GHz` among the radios.
