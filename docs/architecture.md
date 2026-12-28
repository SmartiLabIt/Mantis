[Home](../README.md) · [Documentation](README.md)

# Architecture

Mantis is a PlatformIO project on the Arduino framework (Arduino core 3.3 on ESP-IDF 5.5).
The firmware is split into layers; each layer only uses the ones below it.

The same firmware runs on **two boards**: the ESP32-S3 (the brain, and the link master) and the
ESP32-C5 (the Wi-Fi radio, the link slave). They are joined by a UART link — the `link` tool
(`src/tools/link/`) — over which the S3 drives the C5's radio and reads back its results. A
standalone S3 uses its own 2.4 GHz radio. See [the dual-radio architecture](architecture-dual-radio.md).
The layers below describe one board's firmware; both boards build from this same tree.

```
 ┌──────────────────────────────┬────────────────────────────────┐
 │ ui           src/ui/         │ tools        src/tools/<id>/    │
 │ splash, status bar, menu,    │ wifiscan, blescan, monitor,     │
 │ screens (only with a display)│ storage, sysinfo, clock, power, │
 │                              │ i2c                             │
 ├──────────────────────────────┴────────────────────────────────┤
 │ core    src/core/    app, console, tool registry, log, clock,   │
 │                      files on the SD card, Wi-Fi radio owner    │
 ├──────────────────────────────┬────────────────────────────────┤
 │ hal + drivers                │ MantisCore   lib/MantisCore/    │
 │ src/hal/  src/drivers/       │ pure C++, tested on the PC:     │
 │ board profiles, SD card,     │ command line, attack detection  │
 │ I2C, RTC, battery            │                                 │
 ├──────────────────────────────┴────────────────────────────────┤
│ Arduino core 3.3 / ESP-IDF 5.5, LovyanGFX, Crypto (Ed25519)     │
 └───────────────────────────────────────────────────────────────┘
```

## Folders

| Folder | Content |
|--------|---------|
| `src/main.cpp` | `setup()` and `loop()`: they only call `mantis::app` |
| `src/core/` | Start-up, main loop, serial console, tool registry, log, date and time, file names on the SD card, who uses the Wi-Fi radio |
| `src/hal/` | Hardware abstraction layer and board profiles (`src/hal/boards/`) |
| `src/drivers/` | Drivers of external parts: SD card, I2C bus, DS3231 real-time clock, battery, PN532 NFC reader, nRF24 radio |
| `src/tools/` | One folder per tool |
| `src/ui/` | User interface on the display: see [ui.md](ui.md) |
| `lib/MantisCore/` | Code with no Arduino dependency, shared by the firmware and the host tests: command line, attack detection, the board-link framing, and the parsers and decoders of the tools (NMEA, ARP, LLDP, NetBIOS, NFC, EAPOL, infrared, sub-GHz and others) |
| `test/` | Host unit tests (`pio test -e native`) |
| `boards/` | One PlatformIO environment per board profile |
| `partitions/` | Flash partition tables |
| `tools/pio/` | Scripts run by PlatformIO during the build |
| `tools/assets/` | Generate the firmware graphics and the README banner from `assets/` |
| `tools/screenshot.py` | Saves the display as a PNG through the console |
| `tools/settime.py` | Sets the clock of Mantis to the time of the PC |
| `tools/sdget.py` | Copies a file from the SD card of Mantis to the PC |
| `docs/` | This documentation |
| `assets/` | Logo, brand font and banner |

## Start-up

`mantis::app::begin()` runs once:

1. Opens the serial port at 115200 baud (with a 2 KB receive buffer, room for what the computer
   writes at once between two passes of the loop) and waits up to 1.5 s for the PC to open it, so that
   the first lines are not lost on boards whose console is the USB of the chip.
2. Prints the banner: version, board, a reminder about responsible use.
3. `hal::begin()`: reads the board profile, sets up its pins, starts the I2C bus, checks the
   PSRAM and the real-time clock, and builds the set of capabilities.
4. `clock::begin()`: loads the time zone and takes the time from the real-time clock, if any.
5. `ui::begin()`, on boards with a display: starts the display and shows the splash screen
   while the rest starts.
6. `console::begin()`: adds the built-in commands.
7. `tools::beginAll()`: begins every tool whose required capabilities the board has; each tool
   adds its commands (the storage tool mounts the SD card). Tools that cannot run are listed in
   the log with what they miss.
8. `ui::addCommands()`: the console commands of the display.
9. Prints the prompt `mantis>`.

`mantis::app::loop()` then runs continuously: it reads the console, gives each tool a turn
(`Tool::loop()`), runs the user interface (touch, refresh), blinks the status LED if there is
one, and yields for 1 ms so that the idle task of the system can run.

## Tools

A tool is a class derived from `mantis::Tool` (`src/core/tool.h`), in its own folder:

```cpp
class WifiScanTool : public Tool {
public:
    const char* id() const override { return "wifiscan"; }
    const char* title() const override { return "Wi-Fi scanner"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    void begin(CommandTable& commands) override { /* add the commands */ }
    void loop() override { /* never block */ }
};
MANTIS_TOOL(WifiScanTool)
```

`MANTIS_TOOL` registers the tool when the firmware starts; no list to edit elsewhere. The rules:

- **Ask the HAL, not the pins.** A tool never uses a pin number or a chip macro: it states its
  needs in `requiredCaps()` and reads pins from `hal::board()`.
- **Never block `loop()`.** Long work is split into steps or moved to a FreeRTOS task, so the
  console and the other tools stay responsive.
- **Big tables in PSRAM.** A table of results (networks, devices, nodes, messages) is declared as
  `PsramArray<T, N>` (or one object as `PsramBox<T>`, `src/core/psram.h`) instead of `T table[N]`, and
  touched in `begin()`: on the S3 it lives in PSRAM and the internal RAM stays free for the Wi-Fi, the
  Bluetooth, the network stack and the tasks. Not for data that the NVS (the flash) is written from, an
  interrupt handler or DMA touches. The tool registry holds up to 80 tools; a full one is reported at
  start.
- **One page of documentation per tool** in `docs/tools/`, with its commands.

## Console

The console (`src/core/console.cpp`) reads characters from the serial port into a
`LineReader`, echoes them, and when a line is complete passes it to a `CommandTable`, which
splits it into words and calls the command. Both classes are in `lib/MantisCore`, with no
Arduino code, and are tested on the PC. See [cli.md](cli.md).

A tool can take the port over (`console::setRawInput`): every byte then goes to the tool, and the
prompt, the echo, the command output and the log are silent until it gives the port back. The
Reticulum tool does this in RNode mode, where the port carries the RNode protocol for a computer
running Reticulum ([lora](tools/lora.md#reticulum)).

## Versions

The release is in the `VERSION` file. At every build `tools/pio/version.py` writes
`include/mantis_version.h` with:

| Macro | Example | Meaning |
|-------|---------|---------|
| `MANTIS_VERSION` | `0.1.0` | The release |
| `MANTIS_VERSION_FULL` | `0.1.0+1a2b3c4` | Plus the git commit; `-dirty` if there are uncommitted changes |
| `MANTIS_BUILD_DATE` | `2026-12-05` | Day of the build |

The header is generated, not stored in git.
