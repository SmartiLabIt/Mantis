# Changes

The version is in the [VERSION](VERSION) file and follows [semantic versioning](https://semver.org/):
`MAJOR.MINOR.PATCH`. Before 1.0.0, a minor release may change commands and settings.

## 0.1.8 - 2026-12-30

- The offensive tools' capture limits, raised now that the C5 has its PSRAM: the handshake table (on the
  C5 too) holds 128 distinct (AP, client) handshakes instead of 32, and the S3 keeps all of them instead
  of the first 16. Evil twin keeps up to 48 findings (its access-point pool grew to 200 in 0.1.7). The
  tables are in PSRAM. The deauth and MITM tools target one network at a time and keep no table; the
  packet-capture ring on the C5 already uses the 512 KB PSRAM buffer since 0.1.7 (it keys off the PSRAM);
  Mousejack's 24-dongle table is bound by the link frame size, not the memory.

## 0.1.7 - 2026-12-30

- Update over the air: the C5 reaches smartilab.it for both boards, over its Wi-Fi (2.4 or 5 GHz) or its
  cable, and runs the TLS (its PSRAM holds the buffers); the S3 no longer goes on the internet for it. The
  S3 still checks the tickets and drives it all from its screen. The C5 downloads the S3's app into its
  PSRAM; the S3 takes it over the link with the speed raised to 2 Mbaud for it (921600 if that does not
  hold; both boards together, back to 115200 after, each on its own if the other falls silent), in bursts
  of pieces each with its CRC-32, a piece lost asked again. Then the C5 downloads its own app into its
  free slot while the S3 writes its own (the S3 asks for the outcome of the C5's download again
  afterwards, as a board writing its flash loses what arrives on its link). Both apps are written and
  checked before either is set to start, so a failure in the middle changes nothing. Measured with the
  Updates page open: Wi-Fi 2.4 GHz 74 s for both boards (it was about 6 minutes), Wi-Fi 5 GHz 79 s (the S3
  alone could not use it), cable 118 s.
- Update over the air: the two boards keep their new apps together (`mantis_otatrial.h`, tested on the
  PC). The C5 keeps its new app only when the S3, running its own new one with the C5 at the same
  version, tells it to; a new app that does not get there goes back, and takes the other board's back
  with it (over the link, or by restarting the C5 from its EN line), so the two boards do not stay on
  two versions. A C5 updated by an older S3 keeps its app as before.
- Updates: the list of networks comes from the C5 and shows both bands ("5 GHz" beside a network heard on
  5 GHz only); the test of a network runs on the C5. Over the cable the update takes the C5's wired link
  down again when it ends.
- Link: what arrives is read a block at a time instead of a byte at a time (two driver calls per byte),
  which held a burst of 3.4 KB at 921600 baud to 129 ms; now 34 ms. The receive interrupt comes when 32
  bytes wait in the chip's 128-byte FIFO instead of 120 (the core's default): 8 bytes of room were 87 us at
  921600 baud, and the S3 drawing its screen held the interrupt longer, so frames were lost. `link` shows
  the frames that did not check out and how often the link is read. `update linktest [KB] [baud]`
  measures the link at a speed: the C5 holds a test pattern, the S3 takes it as it takes its app and
  compares it byte by byte. On the device's wiring, with the Updates page open: 130 KB/s at 2 Mbaud with no
  frame lost in 11 MB, 183 KB/s at 3 Mbaud with none in 6 MB.
- Updates: while a job runs the page is redrawn four times a second, no longer at each 4 KB of progress
  (about 19 times a second during the transfer, which held up the link's receive interrupt).
- S3: every restart (the update and its rollback, Restart, `reboot`) lets the console's output out first
  and takes the USB off the bus for a moment, as the reset button does. The update restarted the S3 in the
  middle of an answer to the PC, and the S3's USB port then stopped answering on the PC until the reset
  button was pressed.
- C5 tools, with the PSRAM: the tables hold more. Wi-Fi networks 80 -> 200, stations 128 -> 256, probe
  requests 96 -> 192, wired hosts 64 -> 254, services 48 -> 128, ARP watch bindings 64 -> 254 (a whole /24
  for the last three), Sub-GHz capture 512 -> 2048 edges (a gate remote filled the 512: 510 edges). The
  tables and their sort orders are in PSRAM on both boards; the S3's copies of a capture too. The Wi-Fi
  list of the Updates page keeps the 24 strongest names, no longer the first 24 heard.
- The update's link frames (`mantis_otalink.h`) gain Caps, WifiCreds, Fetch, Get, Pull, Post, Leave,
  Commit, Keep, Revert, Speed, Pattern and Again (0x0B-0x17) and CapsInfo, FetchProgress, PullData
  (0x87-0x89); the frozen ones stay as they are, so an S3 older than 0.1.7 still updates this C5 the old
  way. `link::Parser` counts the frames it drops.
- C5: its 8 MB of PSRAM (inside the ESP32-C5HR8 of the Waveshare board) is in use. The build adds
  `-DBOARD_HAS_PSRAM`: the board definition is a "no PSRAM" one, and without it the Arduino core #undefs
  CONFIG_SPIRAM in esp32-hal-psram.h and leaves out its PSRAM start, so the PSRAM was never started. Free
  internal heap at rest went from about 52 KB to about 130 KB. With the Ethernet up the C5's Wi-Fi could
  not start (esp_wifi_init: ESP_ERR_NO_MEM, 0 networks found), nor after the Ethernet went down until a
  restart; it now finds them with the Ethernet up, after the scans and the services, and after it goes
  down. The PSRAM came up on each of nine restarts (EN, software, wake from deep sleep).
- Ethernet: the C5's shared SPI bus (W5500, nRF24, CC1101, SX1262) drives its clock, data-out and
  chip-select pads at a lower strength (`BusPadsDef` in the board profile, `hal::busPads`). At the chip
  default the W5500 read about 2 % of its registers wrong on the device's wiring (313-316 right of 320,
  every time; 640 of 640 at the lower drive), so received frames were dropped: no DHCP address, the
  router missing from the hosts, no open ports. Now the link gets an address at 100 Mbps, the sweep finds
  the router, and its open ports show.
- The wired jobs on the C5 (bringing the link up, the host sweep, the port scan, the services, starting
  the LLDP and ARP watches) no longer block its link loop, which made the S3 see the link to the C5 go
  down during a scan. Each job brings the link up by itself and waits for a DHCP address, then ends with
  a new link frame, `EthJob` (0x65), that says how it went. When a job cannot run the S3 says why (no
  cable, no DHCP address, the W5500 not answering): before, the C5 sent its previous table, so an old
  list or "0 open ports" showed. A radio tool left running in the background (the LoRa Beacon, for
  one) takes the shared bus back: the wired tool now says so ("a radio tool has the shared bus").
- Hosts: the ARP sweep asks every address twice, so a reply lost the first time is asked for again.
- Neighbor and ARP watch bring the link up themselves; when the C5 cannot start them, the screen says
  why instead of staying on "Listening". The Ethernet state on the S3 (the screen, the status bar)
  follows the C5's also when a wired tool brought the link up.
- Hosts, Port scan and ARP watch: a long IP ran into the MAC beside it; the MAC is on the line below.
  The help texts no longer ask to unmount the SD card or to bring the link up first.

## 0.1.6 - 2026-12-30

- Network: with more open ports than the page holds, the line that said how many were left ran under Rescan
  and sent to the console for them. All the ports are shown on the screen, in pages (More).

## 0.1.5 - 2026-12-29

- News of a version: a line longer than 159 characters lost its end, and a long text ran under the Back
  button. The text is shown whole, in pages (More); past the 479 characters the device keeps, it ends with
  "...".

## 0.1.4 - 2026-12-29

