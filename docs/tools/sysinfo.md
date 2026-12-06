# sysinfo - System information

Shows what the device is made of and how it is doing: chip, memory, radios, board profile.
Runs on every board. Source: [`src/tools/sysinfo/sysinfo.cpp`](../../src/tools/sysinfo/sysinfo.cpp).

## Commands

### `info`

Chip, memory, radios, uptime and firmware.

| Line | Meaning |
|------|---------|
| Board | Name and id of the board profile |
| Chip | Model, silicon revision, cores, clock |
| Flash | Size of the flash memory |
| PSRAM | External RAM and how much is free; `none` if the board has none or it was not found |
| Heap | Free internal RAM now, and the lowest it has been since start: if the lowest gets close to zero, something uses too much memory |
| MAC | Wi-Fi address of the device |
| Radios | Wi-Fi bands and Bluetooth of this chip |
| Reset | Why the device last started: power on, software restart, crash, watchdog, brownout... |
| Uptime | Time since start: days, hours, minutes, seconds |
| Time | Local date and time, or *time not set* (see [clock](clock.md)) |
| Battery | Voltage and level, on boards with a battery input (see [power](power.md)) |
| Framework | ESP-IDF and Arduino core versions |
| Firmware | Mantis version, git commit and build date |

A reset caused by *crash*, *watchdog* or *brownout* is worth a look: brownout means the supply
voltage dropped, often a weak USB cable or a low battery.

### `board`

The board profile: its capabilities and the pins that must not be wired (flash, PSRAM, USB).
Use it before wiring a new part.
