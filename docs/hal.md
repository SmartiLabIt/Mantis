[Home](../README.md) · [Documentation](README.md)

# Hardware abstraction layer

The HAL (`src/hal/`) is the only part of Mantis that knows which board it runs on. Everything
else asks the HAL what is available and where. This is what lets one source tree build for an
ESP32-S3 and an ESP32-C5, and lets new boards and new parts be added without touching the tools.

## Board profiles

A board profile is a constant `BoardDef` in `src/hal/boards/<id>.h`:

| Field | Meaning |
|-------|---------|
| `id` | Short name, the same as the PlatformIO environment: `esp32s3_nano` |
| `name` | Shown to the user: `ESP32-S3 Nano (N16R8)` |
| `chip` | `Chip::Esp32S3` or `Chip::Esp32C5` |
| `caps` | Capabilities of the board (below) |
| `led` | Status LED pin and polarity |
| `i2c` | SDA and SCL, for the real-time clock, the EEPROM and the sensors |
| `buttons` | UP, DOWN, OK, BACK pins; `activeLow` when the button connects the pin to GND; RIGHT when it has a pin of its own (`kNoPin` when it shares OK's) |
| `battery` | Analog pin of the battery voltage, the ratio of the resistor divider, and the cells in series |
| `display` | Panel type and size, its SPI bus (controller and pins), CS, DC, RESET, backlight, clock |
| `touch` | Touch controller on the display bus: CS and IRQ pins, clock |
| `sd` | SD card: its SPI bus, CS, clock |
| `ethernet` | Wired Ethernet (W5500): PHY type, its SPI bus, CS, INT, RST, clock |
| `gps` | GPS on a UART: RX, TX, baud |
| `nrf24` | nRF24L01+ radio: its SPI bus, CE, CSN, IRQ |
| `nfc` | PN532 NFC reader on the I2C bus: IRQ and RST (RSTPDN) pins |
| `ir` | Infrared: receiver (RX) and LED (TX) pins |
| `link` | Inter-board UART link to the other board: TX, RX, baud, `master`, UART number. This is how the S3 drives the C5's radio (`CapLink`) |
| `wifi` | Limits of the Wi-Fi radio: `maxTxPower` caps the transmit power, in steps of 0.25 dBm (68 = 17 dBm); 0 keeps the chip default of 20 dBm |
| `reserved` | Pins that must never be wired: flash, PSRAM, USB |

An SPI bus names its controller: `Primary` or `Secondary`. The ESP32-S3 has two general-purpose
controllers, so the display and the SD card each have their own; the ESP32-C5 has one, shared.

A pin that is not wired is `kNoPin` (-1). Each external part is added to the profile when it has
been wired and tested on the bench: until then its capability stays off and the tools that need
it are not started.

The profile is chosen at build time by the environment: `boards/esp32s3_nano.ini` defines
`MANTIS_BOARD_ESP32S3_NANO`, and `src/hal/hal.cpp` includes the matching header. A
`static_assert` stops the build if the profile is for a different chip than the environment.

## Capabilities

| Capability | Source |
|------------|--------|
| `CapWifi24`, `CapWifi5`, `CapBle` | The chip (5 GHz only on the ESP32-C5) |
| `CapUsbNative` | The console runs on the USB of the chip |
| `CapExtAntenna` | The board has an antenna connector |
| `CapPsram` | Found at run time: set only if the PSRAM answers |
| `CapStatusLed`, `CapButtons`, `CapBattery`, `CapSdCard`, `CapI2c`, `CapEthernet`, `CapGps`, `CapNrf24`, `CapInfrared`, `CapLink` | Set by `hal::begin()` when the profile assigns their pins |
| `CapDisplay`, `CapTouch` | Set when the profile has a panel (and a touch controller) and the firmware is built with the display code (`MANTIS_HAS_DISPLAY=1`) |
| `CapRtc` | Found at run time: set when a DS3231 answers on the I2C bus at start |
| `CapNfc` | Found at run time: set when a PN532 answers on the I2C bus at start, after a pulse on its RST pin |

Tools state the capabilities they need (`Tool::requiredCaps()`); `hal::has(mask)` tells whether
the board has all of them. The console command `board` lists them.

## Functions

| Function | Returns |
|----------|---------|
| `hal::begin()` | Sets up the pins, starts the I2C bus, detects the PSRAM, the real-time clock and the NFC reader. Called once at start |
| `hal::board()` | The profile of this build |
| `hal::caps()`, `hal::has(mask)` | Capabilities |
| `hal::isReserved(pin)` | True for flash, PSRAM and USB pins |
| `hal::systemInfo()` | Chip model and revision, cores, clock, flash, PSRAM, heap, MAC, reset reason, ESP-IDF version, uptime |
| `hal::setLed(on)` | Drives the status LED, if any |
| `hal::restart()` | Restarts the chip, the console's output sent first. On the S3 (console on the chip's own USB) every restart takes the USB off the bus for a moment, as the reset button does, so the PC opens a new session: a shutdown handler registered by `hal::begin()` |

## Adding a board

1. **Profile.** Copy the closest file in `src/hal/boards/` to `src/hal/boards/<id>.h`, rename
   the constant, set `id`, `name`, `chip`, `caps` and the reserved pins from the datasheet of
   the module. Leave the external parts at `kNoPin`.
2. **Selection.** In `src/hal/hal.cpp`, add an `#elif defined(MANTIS_BOARD_<ID>)` branch that
   includes the profile.
3. **Environment.** Add `boards/<id>.ini` with `[env:<id>]`, extending `mantis`: the PlatformIO
   board, flash size, partition table, PSRAM type, `-DMANTIS_BOARD_<ID>`, the USB console flags.
4. **New chip?** If the chip is not yet supported, add it to `Chip`, to `chipName()` and to the
   target check in `hal.cpp`.
5. **Test.** `pio run -e <id> -t upload`, then `info` and `board` in the console.
6. **Document.** Add `docs/boards/<id>.md` and a line to the tables in `README.md` and
   `docs/README.md`.