- Updates: the two boards update together or not at all. The C5 must answer on the link before smartilab.it
  is asked; without it nothing is offered or installed. A device being built, with the C5 not wired yet, was
  offered the new version and installed it on the S3 alone, leaving the two boards on different versions. The
  same held for a check that went through for the S3 and failed for the C5.
- The check at start waits for the C5 on the link, over Wi-Fi and over the cable. With the cable it was
  skipped if the C5 was not on the link yet as the menu came up.
- An install asks the C5 again before the download, instead of finding out after it.
- When only the C5 is behind, the question at start and the Updates page show the C5's version as the current
  one. They showed the S3's, the same number as the new version.
- Diagnostics: the dot of a row that reads DOWN was drawn over the D; the dots are further left, in one
  column.

## 0.1.3 - 2026-12-25

- Joystick: RIGHT has a pin of its own, GPIO 16 on the S3 (module pin UP); the centre click (OK) stays on
  GPIO 0. They used to be joined on GPIO 0, so RIGHT could not be told from OK and in the on-screen
  keyboard it typed the key instead of moving. GPIO 16 was the touch T_IRQ, which the firmware never read
  (the touch is read over SPI): its wire comes off. Board profiles: `ButtonPins.right`, `hal::BtnRight`.
- RIGHT still opens and confirms like OK everywhere; in the on-screen keyboard Left and Right move along
  the row, round from one end to the other.
- The footer legend has one arrow per key, from the small font (code page 437): "↑↓ move   ← back
  → or OK open" in the menu, "→ or OK use" on a page with buttons, "↑↓←→ move   OK type" in the keyboard.
  It used to read "Right/OK", one key.
- Every screen with the keyboard goes through `Keyboard::buttons()`, so they all behave the same. The
  Infrared Save and the Mousejack keystrokes were not driven by the joystick at all; the GPS exclusion
  zones closed the keyboard on Left; the NFC X went to the write menu also from the hex editor.
- Console: `btn right`; `joy` shows the five keys from the board profile's pins (it read fixed pins).
  `lcd` no longer shows a touch IRQ pin.
