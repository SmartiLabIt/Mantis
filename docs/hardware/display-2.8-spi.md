[Home](../../README.md) · [Documentation](../README.md)

# 2.8" SPI display with touch and SD slot

The display of the reference build: a 2.8 inch, 240 × 320 colour TFT module, sold as
"2.8 TFT SPI 240x320 V1.2". One module carries three parts:

| Part | Chip | Connection |
|------|------|------------|
| Display | ILI9341 | SPI, 14-pin header |
| Touch screen (resistive, use the stylus) | XPT2046 | SPI, same header, `T_` pins |
| Micro SD slot | - | SPI, separate 4-pin header (`SD_`) |

## Wiring to the ESP32-S3 Nano

Display and touch share one SPI bus; the SD card has a bus of its own, so that the display and
the card never wait for each other.

On the bench, use short female jumpers (10–15 cm) pushed **directly on the pins of the module**. A
module plugged into a breadboard, or wires going through several breadboard rows, can lose contact
on one pin: the screen then stays white while the touch and the SD card work. This happened on the
first prototype, and wiring the module directly fixed it.

In the final build `T_CLK`, `T_DIN` and `T_DO` are bridged to `SCK`, `SDI` and `SDO` on the header, and one
wire from each pair goes to the S3. All three wires are needed: the touch answers on the GPIO 13 one. Keep the
wires short, with a ground between the fast ones; if the picture shows lines or wrong colours,
`lcd clock 27`. `VCC` comes from the 5V-S3 line. See the
[wiring map](wiring.md#display-28-ili9341--touch-xpt2046).

### 14-pin header (display and touch)

| Module pin | ESP32-S3 Nano | Note |
|------------|---------------|------|
| `VCC` | `5V` | The module has its own 3.3 V regulator |
| `GND` | `GND` | |
| `CS` | GPIO 10 | Display chip select |
| `RESET` | GPIO 21 | |
| `DC` | GPIO 14 | Data / command |
| `SDI(MOSI)` | GPIO 11 | Shared with `T_DIN` |
| `SCK` | GPIO 12 | Shared with `T_CLK` |
| `LED` | GPIO 48 | Backlight; brightness set by PWM |
| `SDO(MISO)` | GPIO 13 | Same wire as `T_DO`. Lets the console read the panel (`lcd id`, `lcd probe`) |
| `T_CLK` | GPIO 12 | Same wire as `SCK` |
| `T_CS` | GPIO 15 | Touch chip select |
| `T_DIN` | GPIO 11 | Same wire as `SDI(MOSI)` |
| `T_DO` | GPIO 13 | Touch data out (MISO of the bus). Needed: without it the touch does not answer |
| `T_IRQ` | — | Not wired: the firmware reads the touch over SPI. On the reference build GPIO 16 is the joystick's RIGHT |

### 4-pin header (SD card)

| Module pin | ESP32-S3 Nano |
|------------|---------------|
| `SD_CS` | GPIO 17 |
| `SD_MOSI` | GPIO 6 |
| `SD_MISO` | GPIO 5 |
| `SD_SCK` | GPIO 7 |

The SD slot takes its power from the 14-pin header (`VCC`, `GND`).

```
 ESP32-S3 Nano                         2.8" module
 ─────────────                         ───────────
 5V  ───────────────────────────────── VCC
 GND ───────────────────────────────── GND
 GPIO 10 ───────────────────────────── CS
 GPIO 21 ───────────────────────────── RESET
 GPIO 14 ───────────────────────────── DC
 GPIO 11 ────────────────────────┬──── SDI(MOSI)
                                 └──── T_DIN
 GPIO 12 ────────────────────────┬──── SCK
                                 └──── T_CLK
 GPIO 48 ───────────────────────────── LED
 GPIO 13 ────────────────────────┬──── T_DO
                                 └──── SDO(MISO)
 GPIO 15 ───────────────────────────── T_CS
                                       T_IRQ       (not wired)
 GPIO 17 ───────────────────────────── SD_CS
 GPIO 6  ───────────────────────────── SD_MOSI
 GPIO 5  ───────────────────────────── SD_MISO
 GPIO 7  ───────────────────────────── SD_SCK
```

## Power

`VCC` at 5 V goes through the regulator of the module (U1); the logic of all the pins is 3.3 V,
the level of the ESP32: no level converter is needed. The pad `J1` on the back bypasses the
regulator, for a 3.3 V supply on `VCC`: leave it open when `VCC` is 5 V.

The backlight takes about 50–80 mA at full brightness. Lower it with the console command
`bright 40` to save battery.

## First start

1. Wire as above, with the board unplugged.
2. Connect the USB cable. On the **first start** — and after anything that clears the saved settings,
   such as a full-image reflash — the device opens **Touch calibration** on its own, before the menu:
   touch the tip of each arrow with the stylus. The result is saved and kept across restarts and
   firmware updates, so it is asked only once. The splash screen and the menu follow.
3. To calibrate again later, open **Touch calibration** from Modules → Display, or run the console
   command `touchcal`.

If the screen stays white, do not tap it to see whether it reacts: see the troubleshooting below.

## Troubleshooting

A white screen with the backlight on means that the panel never received its start commands.
The backlight only needs `VCC`, `GND` and `LED`, so it lights up even when the data wires are
wrong.

| Symptom | Likely cause |
|---------|--------------|
| White screen | A data wire with no contact: `CS` (10), `DC` (14), `RESET` (21), `SCK` (12), `SDI` (11). Wire the module directly, with short jumpers; then use `lcd probe` |
| The backlight flickers when you press the screen | A pin of the module makes poor contact: pressing moves it. Wire the module directly |
| Picture with stripes or noise, worse with long wires | SPI clock too fast for the wiring: `lcd clock 20`, `reboot`, and try again |
| Black screen, board answers on the console | Backlight: check `LED` (48); try `bright 100` |
| The console stops answering after the screen was touched | The touches opened **Touch calibration**, which waits for four touches. Restart the board |
| Touch does nothing | Check `T_CS` (15), `T_DO` (13), `T_DIN` (11), `T_CLK` (12); then calibrate |
| Touch works but taps land in the wrong place | Calibrate again: menu **Touch calibration** or `touchcal`. A calibration made while the screen was white is wrong |
| "No card" with a card inserted | Push the card in until it clicks; check the four `SD_` wires (`sd probe`); the card must be FAT32 or exFAT; then `sd mount` |
| Colours wrong (`lcd test` shows a word on the wrong colour) | A module with a different controller variant: report it with a photo of the back |

### Checks from the console

The command `lcd` checks the display without looking at it; `sd probe` does the same for the
card. `lcd id` and `lcd probe` need the `SDO(MISO)` wire.

| Command | What it tells |
|---------|---------------|
| `lcd` | Panel, SPI clock, pins, backlight, touch: calibrated or not, touches since the start and where the last one landed |
| `lcd id` | Reads the status of the panel. An answer (for example `84530400`: booster on, awake, display on, 16-bit colours) means that the panel receives the commands. All zeros or all ones: no answer |
| `lcd probe` | Drives the pins by hand and tries every order of `CS`, `DC`, `RESET`, and `SCK`/`SDI` swapped; marks the order the panel answers to. Finds two swapped wires; if no order answers, a wire has no contact. Stops the display: `reboot` afterwards |
| `lcd test` | Red, green, blue, white, black, then three bars each labelled with its colour, until the screen is touched: shows wrong colours or a dead area |
| `lcd clock <MHz>` | SPI clock of the display, saved, from the next start; `lcd clock 0` goes back to the 40 MHz of the profile |
| `sd probe` | Tries the four `SD_` pins in every order and tells which one reaches the card |

A working panel, wired as above, answers `lcd probe` like this:

```
  SCK 12 MOSI 11  CS 10 DC 14 RESET 21   0Ah 08FF -> 9CFF   <-- the panel answers
  SCK 12 MOSI 11  CS 10 DC 21 RESET 14   0Ah FFFF -> FFFF
  ...
The marked line is how the panel is wired.
```

## Software

| | |
|---|---|
| Profile | `display`, `touch` and `sd` in [`src/hal/boards/esp32s3_nano.h`](../../src/hal/boards/esp32s3_nano.h) |
| Driver | [`src/ui/display.cpp`](../../src/ui/display.cpp), with the [LovyanGFX](https://github.com/lovyan03/LovyanGFX) library |
| SD card | [`src/drivers/sdcard.cpp`](../../src/drivers/sdcard.cpp); tools: [storage](../tools/storage.md), and [webshare](../tools/webshare.md) to read the card over Wi-Fi |
| User interface | [docs/ui.md](../ui.md) |
