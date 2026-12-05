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
| `buttons` | UP, DOWN, OK pins; `activeLow` when the button connects the pin to GND |
| `battery` | Analog pin of the battery voltage, and the ratio of the resistor divider |
| `reserved` | Pins that must never be wired: flash, PSRAM, USB |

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
| `CapStatusLed`, `CapButtons`, `CapBattery` | Set by `hal::begin()` when the profile assigns their pins |
| `CapDisplay`, `CapTouch`, `CapSdCard`, `CapRtc`, `CapNrf24` | Set when those parts are supported (next steps) |

Tools state the capabilities they need (`Tool::requiredCaps()`); `hal::has(mask)` tells whether
the board has all of them. The console command `board` lists them.

## Functions

| Function | Returns |
|----------|---------|
| `hal::begin()` | Sets up the pins, detects the PSRAM. Called once at start |
| `hal::board()` | The profile of this build |
| `hal::caps()`, `hal::has(mask)` | Capabilities |
| `hal::isReserved(pin)` | True for flash, PSRAM and USB pins |
| `hal::systemInfo()` | Chip model and revision, cores, clock, flash, PSRAM, heap, MAC, reset reason, ESP-IDF version, uptime |
| `hal::setLed(on)` | Drives the status LED, if any |
| `hal::restart()` | Restarts the chip |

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
