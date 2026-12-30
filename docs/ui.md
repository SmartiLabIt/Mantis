[Home](../README.md) · [Documentation](README.md)

# User interface

On boards with a display, Mantis shows a splash screen at start, then a menu of the tools. Every
screen has the same status bar at the top. The interface is built for a 240 × 320 portrait
display and the stylus of a resistive touch screen; a navigation joystick is optional and drives
the same actions without touch (see [Navigation keys](#navigation-keys-joystick)). The device is
meant to be used on its own in the field - every feature works from touch (and the joystick); the
console is for development only.

<p align="center">
  <img src="images/ui-splash.png" alt="Splash screen" width="200">
  <img src="images/ui-menu.png" alt="Main menu" width="200">
  <img src="images/ui-sysinfo.png" alt="System information" width="200">
  <img src="images/ui-sd.png" alt="SD card" width="200">
  <img src="images/ui-clock.png" alt="Clock" width="200">
  <img src="images/ui-monitor.png" alt="Packet monitor" width="200">
</p>

## Using it

The menu has up to three levels:

1. **Interface** — Wi-Fi, Bluetooth, Ethernet, Modules, Utilities, System, Power — each with an icon
   and the number of tools it holds.
2. **Function** — inside an interface, e.g. *Scan* (reconnaissance), *Attack*, *Defense* under Wi-Fi,
   or *Sub-GHz* and *Display* under Modules.
3. **Tool**.

An interface with a single function skips the function level and shows its tools directly. A function
with a **single tool** opens that tool directly too, so System lists System info, Diagnostics, Updates and
I2C bus as one-tap entries. The deauth tool is Wi-Fi → Attack → Deauth and the threat dashboard is Wi-Fi →
Defense → Threats. **Modules** gathers the add-on radios and the device settings: GPS, nRF24 (Scan +
Mousejack), NFC, Infrared, Sub-GHz (Read / Replay, Frequency scan, Saved signals), LoRa (Monitor,
Sniffer, Scanner, Waterfall, Logger, Messaging, Range test, Beacon, Meshtastic, MeshCore, Reticulum), and the Storage (SD card), Battery, Display (with
touch calibration) and Clock pages. The Ethernet tools
run on the C5, where the W5500 is, and the S3 shows them. The SD card can also be
served over Wi-Fi: Utilities → Web Browser (or the SD card screen's **Share** button) opens a local
access point and a web file browser, to download or manage the card from a phone or PC — see
[webshare](tools/webshare.md). System → Updates installs the version released on smartilab.it on both
boards, fetched by the C5 over its Wi-Fi (2.4 or 5 GHz) or its cable — see [update](tools/update.md).

- **Open**: tap an interface, then a function, then a tool.
- **Back**: the back button at the top left - the arrow and the name, in one outline like the other
  buttons - goes up one level. In a screen with its own sub-views (a
  submenu, the on-screen keyboard, a picker) it steps back through those first, one at a time, and
  leaves the screen only from the top — so Back always means "one step back", never a jump to the menu.
  The bottom line says which: "back" inside a sub-view, "return to menu" at the top of a screen.
- **More than fits**: the bottom line shows the page and two arrows when a level has more entries
  than one screen.
- The **splash screen** lasts 2.5 seconds; a tap skips it.

Each screen states its interface (`group()`), its function (`section()`) and an icon (`icon()`).

Every screen uses one row format: a dim label on the left, the value aligned to the right, cut
with "..." only if it is too long.

## Status bar

| Where | What |
|-------|------|
| Left | At the top of the menu: logo and name. Below it and in a tool: the back button, the arrow and the name of the level or the tool in one outline, like the other buttons; a tap anywhere on it goes back. Every name is in the small font, the same on every page; the icons on the right come and go, so a name that does not fit the room they leave is cut with "..." — it never runs under the icons |
| Right | Time ([clock](tools/clock.md)); a blue **SD-card** icon when a card is mounted; a **GPS** ring (grey = no data, orange = searching, green = fix, with the satellite count); an **S3↔C5 link** arrow (green = up, red = down); the **active tool** (a Wi-Fi icon while a Wi-Fi tool's screen is open, a monitor icon while the nRF24 scan runs or a Sub-GHz tool is open); a **Web Browser** access-point icon while the SD-over-Wi-Fi share is up; a **wired-LAN** icon while the W5500 Ethernet link is up; the **battery** level, coloured by charge ([power](tools/power.md)) |

The bar is refreshed once a second.

## List screens

The scanners show long lists with the same layout: a header line with the state and the count,
six rows per page, and four buttons at the bottom.

| Button | Action |
|--------|--------|
| ▲ ▼ | Previous or next page; dimmed when there is none. A bar on the right shows where you are |
| Pause / Scan | Stops or restarts the tool, keeping what it found |
| Save | Saves the list on the SD card; the file name appears in the header |

Tap a row for its details, tap again to go back to the list. Opening a scanner starts it, going
back to the menu stops it. The layout is in [`src/ui/list.h`](../src/ui/list.h).

## Look

| | |
|---|---|
| Background | Black |
| Accent | `#BBFA15`, the green of the Mantis logo |
| Names and titles | The brand font, Audiowide (see below) |
| Text | FreeSans and the built-in fonts of LovyanGFX |

## The chat look

The messaging tools - LoRa Messaging, Meshtastic and MeshCore - share one chat look
([`src/ui/chat.h`](../src/ui/chat.h)). A conversation has a header (its name, and a line under it), the
messages as cards with the newest at the bottom, and a compose bar.

- A **card** has a round avatar with the sender's initials, in a colour of its own - the same name, the
  same colour - the name in that colour and the time on the first line, then the text, then the signal of
  a received message (bars and dBm) or the state of one of yours (sending, sent, repeated, delivered...).
  Yours sit on the other side, avatar on the right, on a lighter card.
- The **compose bar** is a rounded field with a send button: a tap opens the keyboard, and the message
  goes when you press OK.
- The arrows at the top scroll back through the older messages.
- Meshtastic and MeshCore list the **conversations** too - the channels and the direct messages - one row
  each: avatar (`#` for a channel), name, the last message, its time, and a badge with how many are new.

## How it works

| File | Role |
|------|------|
| [`src/ui/display.cpp`](../src/ui/display.cpp) | Starts the display, touch and backlight from the board profile; frame buffer in PSRAM; touch calibration; screenshots |
| [`src/ui/ui.cpp`](../src/ui/ui.cpp) | Splash screen, status bar, menu, navigation, console commands |
| [`src/ui/screen.h`](../src/ui/screen.h) | The `Screen` class a tool's screen derives from |
| [`src/ui/list.h`](../src/ui/list.h), [`src/ui/draw.h`](../src/ui/draw.h) | Layout of the list screens; buttons, signal bars and other drawing helpers |
| [`src/ui/chat.h`](../src/ui/chat.h) | The chat look of the messaging tools: cards, conversation rows, compose bar |
| [`src/ui/screens/`](../src/ui/screens/) | One file per screen |
| [`src/ui/theme.h`](../src/ui/theme.h) | Colours, fonts, sizes |
| [`src/ui/assets/`](../src/ui/assets/) | Logo, names and heading font, generated by `tools/assets/make_assets.py` |

Everything is drawn into a frame buffer of 240 × 320 pixels in PSRAM (150 KB), then sent to the
display in one transfer: no flicker, and the console can return exactly what is on the screen.
On a board without PSRAM, the interface draws directly on the display.

Each screen names its category (`group()`) and an icon (`icon()`, drawn by `draw::icon`). A screen
only shows: the logic stays in the tool under `src/tools/`, which also works on boards without a
display. To add a screen:

```cpp
class WifiScreen : public Screen {
public:
    const char* title() const override { return "Wi-Fi"; }
    const char* subtitle() const override { return "Networks nearby, 2.4 GHz"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    uint16_t order() const override { return 100; }  // position in the menu
    void enter() override { wifiscan::start(); }     // the screen opens
    void leave() override { wifiscan::stop(); }      // back to the menu, or another screen opens
    void draw(Gfx& g, const Rect& area) override { /* draw the content area */ }
    bool update() override { return /* true to redraw */ false; }
    bool tap(int16_t x, int16_t y, const Rect& area) override { return false; }
};
MANTIS_SCREEN(WifiScreen)
```

`shortTitle()` can give a shorter name for the status bar, where the clock and the icons take
room ("System" for *System info*). A screen with sub-views returns `true` from `subView()` while one
is open, so the bottom line says "back" there. The real screen is
[`src/ui/screens/wifi_screen.cpp`](../src/ui/screens/wifi_screen.cpp).

The code of the interface is built only for the environments that define
`MANTIS_HAS_DISPLAY=1` and add the LovyanGFX library (see `boards/esp32s3_nano.ini`).

## Console commands

| Command | What it does |
|---------|--------------|
| `screenshot` | Sends the screen to the PC as text; `tools/screenshot.py` turns it into a PNG |
| `tap <x> <y>` | Simulates a tap at x, y (0,0 = top left): to test the interface from the PC |
| `btn <up\|down\|ok\|back\|right>` | Simulates a navigation-joystick press, to test button navigation before the keys are wired |
| `joy` | Shows for 15 s which joystick keys read pressed, with their pins: to check the wiring |
| `splash` | Shows the splash screen again for 5 seconds |
| `bright [0-100]` | Shows or sets the backlight, in %; kept across restarts |
| `touchcal` | Calibrates the touch screen |
| `lcd [test \| id \| probe \| clock <MHz>]` | Checks the display and its wiring: see [the display page](hardware/display-2.8-spi.md#checks-from-the-console) |

## Touch

The screen is polled every 15 ms. A tap is a press and a release less than 24 pixels apart; the
stylus counts as lifted only after 100 ms without contact, because a resistive screen pressed
lightly loses contact for a moment, and each of those moments would otherwise be one more tap.

## Navigation keys (joystick)

A board can wire a navigation joystick (Up, Down, OK, Back, and Right on a pin of its own if it has
one) in its board profile; `CapButtons` then turns on. In the menu, Up/Down move the highlight, OK
opens, Back steps out. Right does what OK does everywhere, except in the on-screen keyboard, where it
moves right. In a screen the keys go
to the screen first, through `Screen::buttons(fired)`: a screen that implements it is driven without
touch (the on-screen keyboard, the NFC write flow and the Sub-GHz capture screen do), and only if the screen does not use the
press does Back fall through to leaving the screen. Otherwise Up/Down move a focus ring over the
screen's buttons and OK presses the focused one; the back button of the status bar is part of the
round, after the last button - Down past the last button lands on it, OK there is the same as tapping
it (out of a sub-view first, then to the menu), Down again starts over at the first button - so the
way back is reachable from the joystick on every page. A screen shows a selection cursor (an accent
frame) only while `ui::navByButtons()` is true - the board has the keys, or `btn` is simulating them
- so a touch-only board stays visually touch-only. The keys are debounced and auto-repeat on Up/Down.

The footer of every page says what the keys do there, one arrow per key:

| Where | Footer |
|-------|--------|
| Menu, top level | `↑↓ move   → or OK open` |
| Menu, inside a section | `↑↓ move   ← back   → or OK open` |
| A page with buttons | `↑↓ move   ← back   → or OK use` |
| A page without buttons | `← back to the menu` (`← back` in a sub-view) |
| On-screen keyboard | `↑↓←→ move   OK type` |

On the reference build a 5-way joystick is wired to the S3: UP on GPIO 38, DOWN on 39, LEFT on 46,
the centre click (OK) on GPIO 0 and RIGHT on GPIO 16. These are the real directions: the names printed
on the module are different, because it is mounted rotated. LEFT is Back. See the
[wiring map](hardware/wiring.md#5-way-joystick).

## On-screen keyboard

[`src/ui/keyboard.h`](../src/ui/keyboard.h) is a reusable touch keyboard for typing on the device
itself, so a field feature never needs the console. A screen owns a `Keyboard`, opens it with a
prompt and an initial value, draws it in its content area and feeds it taps (and joystick moves);
`tap()` / `activate()` return `Done` when the user confirms and `Cancel` when they back out, and the
screen then reads `text()`. The layout is QWERTY, with the keys as big as the 240-pixel-wide resistive
screen allows: edge to edge, no side margins, 52-pixel rows. The shift arrow and `Del` sit around
`zxcvbnm`; `123` opens a page of digits and common symbols, and `#+=` there a second page with the rarer
ones; the bottom row has `123`, `_`, space, `-` and `OK`; a red `X` at the top cancels; a password shows
as stars.
Each key's touch area reaches into the gaps around it, so there is no dead space between keys. With the
joystick, Up and Down move to the key above or below, Left and Right move along the row (round from one
end to the other) and OK types; the `X` is above the top row, and OK on it cancels. The footer reads
"↑↓←→ move   OK type". Every screen with the keyboard passes its keys to `Keyboard::buttons()`, so they
all behave the same. It is used by the Updates screen (a Wi-Fi
password), by the NFC **Write → NDEF URL / text**, by the **Save**
on the IR and Sub-GHz screens (naming a signal), by the Mousejack keystroke-injection text, by the LoRa
Sniffer's **Rec** (naming a capture), by the GPS exclusion zones (naming a zone) and by LoRa Messaging
(writing a message, and the name, channel and key in its Setup).

## Screenshots

```sh
python tools/screenshot.py COM9 menu.png                      # what is on the screen now
python tools/screenshot.py COM9 info.png --tap 120 112        # tap, then capture
python tools/screenshot.py COM9 splash.png --command splash --scale 2
```

The images in this documentation are made this way. The script needs `pyserial` and `Pillow`
and works also before the display is wired, since it reads the frame buffer.

## Brand font

Names and titles use **Audiowide** by Astigmatic, released under the SIL Open Font License 1.1:
the font file and its license are in [`assets/fonts/`](../assets/fonts/). The firmware does not
contain the font file: `tools/assets/make_assets.py` renders the names as images and the titles
as a bitmap font. The license reserves the name "Audiowide" for the original font, so the
rendering is called "heading font" in the code.

The README banner (`assets/brand/`) is made by `tools/assets/make_banner.py` with the text as
vector paths, in a dark and a light version that GitHub picks from the reader's theme.

To change the logo, the names or the titles, edit the sources and run:

```sh
python tools/assets/make_assets.py      # needs Pillow
python tools/assets/make_banner.py      # needs fontTools
```
