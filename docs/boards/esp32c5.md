# ESP32-C5 boards

Environment: `esp32c5`. Profile: [`src/hal/boards/esp32c5.h`](../../src/hal/boards/esp32c5.h).

> **Status:** the ESP32-C5 is the Wi-Fi radio of the two-board device. As the link **slave** it runs
> the Wi-Fi tools — scan, channels, signal, locate, stations, probes, hidden, WPS, monitor, deauth,
> handshake/EAPOL, evil-twin, honeypot, pwnagotchi, wardrive, loopmax — and streams their results to
> the S3 over the UART link. It drives no display and holds no SD card; a capture streams to the
> S3's card. Its own modules (W5500, CC1101, LoRa) on the FSPI bus are planned.

## Why the ESP32-C5

It is the first ESP32 with **dual-band Wi-Fi**: it sees networks on 2.4 GHz and on 5 GHz. Many
home and office networks today run on 5 GHz, invisible to the ESP32-S3.

| | |
|---|---|
| Chip | ESP32-C5: 1 RISC-V core at 240 MHz, 384 KB of internal RAM, **no PSRAM** (~85 KB free heap) |
| Radios | Wi-Fi 6 (802.11 ax) at 2.4 GHz and 5 GHz, Bluetooth LE 5 |
| USB | USB Serial/JTAG of the chip |

The small heap (no PSRAM) is why a capture is **EAPOL-only** over the link: a full-rate capture fits
neither the RAM nor the 115200-baud link.

## Pins

| GPIO | Use |
|------|-----|
| 24 | Inter-board link **TX** → S3 RX (UART1, 115200, slave) |
| 23 | Inter-board link **RX** ← S3 TX |
| 6, 7, 2, 10 | FSPI for the C5's own modules — CLK 6, MOSI 7, MISO 2, CS 10 (**planned**, W5500 / CC1101 / LoRa) |

Common ground with the S3. The link is the only wire the C5 needs for the Wi-Fi tools; the FSPI pins
are set when a module is wired.

## Boards

| Board | Pins | Use |
|-------|------|-----|
| ESP32-C5 "mini" boards | Few | The link and the radio, no extra modules |
| ESP32-C5-DevKitC-1 / WROOM-1 | Many | The link plus the FSPI modules (W5500, CC1101, LoRa) |

## Build and flash

```sh
pio run -e esp32c5 -t upload
pio device monitor
```

The environment uses [`partitions/mantis_c5.csv`](../../partitions/mantis_c5.csv), a **single-app**
table (2.5 MB app, 1.375 MB LittleFS, no OTA) because the C5 image is larger; it is sized for the
4 MB boards and the same image runs on 8 or 16 MB.

The console runs on the USB of the chip (`ARDUINO_USB_CDC_ON_BOOT=1`). Boards that have a USB to
serial chip (CH340, CP2102) and wire the console to it need `-DARDUINO_USB_CDC_ON_BOOT=0` in
`boards/esp32c5.ini`.

## Check

`info` must show `ESP32-C5` and list `Wi-Fi 5 GHz` among the radios.
