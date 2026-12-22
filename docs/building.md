# Building and flashing

## What you need

- [PlatformIO](https://platformio.org/): the extension for Visual Studio Code, or PlatformIO Core
  on the command line (`pip install platformio`).
- A USB-C cable that carries data, not only power.
- For the host tests: a C++17 compiler on the PC (GCC or Clang; on Windows, MinGW-w64).

## A separate PlatformIO core

Mantis uses the [pioarduino](https://github.com/pioarduino/platform-espressif32) platform:
Arduino core 3.3 on ESP-IDF 5.5, needed for the ESP32-C5. pioarduino installs its own Python
packages, including its own fork of PlatformIO Core, into the Python environment of the
PlatformIO core it runs in. Inside the default core (`~/.platformio`) that can break other
projects that use the official `espressif32` platform.

For that reason `platformio.ini` sets:

```ini
[platformio]
core_dir = ~/.platformio-mantis
```

Mantis keeps its platform, toolchains and Python packages in `~/.platformio-mantis`, and leaves
`~/.platformio` untouched. The first build takes 10 to 15 minutes and fills that folder with
about 6.5 GB: the platform, the Xtensa (ESP32-S3) and RISC-V (ESP32-C5) toolchains, and the
precompiled Arduino libraries. Later builds reuse it and take less than a minute. To remove
everything Mantis installed, delete that folder.

## Environments

| Environment | Board | Notes |
|-------------|-------|-------|
| `esp32s3_nano` | ESP32-S3 Nano N16R8 | Default. 16 MB flash, octal PSRAM |
| `esp32c5` | ESP32-C5 boards | Wi-Fi radio of the two-board device. Single-app table `mantis_c5.csv` (no OTA yet; the C5 image is larger) |
| `native` | The PC | Host unit tests only |

## Build, flash, monitor

```sh
pio run -e esp32s3_nano                 # build
pio run -e esp32s3_nano -t upload       # build and flash
pio device monitor                      # console, 115200 baud (Ctrl+C to quit)
```

In VS Code: choose the environment in the status bar, then *Build*, *Upload*, *Monitor*.

The firmware ends up in `.pio/build/<environment>/firmware.bin`.

### The two-board device

Flash each board with its own environment and wire the UART link between them:

```sh
pio run -e esp32c5 -t upload --upload-port <C5 port>        # the Wi-Fi radio
pio run -e esp32s3_nano -t upload --upload-port <S3 port>   # the brain / link master
```

Link wiring: S3 TX GPIO 4 → C5 RX GPIO 23, S3 RX GPIO 2 ← C5 TX GPIO 24, S3 GPIO 9 → C5 EN (reset
and wake), with 1 kΩ in series on TX and RX and 330 Ω on EN, and a common ground (115200 baud, S3 master). See
[the dual-radio architecture](architecture-dual-radio.md) and the [wiring map](hardware/wiring.md).
Each board also runs on its own: a standalone S3 uses its own 2.4 GHz radio.

With the battery fitted and the shield on, you can plug a USB cable into either board to flash it:
one SS34 diode per board keeps the USB supply and the battery supply apart
([power](hardware/wiring.md#power)).

### If the upload does not start or the board looks dead after it

- **ESP32-S3 Nano:** after the upload, the reset made through the USB can leave the board in
  download mode, silent on the console. Press the RESET button, or unplug and plug the cable.
- **No serial port appears:** hold BOOT, press and release RESET, release BOOT. The board
  enters download mode and the port appears; upload again.
- **Port busy:** close the serial monitor (and any other program using the port) before the
  upload.

## Host tests

```sh
pio test -e native
```

They test the code in `lib/MantisCore` on the PC, without a board:

Thirty suites, one folder each in [`test/`](../test/):

| Area | What is tested |
|------|----------------|
| Core | command line, framing of the link between the boards, navigation keys |
| Detection | Wi-Fi attacks, rogue access points, Bluetooth spam and trackers, changes in the ARP table, and the normal traffic that must not raise an alert |
| Wi-Fi and Bluetooth | channels, signal, hidden networks, handshakes, beacons, services, known devices |
| Wired network | hosts, ports, switch neighbours, NetBIOS names |
| Modules | GPS sentences and positions, NFC, infrared, 2.4 GHz, sub-GHz |
| Utilities | two-factor codes, WiGLE export |

The attacks cannot be tried on the air without attacking a network, which Mantis never does:
`test_detect` simulates them frame by frame.

## Version

Change the release in the `VERSION` file and describe it in `CHANGES.md`. The build stamps the
version, the git commit and the date into the firmware: see
[architecture.md](architecture.md#versions). The console command `version` prints them.

## Partition tables

| Table | Flash | App slots | LittleFS | Used by |
|-------|-------|-----------|----------|---------|
| `partitions/mantis_16mb.csv` | 16 MB | 2 × 4 MB (OTA) | 7.9 MB | `esp32s3_nano` |
| `partitions/mantis_c5.csv` | 4 MB | 1 × 2.5 MB (no OTA) | 1.375 MB | `esp32c5` |

The S3 table starts `nvs` (20 KB, settings) at 0x9000, `otadata` (8 KB) at 0xE000, the first app
slot at 0x10000, with two app slots for over-the-air updates. The C5 table is **single-app**: its
Wi-Fi 6 / 5 GHz image is larger than the S3's, so it needs a bigger app slot than the shared OTA
scheme gives; OTA returns once a bigger flash is confirmed. Both end with a 64 KB core dump. Large
data (captures, logs) goes to the SD card, not to the flash.
