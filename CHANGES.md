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
