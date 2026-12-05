# Changes

The version is in the [VERSION](VERSION) file and follows [semantic versioning](https://semver.org/):
`MAJOR.MINOR.PATCH`. Before 1.0.0, a minor release may change commands and settings.

## 0.1.0 - unreleased

First steps: the core of the firmware, ready to receive the tools.

- Board profiles and hardware abstraction layer: ESP32-S3 Nano N16R8 (reference board) and
  ESP32-C5 (builds; pin map to be completed on the bench).
- Serial console over USB: line editing, quoted arguments, `help`, `version`, `tools`, `log`,
  `reboot`.
- Tool `sysinfo`: commands `info` and `board`.
- Partition tables for 16 MB and 4 MB of flash, with two slots for over-the-air updates.
- Version stamped at build time from `VERSION` and the git commit.
- Host unit tests of the console code (`pio test -e native`).
- Logo, black and white, as SVG.
- Display: 2.8" SPI module, ILI9341 240 × 320, with XPT2046 touch and backlight control,
  through LovyanGFX; frame buffer in PSRAM. Touch calibration and brightness saved across
  restarts.
- User interface: splash screen (name, logo, "by SmartiLab"), status bar with SD card and
  battery, menu of the tools, screens System info, SD card, Touch calibration.
- SD card on its own SPI bus: tool `storage`, command `sd`; `sd probe` checks its wiring.
- Console commands `screenshot`, `tap`, `splash`, `bright`, `touchcal`; `tools/screenshot.py`
  saves the display as a PNG.
- Display checks from the console, command `lcd`: settings, colour test, status of the panel,
  search for swapped or unconnected wires, SPI clock saved across restarts.
- Touch: a light press no longer counts as several taps.
- Brand font Audiowide (SIL Open Font License 1.1) for names and titles; README banner in a
  dark and a light version. Generators in `tools/assets/`.
- Fixed: the console no longer drops the first character of each command in its echo.