- Diagnostics checks each part instead of reading the board profile. S3: the touch controller (an
  XPT2046 read), the SD card (a sector read), the I2C bus (SDA and SCL idle high), the NFC (the PN532 at
  0x24), the infrared receiver (its pull-up on the RX pin), Wi-Fi and Bluetooth (the driver and the
  controller start). C5: the nRF24, CC1101, SX1262 and W5500 are read back each time, and Wi-Fi is started.
  LoRa and Ethernet are listed on the C5 tab; Bluetooth no longer is, as it runs on the S3. A part the
  profile has is always listed and reads DOWN when it does not answer (NFC, infrared and Ethernet used to
  be hidden, or always UP). The C5 tab shows only a report that arrived since it was opened: a C5 that
  stopped answering used to show its last report, all UP. See [sysinfo](docs/tools/sysinfo.md#diagnostics-screen).
- Infrared: Send transmitted the signal upside down. The Arduino core's `rmtSetCarrier()` puts its
  `carrier_level` argument straight into the driver's `polarity_active_low`, so passing `true` put the
  38 kHz carrier on the spaces, with the LED steadily on during the marks - an inverted signal. Wrong
  since the move to RMT; the carrier is now on the marks, at the intended 1/3 duty (33 was out of range
  and fell back to 50 %).
  `ir loop` prints the frame sent and every edge received, as the edge count alone could not show this.

## 0.1.2 - 2026-12-24

- The S3's internal RAM: the tools' big tables (Wi-Fi networks, stations, probes, handshakes, the monitor's
  detector, Bluetooth devices, the Meshtastic and MeshCore nodes and chats, LoRa messages and more, 25 in
  all) live in PSRAM (`core/psram.h`: `PsramArray`, `PsramBox`). Static internal RAM 243 KB -> 121 KB;
  free at rest 52-70 KB -> 172 KB, with the Web Browser on 8-12 KB -> 142 KB, after a Bluetooth scan 61 KB.
  Tables written to the NVS stay in internal RAM (MeshCore's contacts).
- Web Browser: the page stayed loading - with the access point up only 8-12 KB of internal RAM were left;
  the server's task now keeps its stack in PSRAM too.
- SD card: Format (the Web Browser, the SD card screen's Erase, `sd format yes`) is a real format - a new,
  empty FAT file system (FatFs `f_mkfs`), which also frees the space left taken by writes cut short. It
  used to delete the files one by one and read only 20 entries a folder, so a folder of a long-used card
  needed several passes. `sd` shows the used space in MB too.

## 0.1.1 - 2026-12-24

- Updates: the check at start runs as the menu comes up after the splash, and when it finds a new
  version it asks in a box over the menu - "New release: 0.1.1, Current: 0.1.0, Update now?" - Yes opens
  the Updates page, No closes the box. A question box for any screen (`ui::ask`).
- Web Browser: the Mantis logo on the served page was black on the dark page. Its gradient's colours were
  written without quotes right before `/>`, and HTML reads that slash as part of the value, an invalid
  colour; now quoted, the logo is in colour.

## 0.1.0 - 2026-12-24

First steps: the core of the firmware, the display, the clock and battery, the first radio tools.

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
- Tool `webshare`, command `webshare`: shares the SD card over Wi-Fi from the S3 — a local access
  point and a responsive web file browser to list, download, delete and format the card from a phone
  or PC, with no card removal. Screen "Web Browser" under Utilities and a Share button on the SD card
  screen. The server runs on its own task and owns the card while active; the AP is password-protected.
- Console commands `screenshot`, `tap`, `splash`, `bright`, `touchcal`; `tools/screenshot.py`
  saves the display as a PNG.
- Display checks from the console, command `lcd`: settings, colour test, status of the panel,
  search for swapped or unconnected wires, SPI clock saved across restarts.
- Touch: a light press no longer counts as several taps.
- Brand font Audiowide (SIL Open Font License 1.1) for names and titles; README banner in a
  dark and a light version. Generators in `tools/assets/`.
- Fixed: the console no longer drops the first character of each command in its echo.
- Tool `wifiscan`, command `wifi` and screen **Wi-Fi**: passive Wi-Fi scanner (beacons only),
  table of up to 80 access points with signal, channel, security, standards and WPS, details of
  each one, CSV export to the SD card; listening time per channel adjustable (`wifi dwell`).
- Tool `blescan`, command `ble` and screen **Bluetooth**: passive Bluetooth LE scanner, up to 128
  devices, makers and kinds of device, trackers (Apple Find My and AirTag, Samsung SmartTag, Tile,
  Chipolo, Google Find My) listed first, with those away from their owner marked; CSV export.
- List screens: pages, scroll indicator, Pause / Scan and Save buttons, details on tap.
- I2C bus on GPIO 41/42 and tool `i2c`, command `i2c`: lists the devices that answer.
- DS3231 real-time clock, found at start; tool `clock`, command `time`, screen **Clock**: set the
  date and time and choose the time zone with the stylus or from the console, 14 ready-made zones,
  any POSIX zone from the console, saved across restarts; `tools/settime.py` sets the time of the
  PC. The time appears in the status bar and in the names and contents of the saved files.
- Menu in pages when the tools do not fit on one screen; shorter titles in the status bar.
- Battery level from a resistor divider on GPIO 1: tool `power`, command `battery`; icon and
  level in the status bar. `battery test` checks the wiring of the divider without a multimeter
  (short to GND, open wire, missing battery, resistors too low). Cells in series supported in the
  board profile.
- `sd cat` shows a text file of the card; the tools save their files in `/mantis`.
- Tool `deauth`, commands `deauth` and `handshake`, screen **Deauth** (category **Attacks**):
  targeted deauthentication of one network you own or may test, to check 802.11w / PMF and to
  capture the WPA handshake of the reconnection to the SD card. One named target, from the scan
  table; no indiscriminate deauth and no jamming. See [responsible use](docs/responsible-use.md).
- The monitor counts WPA handshake (EAPOL) frames; the handshake tool reports when one is caught.
- `sd format`, and an SD card screen that browses the files and erases the card.
- Menu reorganised into categories (Wi-Fi, Attacks, Bluetooth, System) with icons, two levels.
  The label/value rows have one readable format on every screen.
- `sd get` / `tools/sdget.py`: copy a file from the card to the PC over USB.
- Tool `stations`, command `stations`, screen **Devices**: the Wi-Fi client devices around
  (phones, laptops), their signal, the network each is joined to and the networks each probes for;
  random (privacy) MACs are marked; CSV export. Passive.
- Tool `locate`, command `locate`, screen **Locate**: lock on one access point's channel and show
  its signal on a large meter, to walk toward it. Passive.
- Tool `probes`, command `probes`, screen **Probes**: the networks the devices around are looking
  for (their probe requests), with how many devices ask for each; CSV export. Passive.
- `docs/architecture-dual-radio.md`: the planned two-radio device (ESP32-S3 + ESP32-C5).
- Defense tools: the **Threats** dashboard (the monitor's attack detection at a glance) and a
  **Honeypot** (a decoy access point with its own name that logs who connects; command `honeypot`).
- Menu reorganised into three levels: interface (Wi-Fi, Bluetooth, System), function (Scan,
  Attack, Defense), tool; an interface with one function shows its tools directly.
- Tool `monitor`, commands `monitor` and `capture`, screen **Monitor**: the Wi-Fi radio in
  promiscuous mode, receive only, hopping over the channels or on one; frames per second per
  channel and by kind; alerts for deauth floods, evil twins, karma access points and beacon
  floods, on screen, in the log and in `/mantis/alerts.csv`; capture to the SD card in PCAP with
  radiotap (channel and signal of each frame), through a PSRAM buffer and a writer task.
- Attack detection in `lib/MantisCore`, with host tests that simulate each attack and the normal
  traffic that must not raise an alert (`test/test_detect`).
- `sd get` and `tools/sdget.py`: copy a file from the SD card to the PC through USB, CRC checked.
- The Wi-Fi scanner and the monitor share the radio: opening one stops the other.
- Battery level steadier while the radio works: trimmed average, slower smoothing, 3-point steps.
- Tool `eapol`, command `eapol`, screen **Handshakes** (Wi-Fi -> Attack): a passive sniffer for the
  WPA 4-way handshake and PMKID. It reads the EAPOL-Key frames (receive only), keeps one record per
  access point and device, takes the network name from the scanner, and saves what it captures to the
  SD card in hashcat's 22000 format (`WPA*01` for a PMKID, `WPA*02` for a handshake). The parsing and
  the file format are in `lib/MantisCore` (`mantis_eapol`), with host tests (`test/test_eapol`). A
  handshake is only sent when a device joins; the deauth tool can make one reconnect on a network you
  may test. See [responsible use](docs/responsible-use.md).
- Console command `screen <name>`: opens a tool's screen straight from the console, by a prefix of
  its name, to drive `tools/screenshot.py` without tapping through the menu.
- Tool `eviltwin`, command `eviltwin`, screen **Evil Twin** (Wi-Fi -> Defense): a passive evil-twin
  detector. It groups the access points the scanner has seen by name and flags the mismatches - an
  open copy of a protected network, a weaker-security twin, or several access points sharing a name
  (a mesh). The detection is in `lib/MantisCore` (`mantis_eviltwin`), with host tests
  (`test/test_eviltwin`).
- Tool `pwnagotchi`, command `pwnagotchi`, screen **Pwnagotchi** (Wi-Fi -> Defense): a passive
  detector for Pwnagotchi units. It reads the beacon frames the units broadcast to announce
  themselves (a custom element, ID 222, with a JSON of name, version and handshakes captured) and
  lists the units nearby with their signal and totals. Receive only. The parsing is in
  `lib/MantisCore` (`mantis_pwnagotchi`), with host tests (`test/test_pwnagotchi`).
- Tool `tracker`, command `tracker`, screen **Trackers** (Bluetooth -> Defense): watches the
  Bluetooth trackers the BLE scanner finds (AirTag and Apple Find My, Samsung SmartTag, Tile,
  Chipolo, Google Find My) and rates each one - nearby, lingering, or possibly following when it is
  away from its owner and has been around a long time. Passive. The rating is in `lib/MantisCore`
  (`mantis_tracker`), with host tests (`test/test_tracker`).
- Tool `flipper`, command `flipper`, screen **Flipper** (Bluetooth -> Defense): detects Flipper Zero
  devices from the Bluetooth LE name they advertise ("Flipper <name>") and lists the ones in range
  with their signal. Passive. The name recognition is in `lib/MantisCore` (`mantis_flipper`), with
  host tests (`test/test_flipper`).
- Tool `gatt`, command `gatt`, screen **GATT** (Bluetooth -> Scan): connects to a BLE device as a
  central and lists its GATT services and characteristics, with the adopted names of the standard
  UUIDs and the read/write/notify properties, then disconnects. It transmits (a normal connection),
  so it is for your own or authorized devices; it reads only the structure, not the values. The UUID
  names and property formatting are in `lib/MantisCore` (`mantis_gatt`), with host tests
  (`test/test_gatt`).
- Tool `btlocate`, command `btlocate`, screen **Tag Locate** (Bluetooth -> Defense): finds one
  Bluetooth tracker by its signal, the Bluetooth version of the Wi-Fi Locate tool. Pick a tracker in
  range and a large meter shows its signal (with a rising / falling trend) so you can walk toward it.
  Receive only; it follows the address through the BLE scanner's raw-advertisement hook.
- Tool `beacon`, command `beacon`, screen **Beacons** (Bluetooth -> Scan): decodes the iBeacon and
  Eddystone advertisements around - the iBeacon UUID, major and minor; the Eddystone URL or
  namespace/instance. It observes the advertisements through the BLE scanner (a new raw-observer
  hook) and keeps one record per address. Passive. The decoding is in `lib/MantisCore`
  (`mantis_beacon`), with host tests (`test/test_beacon`).
- Tool `blespam`, command `blespam`, screen **BLE Spam** (Bluetooth -> Defense): detects floods of
  fake Bluetooth LE advertisements (Apple proximity pairing / Sour Apple, Microsoft Swift Pair,
  Samsung, Google Fast Pair). It counts, per vendor family, the distinct advertisers heard recently;
  a high count is a flood, because a spam tool cycles through many random addresses. Passive. The
  classification and levels are in `lib/MantisCore` (`mantis_blespam`), with host tests
  (`test/test_blespam`).
- Tool `loopmax`, command `loopmax`, screen **LoopMax** (Wi-Fi -> Scan): finds SmartiLab LoopMaxPro
  devices. Passive in access-point mode (the `LoopMax-XXXX` SSID from the scanner); on a network it
  joins one of your Wi-Fi networks and asks mDNS for the `_loopmaxpro._tcp` service, listing each
  device with its name, product, version and IP. Lists only, never attacks; the network name and
  password are saved on the device. The recognition and the device store are in `lib/MantisCore`
  (`mantis_loopmax`), with host tests (`test/test_loopmax`).
- Tool `wps`, command `wps`, screen **WPS** (Wi-Fi -> Scan): lists the access points that leave Wi-Fi
  Protected Setup on, a filtered view of the Wi-Fi scanner (which already reads the WPS flag from the
  beacons). Passive; it reports which access points advertise WPS, it does not test the PIN.
- Tool `channels`, command `channels`, screen **Channels** (Wi-Fi -> Scan): a 2.4 GHz channel
  congestion map. It counts the access points on each channel, weighs in the overlap between
  channels (they are 5 MHz apart but ~20 MHz wide), and points to the freest of 1, 6 and 11. A bar
  per channel on screen. Passive. The scoring is in `lib/MantisCore` (`mantis_channels`), with host
  tests (`test/test_channels`).
- User interface: a working indicator ("Connecting..." / "Searching...") is shown before a blocking
  operation runs from a screen (the GATT connect, the LoopMax LAN search), so a touch that does not
  respond reads as the device working, not a frozen screen. The main-menu capacity was raised so
  every tool shows. Hint and info text now wraps instead of being cut; button labels keep the bold
  font and fit; no content runs off the right edge.
- Tool `hidden`, command `hidden`, screen **Hidden SSIDs** (Wi-Fi -> Scan): reveals the names of
  hidden networks. It notes the access points that beacon with an empty SSID and reads the real name
  from the probe responses and (re)association requests that carry it. Receive only; a name shows once
  a device probes or joins the network. The parsing is in `lib/MantisCore` (`mantis_hidden`), with
  host tests (`test/test_hidden`).
- Handshake capture now locks on the target access point's channel instead of hopping: hopping over
  the channels meant the sniffer was almost never where the handshake happened. The Handshakes screen
  picks the network from the scan and locks on its channel, so a device reconnecting yields the
  handshake (proven end-to-end against a real reconnection, saved as a valid hc22000 file).
- Tool `signal`, command `signal`, screen **Signal** (Wi-Fi -> Scan): watches one access point's
  signal over time. It locks on the access point's channel and samples the RSSI into a ring buffer
  (120 points, ~30 s), drawn as a line with the lowest, highest and average. Passive. The buffer and
  its statistics are in `lib/MantisCore` (`mantis_signal`), with host tests (`test/test_signal`).
- Tool `netscan`, command `netscan`, screen **Network** (Wi-Fi -> Scan): joins a network you own or
  are authorized to test (station mode), shows the link info it was given (address, gateway, subnet,
  DNS) and port-scans one host - the gateway by default - for a short list of common services (SSH,
  HTTP, HTTPS, SMB, printer and others), reporting the open ports by name. It scans one host, not the
  whole subnet, and connects only to check which ports answer: it does not log in or send data. The
  join and scan run on the background task (below), so the touch screen stays alive, with an animated
  spinner, while they work. The port list and the service names are in `lib/MantisCore`
  (`mantis_ports`), with host tests (`test/test_ports`).
- Wired Ethernet with a W5500: first of the wired-network tools. Tool `ethernet`, command `eth`,
  screen **Ethernet** (its own interface in the menu). The W5500 sits on the SD card's SPI bus with
  its own chip-select (on the Nano: CS 2, INT 4, RST 8, bus SCK 7 / MOSI 6 / MISO 5). Brought up
  through the Arduino `ETH` class and the ESP-IDF esp_eth driver, so the wired link is a real lwIP
  interface: DHCP gives it an address and ordinary sockets work over the wire. The tool brings the
  link up (on the background task below, with an animated spinner) and shows the address, gateway,
  subnet, DNS, link speed and MAC. New board-profile fields (`EthernetDef`, `CapEthernet`) and a
  `Wired` tool category; new "ethernet" (RJ45) icon.
- Background task for the slow, blocking jobs (`core/worker`): joining a Wi-Fi network, a port scan,
  an mDNS search, a BLE connect and the Ethernet bring-up used to run inside the interface loop, so
  the touch screen stopped responding for the seconds they took - the device looked frozen. They now
  run on a single background task: the loop keeps polling the touch screen and animates a spinner, so
  the interface never freezes. While a job runs the screen ignores taps (one job at a time, no
  navigating away mid-job). The Network, Ethernet, LoopMax and GATT screens use it. A new tool,
  `tools/navcheck.py`, checks over USB that the interface stays live - in particular that a blocking
  job does not stall the loop (the spinner must animate) - to run after changes to the interface.
- Fixed: bringing the wired link up rebooted the device, and the W5500 never answered. The Ethernet
  tool had mapped the SPI host by casting the Arduino bus index to the ESP-IDF host enum, which on
  the ESP32-S3 lands on the display's host (`SPI2_HOST`) instead of the W5500's (`SPI3_HOST`): the
  controller ran on the display's pins and its transactions collided with the interface drawing, so
  the device reset. The host is now mapped as the display driver maps it. Because the W5500 and the
  SD card share the bus with different drivers, Connect now hands the bus over: it asks for the card
  to be unmounted first, frees the host, and `eth down` hands it back so the card can mount again. A
  failed bring-up cleans up instead of leaving the bus half-initialised. Tested end to end: link up
  at 100 Mbps with a DHCP address, and the card mounts again after the link is brought down.
- Tool `ethscan`, command `ethscan`, screen **Port scan** (Ethernet -> Scan): the wired counterpart
  of the Wi-Fi network scan. Once the link is up it port-scans one host - the gateway by default, or
  an address given on the console - for the common service ports and reports the open ones by name.
  It brings the link up if needed (unmount the SD card first, shared bus) and scans one host, not the
  subnet, connecting only to see which ports answer. The TCP probe is now shared code (`net/portscan`)
  used by both the Wi-Fi and the wired scanner; the port list stays in `lib/MantisCore` (`mantis_ports`).
- Tool `ethhosts`, command `ethhosts`, screen **Hosts** (Ethernet -> Scan): wired host discovery by
  ARP sweep. With the link up it sends an ARP request to every address in the local subnet and lists
  the hosts that answer, with their IP and MAC - ARP is answered even by hosts that drop pings, so the
  sweep is quick and reliable. New raw layer-2 access to the W5500 (`net/ethl2`): a transparent tap on
  the receive path (frames still reach the normal stack, so networking keeps working) and raw frame
  transmit, both over the esp_eth driver. The ARP frame builder/parser is in `lib/MantisCore`
  (`mantis_arp`), with host tests (`test/test_arp`). It is the host picker for the targeted ARP
  man-in-the-middle to come; only a network you own or are authorized to test.
- Tool `arpmitm`, command `mitm`, screen **ARP MITM** (Ethernet -> Attack): a targeted ARP
  man-in-the-middle of one host on the wired network. It poisons the host's and the gateway's ARP
  caches so their traffic flows through Mantis, then relays the frames between them (the host keeps
  working) and counts them each way; on stop it heals the caches. It targets one host you pick from
  the Hosts scan, not the segment - no broadcast poisoning, and the relay does not cut the host off.
  Capturing the relayed traffic to the SD card is left for the two-board build (the W5500 and the SD
  share the SPI bus). The raw layer-2 tap gained writable frames so the relay can rewrite them.
- Tool `arpwatch`, command `arpwatch`, screen **ARP watch** (Ethernet -> Defense): the detection side.
  Passive: it reads the ARP on the wire, learns the IP -> MAC bindings and alerts on a known IP that
  changes MAC or one MAC that claims several IPs - the signatures of the ARP poisoning above. Run it
  on a second device to catch a man-in-the-middle. The decision is in `lib/MantisCore`
  (`mantis_arpwatch`), with host tests (`test/test_arpwatch`).
- The tool registry held 32 tools; raised to 48 so the new wired tools register (there are now 33).
- Tool `lldp`, command `lldp`, screen **Neighbor** (Ethernet -> Scan): which switch and port you are
  plugged into, from the LLDP (802.1AB) or CDP frame a managed switch announces itself with - the
  switch name, the port, the VLAN and the management address. Passive. The W5500 is switched to
  receive-all-frames mode while listening so the multicast reaches it (`net/ethl2` gained a
  promiscuous control), and the frames are parsed in `lib/MantisCore` (`mantis_lldp`) with host tests
  (`test/test_lldp`). An unmanaged switch sends nothing, so it stays on "listening" with a frame
  counter that confirms the link is live. Verified on the ESP32-S3 Nano: promiscuous capture brings
  the frames in (the counter climbs); the parser passes its tests.
- Tool `services`, command `services`, screen **Services** (Ethernet -> Scan): discovers the devices on
  the wired network by the services they announce over mDNS (web UI, printer, file share, AirPlay,
  Chromecast, SSH, HomeKit and more). It queries the common service types over the wired interface with
  the Arduino mDNS client and lists the device name, the service, its IP and port - one row per
  endpoint. Verified on the ESP32-S3 Nano: it found the printers, cameras and other devices on a real
  LAN by name.
- The `services` tool now also discovers over SSDP/UPnP and NetBIOS, not only mDNS: a multicast SSDP
  M-SEARCH lists the UPnP devices (smart TVs, media servers, the router's IGD) from their SERVER line,
  and a NetBIOS node-status query to each host reads the Windows computer name. The NetBIOS query and
  reply parser are in `lib/MantisCore` (`mantis_netbios`), with host tests (`test/test_netbios`).
  Verified on the ESP32-S3 Nano: SSDP found the UPnP devices including the router.
- Verified on the ESP32-S3 Nano: the MITM relayed a host's traffic both ways (the host stayed online)
  and healed on stop; the watch learned the bindings with no false alert.
- The System menu is split into sections like the Wi-Fi one: **Settings** (Display, Clock, Touch
  calibration), **Diagnostics** (System info, Battery, I2C bus) and **Storage** (SD card). New screens:
  **Display** (backlight brightness with a bar, resolution, SPI clock, touch state), **Battery**
  (voltage, charge and a cell bar) and **I2C bus** (the devices that answer, with a Scan button) - the
  console `battery` and `i2c` tools gained a screen.
- Screen **Hex view** (System -> Storage): browse the SD card and read a file in hexadecimal and ASCII,
  eight bytes a row with the offset and an ASCII gutter, page by page. Verified reading a captured WPA
  handshake (the "WPA*02" of the hashcat 22000 format shows in the ASCII column).
- New **Utilities** interface in the main menu (before System) for tools that are not system settings:
  tool `qr`, command `qr`, screen **QR code** shows a QR for any text - a URL, a Wi-Fi join string, a
  handoff note - set on the console and drawn with the display library's built-in QR renderer (it picks
  the version to fit and draws the quiet zone), so no extra dependency.
- Tool `totp`, command `totp`, screen **TOTP** (Utilities): two-factor codes like Google Authenticator.
  It keeps a few accounts (a name and a base32 secret, saved on the device) and shows each one's current
  six-digit code with a countdown bar, using the real-time clock for the time. SHA-1, HMAC-SHA1, base32
  and the RFC 6238 truncation are in `lib/MantisCore` (`mantis_totp`), checked against the RFC 6238
  vectors (`test/test_totp`); verified on the device against a reference code computed on a PC.
- The splash screen now shows the two-tone logo too: the large logo is generated in three parts (body,
  left signal, right signal) so the two radio signals get the brand green and cyan, matching the README
  banner. `tools/assets/make_assets.py` splits the logo; the small status-bar logo stays one colour.
- **Power** is now its own entry in the main menu (last, one tap away, not buried under System):
  **Restart** reboots, **Power off** goes to deep sleep to save the battery (wake by a screen touch -
  the touch PEN interrupt - or RESET), and **Auto power off** sleeps after inactivity. The auto-off
  timeout is configurable (Never, 5, 15, 30, 60 min) and only fires when **idle on the menu** - any
  open tool, or a running job, keeps the device awake, so it never interrupts an operation. The six
  interfaces fit one menu page (slightly shorter rows). Deep sleep is not a true power-off (a small µA
  draw remains); a hardware battery-cut switch is for that; and when the C5 is attached these commands
  must act on both boards.
- Fixed a brightness bug that made the device look dead: Power off saved brightness 0, so it booted
  back to a black screen. Sleep now turns the backlight off without saving it (`display::setBacklight`),
  and the saved brightness is clamped to at least 10 % at boot, so the screen can never come up dark.
- Branding: the two radio signals above the mantis in the logo are now drawn in the two radio colours -
  the brand green and cyan - for the two-board design (one 2.4 GHz radio on the ESP32-S3, a 5 GHz radio
  on the ESP32-C5). The README banners carry it, with a new standalone two-tone logo
  (`assets/logo/mantis-signal.svg`) and a "Two boards, two radios" section. The device splash is
  unchanged (its logo is a single-colour alpha map). `tools/assets/make_banner.py` splits the logo for
  it.
- On-screen keyboard (`src/ui/keyboard`): a touch QWERTY with a letter/symbol toggle, shift, a hex
  keypad mode and an optional password mask, so text is typed on the device with no console. Optional
  navigation-joystick support (`Screen::buttons`), shown only when the keys are wired. The Back arrow
  steps back through a screen's sub-views instead of jumping to the menu. The rows are capped in height
  and each key's touch area reaches into the gaps around it, so the keys are no longer too tall and the
  spacing between them is not a dead zone on a resistive panel.
- Each module is its own entry under **Modules**; the nRF24 tools group under an **nRF24** hub. Each
  tool saves its files in its own `/mantis/<tool>` folder.
- NFC (PN532 on the S3's I2C bus, optional RSTPDN reset on GPIO 45): read and identify a tag; dump to
  the SD card with a readable report; an on-device hex editor; a MIFARE Classic key dictionary with
  extra keys from `/mantis/nfc/keys.txt` or typed in; clone to a magic card; write a dump back; write,
  read and edit NDEF (URL/text); format/erase an NTAG; set/remove an NTAG password; and best-effort
  card emulation (full NTAG/Ultralight from a dump, UID-only otherwise).
- 2.4 GHz with the nRF24L01+ on the C5: the activity scanner now flags a broadband **jammer**; the
  Mousejack tool adds **keystroke injection** into a vulnerable dongle (MouseJack) and **packet
  capture** streamed to the S3's SD card.
- Infrared module on the S3 (a 3-pin 38 kHz demodulating IR receiver on GPIO 3; a 940 nm LED on GPIO 47
  driven through a 2N2222 transistor off 5 V, for ~10 m range): a status card with a live
  receiver-activity indicator and the loaded signal kept on screen (name and size); **learn** a remote
  button as a raw capture and **send** it back; **save** a signal under a typed name, **load** it from
  the SD library (`/mantis/ir`) and **clear** it to capture another; and a **universal power-off** sweep
  (TV-B-Gone style) covering common TV brands (NEC, Samsung, Sony SIRC and RC5). The carrier is generated
  by the RMT peripheral (not LEDC, which the display backlight uses), so the whole mark/space list is
  emitted with hardware timing a task switch cannot distort; each send repeats the frame five times, as a
  remote does on a key press. Bench diagnostics on the `ir` command: `dump`, `sendf <hz>`, `loop` (carrier
  self-test through the on-board receiver), `hi`/`lo` and `mock`.
- SD card recovery: after an MCU reset with no power cycle a card could stay stuck ("Card Failed cmd
  0x00"); each mount now first pulses the clock with the card selected (the SD power-up sequence) and
  retries, so a card stuck only by a reset comes back without reinserting it.
- Wiring map rewritten from the final two-board diagram (`docs/images/mantis-wiring-en.png`), with a plan
  of the shared pins (`docs/images/mantis-shared-pins-en.png`): power
  path from the 2 × 18650 shield, turned on and off by a momentary button on its K1 key, through one SS34
  diode per board, so a USB cable
  on one board does not feed the others; a resistor in series on each link wire; the C5 SPI backbone shared by
  W5500, nRF24, CC1101 and LoRa; every module pin by pin with its place on the headers; the parts to
  add and the checks after assembly. The LoRa (SX1262) is now in the profile and working.
- New page [Build your own](docs/build-your-own.md): the complete list of the parts and every step, from
  the print to the final check, with one module wired and tested at a time.
- 5-way joystick on the S3 (GPIO 38, 39, 46 and 0), in the board profile.
- Tool `subghz`: the CC1101 (433 MHz) on the C5 captures, scans and replays fixed-code (EV1527 / PT2262)
  remotes — Read / Replay, Frequency scan and Saved signals under Modules → Sub-GHz, driven from the S3.
- Tool `lora`: the SX1262 (Core1262-868M) 868 MHz LoRa radio on the C5, under Modules → LoRa and driven
  from the S3 — a **Monitor** (live RSSI, rolling floor/peak, channel-busy, sparkline, and a sweep of the
  spreading factors that shows on which SF a transmission is, and whether it decodes) and a packet
  **Sniffer** (capture LoRa frames on a chosen frequency, SF and sync word: RSSI, SNR, length, payload,
  CRC; open a packet to see it whole; Rec records them to `/mantis/lora/<label>.txt` on the SD card);
  console `lora probe | osc | rssi | rx | scan | sniff | pins`. Messaging and mesh interop (Meshtastic,
  MeshCore, Reticulum) are planned and listed in the menu as pages.
- New page [Case 3D](docs/hardware/case.md): the 3D-printed Mantide enclosure, with its parts,
  the place and the fixing of every module, screws, openings, assembly order and print settings. The
  3D files of the case are under CC BY-NC-SA 4.0; the firmware stays under GPL-3.0.
- Wi-Fi transmit power is now a per-board limit (`wifi.maxTxPower` in the profile). The ESP32-S3 Nano
  is capped at 17 dBm: at the chip default of 20 dBm the wired unit received normally but put almost
  nothing on the air, so the Web Browser access point was "up" and invisible. Measurements in
  [ESP32-S3 Nano](docs/boards/esp32s3-nano.md#transmit-power).
- Fixed on the C5: the boot log said "no radio on SPI" for the nRF24 and Mousejack with the radio in
  place (the check ran again after the bus had been handed back), and the nRF24 and CC1101 boot probes
  ran with the LoRa chip-select not yet driven, so the SX1262 could answer on the shared MISO.
- Wiring: the reset wire of the link (S3 GPIO 9 → C5 EN) takes 330 Ω instead of 1 kΩ, because the LoRa
  RESET shares that pin and a higher value leaves EN above the reset threshold (`link wake` then does
  nothing). Diagrams, shared-pins sheets and documents updated; checked on the hardware: `link wake`
  restarts the C5 from deep sleep and while it runs.
- Touch calibration is now forced at the first start, and after anything that clears the saved
  settings (a full-image reflash): with no calibration stored the device runs it before the menu, so
  the screen is usable at once instead of landing taps nowhere and looking dead. It is still saved and
  asked only once; redo it from Modules → Display or the console `touchcal`.
- Fixed: on the S3 the console commands `screen`, `bright`, `freeze`, `touchcal` and `lcd` were missing.
  The command table held 64 and the S3 registers about 70, so the last ones were dropped without a
  word. The table now holds 96, and a command or a screen that does not fit is reported in the log at
  start instead of disappearing.
- LoRa Monitor: the search for the spreading factor gives the right answer. It used to move to the next
  SF after a fixed time, cutting packets in half, so an SF in use rarely showed as readable; and it
  trusted the preamble detector, which a strong signal at one SF also sets at others, so SFs nobody
  used lit up. Now it waits for the end of a packet whose header decodes, and asks a channel-activity
  detection (CAD) to confirm a preamble without a header. `lora scan` lists the counts per SF.
- LoRa screens: no false peak in the Monitor's trace when it starts or changes frequency; in the
  Sniffer, the line under the frequency fits the screen, the packet view shows 8 bytes a line (16 ran
  off the screen and past the end of a buffer), and the bottom line says "back" in the packet view and
  the keyboard.
- Status bar: a tool name too long for the room the icons leave is drawn in a smaller font before it is
  cut, and never runs under the icons.
- LoRa **Logger** (Modules → LoRa → Logger, tool `loralog`): the wardriving model applied to the 868 MHz
  band. It writes a CSV to `/mantis/lora/log-<date>-<time>.csv` with an activity row every 2 seconds
  (RSSI, floor, peak, busy, and in Auto the SFs in use and readable) and, on a fixed SF, a row for every
  packet with its whole payload; each row has the UTC time and the GPS position (empty without a fix,
  left out inside the GPS exclusion zones). While it logs the settings are locked and the device does
  not stand by (new `core/keepawake`, which a tool holds while it must keep running unattended).
- GPS **exclusion zones** move from Wardrive to the GPS (`tools/gps/zones`), shared by every tool that
  records a position: Wardrive logs no access point inside one, the LoRa Logger writes no position. They
  are set on the GPS screen (new **Zones** button, next to **Set clock**), from the Wardrive screen
  (**Zones**, which replaces Zone and Clear) and from the Logger screen (the **Exclusion zones** row), all
  opening one panel: where you are, the zones by name with their distance from you (a tap selects one),
  **Add here** (asks a name, e.g. "Home", on the keyboard; 100 m), **Delete** and **Rename** (the zone
  selected, or the one you are in) and **Delete all** (a second tap confirms). Adding needs a GPS fix;
  renaming and deleting do not, so a fix that comes and goes never leaves a zone stuck. Console:
  `gps zone [here [m] [name] | name <n> <name> | del <n> | clear]`, which replaces `wardrive zone`. Zones
  set before are kept, shown as "Zone 1", "Zone 2" until named.
- Wardrive screen: the hint at the bottom is no longer cut; the GPS screen's "A fix needs a clear view of
  the sky" now fits above the buttons.
- Wardrive saves in its own folder, `/mantis/wardrive/` (the logs `wardrive-<date>-<time>.csv` and the
  points of interest `poi.csv`), as the other tools do, instead of the `/mantis` root.
- On-screen keyboard: the text field sits a little lower and no longer touches the red cancel **X**;
  the keys move down with it.
- The W5500 Ethernet controller on the C5 is held in reset whenever the wired link is down, and the link
  is no longer brought up at start nor when leaving the LoRa and Sub-GHz screens: its 25 MHz clock has a
  harmonic at 1575.000 MHz, 420 kHz from the GPS frequency. Measured outdoors with the GPS module's
  jamming indicator: 120-134 with the W5500 running, 12-16 in reset. A wired tool brings the link up when
  it needs it, and leaving a tool of the Ethernet interface takes it down again, unless a wired job keeps
  running (ARP guard, neighbour watch, ARP MITM). The status-bar LAN icon shows only while the link is up.
- LoRa **Messaging** (Modules → LoRa → Messaging, tool `loramsg`, console `msg`): short text between
  Mantis units on a private channel, the first LoRa tool that transmits. Units with the same channel name,
  key and frequency read each other; the body is encrypted and authenticated with AES-128-GCM (key: the
  SHA-256 of the channel and the key), the sender's id is random, not derived from the MAC. A receiver
  answers with an acknowledgement, so the sender sees "delivered" with the signal of the reply, or "no
  reply" after a second try. SF9 / 125 kHz / sync 0x12 / 14 dBm, 868.5 MHz by default; history of 30
  messages and a chat log in `/mantis/lora/chat-<date>.txt`. Setup (name, channel, key, frequency) on the
  screen with the keyboard; `msg selftest` checks the encryption.
- LoRa transmit on the C5: the SX1262 driver can send (PA and power, TX buffer, DIO2 as the RF switch's TX
  side), `loratool::send` checks the ETSI duty cycle of the sub-band over a rolling hour (1 % on
  868.0-868.6 MHz, 10 % on 869.4-869.65, 0.1 % on 868.7-869.2) and caps the power to its limit, then goes
  back to receiving. New link command and LoraTx answer; the LoRa status carries the airtime used and
  allowed. Console `lora tx` and `lora status` on the C5. Time on air and duty cycle in
  `lib/MantisCore/mantis_lora_airtime`, the Messaging frame in `mantis_loramsg`, both with host tests.
- LoRa **Range test** (Modules → LoRa → Range test, tool `lorarange`, console `range`): ping and echo
  between Mantis units, a field tool. Every unit with the screen open answers pings with a pong carrying
  how it heard them; the unit you carry sends a ping at the spacing the duty cycle allows for the chosen SF
  (7-12, about 8 s at SF7 and 23 s at SF9 on 868.5 MHz) and shows the outcome, the reply time, the RSSI and
  SNR both ways, the share answered, the distance in m / km - between the two units when both have a GPS
  fix (the pong carries the answering unit's position, never from inside one of its exclusion zones),
  else from the start point - and a bar per ping; each ping is a row of
  `/mantis/lora/range-<date>-<time>.csv` (position left out inside exclusion zones). Uses
  the Messaging channel (frequency, name, key) and its frames, with two new types (Ping, Pong; host-tested
  with the period-for-duty-cycle helper). The device does not stand by while pinging.
- LoRa **Meshtastic** reader (Modules → LoRa → Meshtastic, tool `meshtastic`, console `mesh`): passive.
  Listens with a Meshtastic modem preset (LongFast by default: 869.525 MHz, SF11, 250 kHz, sync 0x2B,
  16-symbol preamble; the other presets with their EU 868 frequency slot), reads every packet's clear header
  and decrypts the default public channel (AES-CTR, key `AQ==`): node names, hardware and role, positions
  (and the distance with a GPS fix), device telemetry and the public chat. Other channels are counted by
  their hash; their senders still appear in the node list. Packet reading in `mantis_meshtastic` (presets
  and frequency slots, header, channel hash, nonce, a small protobuf reader), with host tests; `mesh selftest`
  checks the AES-CTR decryption against the NIST vector. The LoRa receive now takes the preamble length.
  Tested against a Heltec V3 running the official Meshtastic firmware 2.7.26: text, node info and device
  telemetry received, decrypted and shown; position reading covered by host tests on a Position serialized
  with the official protobuf definitions.
- LoRa **MeshCore** reader (Modules → LoRa → MeshCore, tool `meshcore`, console `meshcore`): passive.
  Listens with a MeshCore radio preset (EU/UK Narrow by default: 869.618 MHz, SF8, 62.5 kHz, sync 0x12,
  16-symbol preamble; three more EU 868 community presets), reads every packet's framing (route, payload
  type, transport codes, the path of repeater hashes) and counts each packet once however many repeaters
  relay it. Adverts (in clear) fill the node list: name, type, position and distance with a GPS fix, the
  repeaters they came through, the node's clock. Group messages are decrypted (2-byte HMAC-SHA256 check,
  AES-128) on the public channel and on up to four added channels - `#hashtag` (key from the name) or
  private (name and key) - kept on the device; direct messages, requests and logins are listed with their
  source and destination. Three views - Nodes, Chat (with the channel Keys), Traffic. Packet reading in
  `mantis_meshcore` (presets, framing, advert, group/addressed/trace/control payloads, text, keys), with
  host tests; `meshcore selftest` checks AES-128, HMAC-SHA256, the public channel hash, a hashtag key and a
  whole group message from an independent implementation.
  Tested against a Heltec V3 running the official MeshCore companion firmware 1.19.0: advert, public,
  `#test` and touch-added `#mantis` channel messages read; a direct message listed with sender and receiver.
- UI: the way back in the status bar is a button - the arrow and the name in one outline, like the other
  buttons - with every name in the small font, the same on every page, so fewer names are cut where the
  icons on the right take room; a tap anywhere on it goes back. With the joystick the back button is part
  of the focus round of a screen's buttons: Down past the last button lands on it, OK goes back (out of a
  sub-view first), Down again starts over.
- LoRa **Meshtastic** and **MeshCore** completed: each is now a node on the device, not only a reader.
  Meshtastic: a node number, names and a Curve25519 key pair kept on the device; node info at start, every
  three hours and on request; text to the public channel and to up to three channels of your own (name and
  PSK); direct messages encrypted with the pair's key (X25519, AES-256-CCM), acknowledged and retried, with
  the ack proof of the current firmware; acks of the received ones (and of the acks that ask for one); the
  keys learned kept for 16 nodes; optional position (rounded or precise, never from inside an exclusion
  zone); role CLIENT_MUTE, it never relays. MeshCore: an Ed25519 identity kept on the device (rweather/Crypto
  for Ed25519, a new dependency of the display board); signed adverts (zero hop at start, flood on request,
  optional position); channel messages; direct messages with the pair key (X25519 from the two Ed25519 keys),
  acknowledged through the returned path, retried; acks of the received ones; 24 contacts kept; it never
  repeats. Both: power 10-22 dBm, `mesh` / `meshcore` console commands to send and set up, packet logs, and
  self-tests against RFC 7748, FIPS-197, RFC 4231 and vectors from independent implementations. Tested both
  ways against official firmware on a Heltec V3: Meshtastic 2.7.26 (channel and direct messages delivered
  and acknowledged, node info and keys exchanged) and the MeshCore companion 1.19.0 (signed advert accepted,
  channel and direct messages both ways, the expected acks).
- LoRa: the C5 now listens before talking - a queued send waits a random few slots and for the end of a
  packet being received (at most 4 s) - for every tool that transmits.
- UI: one chat look for the messaging tools (`ui/chat.h`): message cards with initials avatars, coloured
  names, signal bars or delivery state, a compose bar with a send button, conversation rows with a new-messages
  badge - used by Messaging, Meshtastic and MeshCore (their screens rebuilt around Nodes, Chats and Setup).
  The joystick's Back now steps out of a sub-view first, like the back button.
- LoRa **Reticulum** (Modules → LoRa → Reticulum, tool `reticulum`, console `reticulum`), replacing the last
  planned page. A reader: the LoRa settings of the network (867.2 MHz, 125 kHz, SF8, CR 4/5 by default, the
  example of Reticulum's own configuration; every SX1262 bandwidth, SF 5-12, CR 4/5-4/8), the RNode framing
  (one header byte, packets over 254 bytes split in two frames and put back together), the packets' clear
  header, and the announces - the destination, the application (LXMF, NomadNet...), the display name - each
  checked: the destination hash against the key, the Ed25519 signature. And an **RNode**: the USB console
  port speaks the RNode protocol (KISS), so a computer running Reticulum uses the Mantis as its LoRa radio;
  the console is silent meanwhile, `mantis` and Enter gives it back, and the mode comes back by itself
  after the reset the S3 gets when the computer closes the port. New `mantis_reticulum` library with host
  tests (KISS, split and reassembly, the settings an RNode works out, an announce made by Reticulum 1.6.2).
  Tested with Reticulum 1.6.2 against the official RNode firmware 1.86 on a Heltec V3: found and configured,
  announces both ways, packets of 20 and 380 bytes both ways delivered with their proofs.
- LoRa on the C5: the coding rate (4/5-4/8), every SX1262 bandwidth (7.8-500 kHz) and the low data rate
  optimisation as the tool asks (a network that decides it its own way must match); the link carries whole
  255-byte LoRa frames both ways (the first bytes of a long frame ahead, in a frame of their own).
- Console: a tool can take the serial port over (raw input; prompt, echo, output and log silent), and the
  S3's receive buffer is 2 KB, so a burst from the computer is not cut.
- LoRa **Scanner** (Modules → LoRa → Scanner, tool `lorascan`, console `lorascan`). It visits in turn the
  frequencies and bandwidths of the known LoRa networks of a region - EU 868, US 915 or EU 433: LoRaWAN,
  the Meshtastic presets, MeshCore, the Reticulum example, the Mantis channel - and at each hops a
  channel-activity detection over the SFs (each hit checked by a second one, at a threshold above the
  Monitor's), then listens at the SF it found with the network's sync word. The list puts the networks
  named by a decoded packet first, then the SFs where LoRa was seen; a finding that is likely a wider or
  stronger neighbour's signal (same chirp slope, overlapping or next-door band) is marked as such. A tap
  opens a pair, and its button opens Meshtastic, MeshCore, Reticulum or Messaging on what was found, or
  the Sniffer on its frequency, bandwidth, SF and sync word. New `mantis_lora_scan` library with host
  tests. Tested against an RNode sending at five settings: each named or decoded, the hand-off to the
  Sniffer and to Reticulum receiving the packets.
- LoRa on the C5: the Monitor's SF sweep keeps its timing and the low data rate optimisation right at every
  bandwidth (it assumed 125 kHz); `lora scan` takes a bandwidth and a sync word, `lora hop` runs the
  Scanner's hop. The Sniffer takes the bandwidth the Scanner hands over.
- Interface: a screen that opens another (the Scanner opening a tool, the SD card opening the web browser,
  the console's `screen`) now stops what it ran, as on the way back to the menu. `tools/navcheck.py` taps
  the action button above the joystick legend.
- LoRa **Waterfall** (Modules → LoRa → Waterfall, tool `loraband`, console `loraband`). The C5 steps the
  SX1262 over 112 bins of a region's band (863-870, 902-928 or 433.05-434.79 MHz) reading the RSSI, and
  sends a row a second, the strongest reading per bin. The screen draws the spectrum (the last row and
  the max hold) over a waterfall coloured by how far each reading is over the noise floor; a tap sets a
  marker, Zoom narrows the span around it (down to 437.5 kHz), Rec records the rows to a CSV in
  `/mantis/lora`, Mon opens the Monitor on that frequency. After a retune the SX1262 gives its first RSSI
  after about 133 periods of the receiver's bandwidth (measured: 0.4 ms at 500 kHz to 4.3 ms at
  31.25 kHz), so the receiver is never under 31.25 kHz. New `mantis_lora_band` library with host tests;
  `lora band` runs the sweep on the C5's console.
- The Monitor opens on a frequency the Waterfall hands over; the hand-off between LoRa screens is one
  shared module. A screen can be opened by title within a section (two are called "Monitor"). The LoRa
  tools that transmit move one place down the menu, after the Waterfall.
- LoRa **Beacon** (Modules → LoRa → Beacon, tool `lorabeacon`, console `lorabeacon`), the last tool of the
  LoRa plan. One way: a unit sends a test beacon at an interval - a new Messaging frame type, encrypted
  with the channel key: sequence, interval, power, SF, name and, when shared and with a fix outside the
  exclusion zones, the position - and every unit with the screen open lists the units it hears: received
  and missed (from the sequence), signal, distance, restarts. Rec writes each beacon heard with where it
  was heard to a CSV in `/mantis/lora`. Setup: SF, power (the sub-band's limit applies), interval (never
  under the duty cycle's spacing), position. Tested both ways against the RadioLib test peer.
- The LoRa screens keep to orders 145-155 of the menu: the order of Modules runs across its sections, and
  at 160 the last LoRa screen landed after the SD card.
- Documentation: the LoRa page opens with an overview of its eleven tools (what each is for, whether it
  transmits, its console command, what it saves) and has one section on sending for all of them - the
  duty cycle and the power of each sub-band, listen before talk. The SD card pages list what the tools
  write and how to copy it without taking the card out (the Web Browser over Wi-Fi, `sdget.py` over
  USB); the Web Browser page matches the page it serves (a bin to delete, one confirmation, four
  devices, channel 1). The README lists the LoRa tools that transmit and has highlights for LoRa,
  Sub-GHz and the SD card over Wi-Fi; `webshare` and `sd format yes` are in the command lists.
- ESP32-C5 partition table with two app slots, for the update over the air: `esp32c5` now declares 8 MB
  of flash (`mantis_c5_8mb.csv`, two 3.9 MB slots, no LittleFS - the C5 keeps no files), which fits the
  8 MB DevKitC-1 and the 32 MB Waveshare board alike. The 4 MB "mini" boards get their own environment,
  `esp32c5_mini`, with the single-app table (`mantis_c5_4mb.csv`, formerly `mantis_c5.csv`). A C5 that ran
  the single-app table is flashed once from the PC with the whole set; its settings are kept.
- **Update over the air** (System → Updates, tool `update`, console `update`): installs the version
  released on smartilab.it on both boards, the C5 first, then the S3, over the S3's Wi-Fi or the cable on
  the C5's Ethernet, as the user picks. Before anything is written it checks the console's signed ticket
  (Ed25519, the console's public key in the firmware), the product, the board, the chip, a newer version,
  the same partition table (SHA-256) and the size; only the app is written, into the free slot, with its
  SHA-256 checked again on the board that writes it. A new app is kept only once it works (the S3 after
  ten seconds of its main loop, the C5 once the link is up): otherwise the bootloader starts the previous
  one. Over the cable the C5 only carries the bytes of a TCP connection (it has no memory for TLS) and the
  S3 runs TLS; the link carries the C5's app in pieces, each acknowledged. The screen says a network with
  internet is needed and asks to connect the charger before it installs. One page with little text: the
  internet connection with a green tick or a red cross and the reason, the current version, and the
  check's answer in one line ("New version online: 0.1.1"). The Wi-Fi network is chosen from a scan; the
  device connects at once, checks the internet, and saves the network only if the password is accepted
  (the Network tool uses the same network, so it no longer needs the console for it); with the cable
  there is nothing to set. Check at start, off at first.
  `update linktest` measures the link (about 8.7 KB/s). The link frames of the update are frozen
  (`mantis_otalink.h`), so any S3 can update any C5; host tests `test_fwticket` and `test_otalink`.
- HTTPS client of our own (`src/net/https`) on mbedTLS, over the Wi-Fi socket or the C5's wired
  connection, trusting the ISRG Root X1/X2 and Let's Encrypt's Root YE/YR only; its TLS buffers are in
  PSRAM for the time of a request.
- The tool registry was full: on the S3 eight tools did not register (arpguard, arpmitm, beacon, blescan,
  blespam, btlocate, channels, clock) and their commands were unknown. `kMaxTools` 48 -> 80 and a full
  table is now reported at start, like the screens'; the console table 96 -> 128 commands.
- The link's receive buffer is 1 KB (it was 256 bytes); the SD card's hex view keeps its file list in
  PSRAM (the S3's internal RAM is full).
- On-screen keyboard: the keys as big as the screen allows - edge to edge, no side margins, 52-pixel
  rows - the shift as an arrow, "_" and "-" in the bottom row, a second page for the rarer symbols. With
  the joystick, Up and Down go to the key above or below and Left along the row (they used to walk every
  key in turn).
- The joystick focus ring stays put while a screen is busy (it used to jump back to the first control),
  and a screen can say which control it starts on (`Screen::initialFocus()`): the Updates page starts on
  the network in use.
- The build writes the VERSION text into the app description of the image (offset 0x30 of each
  `firmware.bin`, `tools/pio/app_desc.py`), where the SmartiLab console reads and checks it; the Arduino
  core's libraries put their own build hash there, the same for every version.
