[Home](../README.md) · [Documentation](README.md)

# Serial console

Every Mantis board has a text console on its USB port. It is the way to control Mantis before the
display arrives, and it stays available afterwards for automation and debugging. The two boards of
a Mantis unit — the ESP32-S3 (the brain, display, SD and GPS) and the ESP32-C5 (the Wi-Fi radio) —
each have their own console, and the S3 can run commands on the C5 over the link between them.

## Opening the console

Each board is a separate USB device, so each has its own serial port. Connect a board's USB-C to
the PC with a cable that carries data:

- the ESP32-S3 appears as a USB CDC serial port;
- the ESP32-C5 appears as a USB-Serial/JTAG serial port.

Both run at **115200 baud, 8 data bits, no parity, 1 stop bit** (8N1).

Find the port name first:

```sh
pio device monitor --list-ports
```

On Windows the ports are named `COMx` (Device Manager → Ports also lists them); on Linux they are
`/dev/ttyACM*`. The numbers change from PC to PC: in this documentation the S3 is `COM9` and the C5
is `COM5`.

Open the console of the board you want:

```sh
pio device monitor -p COM9 -b 115200     # the S3
pio device monitor -p COM5 -b 115200     # the C5
```

Any serial terminal works (PuTTY, screen, minicom, the Arduino serial monitor), at 115200 8N1.
Press Enter and the prompt `mantis>` appears. Leave the PlatformIO monitor with `Ctrl+C`.

When the S3 restarts (`reboot`, Power → Restart, the end of an update) its USB leaves the bus for a
moment, as at the reset button: the port goes away and comes back, and a terminal has to open it again
(the PlatformIO monitor says the port is gone; start it again).

## Running a command on the C5 from the S3

The boards are joined by a serial link, with the S3 as master and the C5 as slave. From the S3
console, prefix any command with `c5` to run it on the C5:

```
mantis> c5 eth probe
```

The S3 sends the line to the C5, the C5 runs it on its own console, and the output comes back over
the link. This is how you drive the C5's radios and its W5500 without moving the USB cable to the
C5. The C5 still has its own direct console on its USB port if you connect to it.

## Typing commands

- A command is a line of words separated by spaces: `log debug`.
- Command names are not case-sensitive: `INFO` is the same as `info`.
- Group words that contain spaces with double quotes: `netscan set "My Home Wi-Fi" secret`.
- Inside quotes, `\"` is a quote and `\\` a backslash.
- Backspace deletes the last character. Lines up to 160 characters, at most 12 words.
- Messages from the log may appear while you type: the line you are typing is not lost.
- Type `help` for the list on that board, or `help <command>` for one command's arguments.

## Which commands a board has

A tool runs only on a board that has the hardware it needs, and each tool adds its commands only
when it runs. So the list is not the same on the two boards: `tools` shows which tools the board
can run, and `help` lists the commands that are actually present. The tables below mark each
command with the board that has it today:

- **S3 + C5** — present on both boards.
- **S3** — the S3 only (display, touch, SD card, GPS, I2C or battery).
- **C5** — reached from the S3 with `c5 ...`, or on the C5's own console.

In the two-board build the C5 does the Wi-Fi work even though the S3 can also run the Wi-Fi tools;
drive the C5 from the S3 with `c5 ...` or the `c5wifi` / `c5track` / `c5cap` helpers.

## Built-in commands

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `help [command]` | S3 + C5 | List all commands, or explain one | `help eth` |
| `version` | S3 + C5 | Firmware version, commit, build date, board | `version` |
| `tools` | S3 + C5 | List the tools and whether this board can run them | `tools` |
| `log [level]` | S3 + C5 | Show or set the log level: `error`, `warn`, `info`, `debug` (first letter is enough) | `log debug` |
| `reboot` | S3 + C5 | Restart the device | `reboot` |

## System and sensors

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `info` | S3 + C5 | Chip, memory, radios, uptime, time and firmware | `info` |
| `board` | S3 + C5 | Board profile: capabilities and reserved pins | `board` |
| `time [set <date> <time> \| set @<unix> \| zones \| zone <n\|TZ>]` | S3 + C5 | Date and time: show, set, time zone | `time set 2026-12-11 20:30:00` |
| `battery [test]` | S3 | Battery voltage and level; `test` checks the divider wiring | `battery test` |
| `i2c` | S3 | List the devices on the I2C bus | `i2c` |
| `totp [add <name> <secret> \| del <name> \| clear]` | S3 + C5 | Two-factor (TOTP) codes from a shared secret | `totp add mail JBSWY3DPEHPK3PXP` |
| `qr <text>` | S3 | Show a QR code on the screen (URL, Wi-Fi, a note) | `qr https://example.com` |
| `update [check [wifi \| lan] \| install \| net wifi\|lan \| auto on\|off \| slots \| linktest [KB] [baud]]` | S3 | Update over the air from smartilab.it, both boards (the C5 fetches it, over its Wi-Fi or its cable): check, install, the network, the check at start, the link test; details in [update](tools/update.md) | `update check lan` |
| `update` | C5 | The C5's app slots, version and partition-table hash | `c5 update` |

For the time zone string use a POSIX TZ, e.g. `time zone CET-1CEST,M3.5.0,M10.5.0/3`, or `time zones`
to list the presets and `time zone <n>` to pick one.

## Wi-Fi

All of these need the 2.4 GHz radio, which both boards have. Saving to a file (`save`) and
`capture` / `wardrive` need the SD card, so run those on the S3.

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `wifi [scan \| start \| stop \| save \| clear \| dwell [ms]]` | S3 + C5 | Wi-Fi networks around (passive) | `wifi scan` |
| `stations [scan \| start \| stop \| save \| clear]` | S3 + C5 | Wi-Fi client devices around and what they look for | `stations scan` |
| `probes [scan \| start \| stop \| save \| clear]` | S3 + C5 | Networks the devices around are looking for | `probes start` |
| `channels [start \| stop]` | S3 + C5 | 2.4 GHz channel congestion map and best channel | `channels start` |
| `locate <bssid> \| stop` | S3 + C5 | Find an access point by its signal | `locate AA:BB:CC:DD:EE:FF` |
| `signal <bssid> \| stop` | S3 + C5 | Watch one access point's signal over time | `signal AA:BB:CC:DD:EE:FF` |
| `hidden [start [channel] \| stop \| clear]` | S3 + C5 | Reveal the names of hidden networks (receive only) | `hidden start 6` |
| `wps [start \| stop]` | S3 + C5 | Access points that leave WPS on (passive) | `wps start` |
| `eviltwin [start \| stop]` | S3 + C5 | Access points that impersonate a network by its name | `eviltwin start` |
| `honeypot [start \| stop \| clear]` | S3 + C5 | A decoy access point that logs who connects | `honeypot start` |
| `pwnagotchi [start [channel] \| stop \| clear]` | S3 + C5 | Detect Pwnagotchi units from their beacons | `pwnagotchi start` |
| `monitor [start [channel] \| stop \| hop \| band <1\|2> \| channel <n> \| alerts \| clear]` | S3 + C5 | Packet monitor and attack detection (receive only) | `monitor start 6` |
| `capture [start [channel] \| stop \| snap <bytes>]` | S3 | Capture frames to the SD card, PCAP for Wireshark | `capture start 6` |
| `deauth <bssid> [client] [seconds] \| stop` | S3 + C5 | Deauthentication of one network you own or may test | `deauth AA:BB:CC:DD:EE:FF 10` |
| `handshake <bssid> [seconds]` | S3 + C5 | Kick the clients of your network and capture the WPA handshake | `handshake AA:BB:CC:DD:EE:FF 15` |
| `eapol [start [channel] \| stop \| save \| clear]` | S3 + C5 | Sniff WPA handshakes and PMKIDs, save for hashcat | `eapol start 6` |
| `netscan [net \| set <ssid> <pass> \| join \| scan [ip] \| leave \| forget]` | S3 + C5 | Join your network; link info and a port scan of a host | `netscan set "My Wi-Fi" secret` |
| `loopmax [ap \| net <ssid> <pass> \| browse \| forget \| clear \| stop]` | S3 + C5 | Find SmartiLab LoopMaxPro devices | `loopmax ap` |
| `wardrive [stop \| poi [label]]` | S3 | Log access points with GPS position (WiGLE CSV); the exclusion zones are `gps zone` | `wardrive poi "antenna"` |

## Bluetooth LE

All of these need the BLE radio, which both boards have.

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `ble [scan [seconds] \| start \| stop \| save \| clear]` | S3 + C5 | Bluetooth LE devices and trackers around (passive) | `ble scan 10` |
| `beacon [start \| stop \| clear]` | S3 + C5 | Decode iBeacon and Eddystone beacons nearby | `beacon start` |
| `blespam [start \| stop]` | S3 + C5 | Detect BLE advertisement spam floods | `blespam start` |
| `btlocate <address> \| stop` | S3 + C5 | Find a Bluetooth device by its signal (passive) | `btlocate AA:BB:CC:DD:EE:FF` |
| `flipper [start \| stop]` | S3 + C5 | Detect Flipper Zero devices over BLE | `flipper start` |
| `tracker [start \| stop]` | S3 + C5 | Watch for Bluetooth trackers travelling with you | `tracker start` |
| `gatt <address>` | S3 + C5 | Connect to a BLE device and list its GATT services | `gatt AA:BB:CC:DD:EE:FF` |

## Wired network (W5500 Ethernet)

These need the W5500 controller. Both board profiles still declare a W5500, so the commands appear
on both consoles, but the module is wired on the C5; run them from the S3 with `c5 ...`. (The S3's
own W5500 is dismantled — its pins now carry the link and the GPS.) `eth probe` raw-reads the
chip's VERSIONR register (always `0x04` when the chip answers) and is the first check of the SPI
wiring; the optional arguments set the SPI clock and how many reads to take in one burst.

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `eth [up \| down \| probe [hz] [count]]` | S3 + C5 | Bring the link up / down, or probe the chip | `c5 eth probe 1000000 12` |
| `ethhosts [scan]` | S3 + C5 | Discover the hosts on the wired network (ARP sweep) | `c5 ethhosts scan` |
| `ethscan [scan [ip]]` | S3 + C5 | Port-scan a host over the wire (the gateway by default) | `c5 ethscan scan 192.168.1.1` |
| `arpwatch [start \| stop \| clear]` | S3 + C5 | Detect an ARP man-in-the-middle on the wire (passive) | `c5 arpwatch start` |
| `mitm <host-ip> \| stop` | S3 + C5 | Man-in-the-middle one host on your network: relay and heal | `c5 mitm 192.168.1.50` |
| `lldp [start \| stop]` | S3 + C5 | Which switch and port you are on (LLDP/CDP, passive) | `c5 lldp start` |
| `services [scan]` | S3 + C5 | Discover devices on the wire (mDNS, SSDP/UPnP, NetBIOS) | `c5 services scan` |

## Radio (nRF24L01+)

The nRF24 is on the C5; the S3 drives it over the link. The scanner also flags a broadband jammer.

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `nrf24 [stop]` | S3 + C5 | Scan 2.4 GHz channel activity (nRF24 RPD), with jammer detection | `nrf24` |
| `mousejack [stop]` | S3 + C5 | Detect wireless mouse/keyboard dongles | `mousejack` |
| `mousejack inject <addr> <ch> <text>` | S3 + C5 | Inject HID keystrokes into a dongle (MouseJack) | `mousejack inject AABBCCDDEE 5 hi` |

## NFC (PN532)

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `nfc [dump\|clone\|write\|format\|key\|keys\|setpwd\|rmpwd\|ndef\|url\|text\|emulate]` | S3 | Read / dump / edit / clone / write / keys / NTAG password / NDEF / emulate a tag | `nfc dump` |

## Infrared

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `ir [learn \| send \| off \| save <name> \| mock]` | S3 | Receiver activity; learn a remote button, replay it, save it to `/mantis/ir`; universal TV power-off; bench diagnostics in [ir](tools/ir.md) | `ir learn` |

## Sub-GHz (CC1101)

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `subghz [freq <MHz> \| rssi \| learn [ms] \| send [<hex> <bits>] \| dump \| probe \| pins \| bus]` | C5 | Capture and replay a 433 MHz OOK remote: set the band, read RSSI, decode EV1527/PT2262; bench checks in [subghz](tools/subghz.md) | `subghz learn` |

The screens (Modules → Sub-GHz) drive this from the S3; on the console run it on the C5, or from the
S3 with `c5 subghz …` (see [Running a command on the C5](#running-a-command-on-the-c5-from-the-s3)).

## LoRa (SX1262)

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `lora [probe [n] \| osc [mV] \| rssi [MHz] \| rx [MHz] [SF] \| scan [MHz] [secs] [BW] [sync] \| hop [MHz] [secs] [BW] [sync] \| band [startMHz] [endMHz] [bins] [secs] \| sniff [MHz] [SF] [BW] [secs] \| tx <MHz> <SF> <text> \| status \| pins]` | C5 | Bring up and test the 868 MHz LoRa radio: probe SPI, lock the oscillator, read RSSI, run the receive mode, sweep the spreading factors (the Monitor's sweep, or the Scanner's CAD hop), sweep the band's RSSI (the Waterfall's), sniff packets, send a test packet (duty-cycle checked), show the radio state; details in [lora](tools/lora.md) | `lora scan 869.525` |
| `loraband [start \| stop \| plan [eu868 \| us915 \| eu433] \| zoom <MHz> \| full \| rec \| stop rec \| clear]` | S3 | LoRa Waterfall: the RSSI across the band, a row a second; the noise floor and the strongest signals, a zoom, a recording to the SD card; details in [lora](tools/lora.md#waterfall) | `loraband zoom 868.3` |
| `lorascan [start \| stop \| plan [eu868 \| us915 \| eu433] \| clear]` | S3 | LoRa Scanner: visits the frequencies of the known networks of a region in turn and shows what it found at each - the SFs seen, the network named when a packet decodes; details in [lora](tools/lora.md#scanner) | `lorascan plan eu868` |
| `msg [start \| stop \| send <text> \| name <n> \| chan <name> [key] \| freq <MHz> \| selftest]` | S3 | LoRa Messaging: text on a private, encrypted channel between Mantis units; settings, history, encryption self-test; details in [lora](tools/lora.md#messaging) | `msg send hello` |
| `lorabeacon [start \| stop \| send \| stop send \| sf <7-12> \| power \| every \| pos on\|off \| rec \| stop rec]` | S3 | LoRa Beacon: send a test beacon at an interval on the Messaging channel, hear the other units' - received, missed, signal, distance - and record where each was heard; details in [lora](tools/lora.md#beacon) | `lorabeacon send` |
| `range [start \| stop \| listen \| sf <7-12>]` | S3 | LoRa Range test: ping and echo between Mantis units on the Messaging channel, signal both ways; details in [lora](tools/lora.md#range-test) | `range sf 7` |
| `mesh [start \| stop \| preset <n> \| send <text> \| chsend <ch> <text> \| dm <node> <text> \| name <long> [short] \| pos off\|approx\|precise \| power <dBm> \| info \| key <node> \| chan [add\|del] \| log \| selftest]` | S3 | Meshtastic node: the nodes, the chat, channel and direct messages, this node's settings; details in [lora](tools/lora.md#meshtastic) | `mesh dm !a1b2c3d4 hello` |
| `meshcore [start \| stop \| preset [n] \| send <text> \| chsend <ch> <text> \| dm <node> <text> \| name <n> \| advert [flood] \| loc off\|approx\|precise \| power <dBm> \| chan [add <#name \| name key> \| del <n>] \| log \| selftest]` | S3 | MeshCore chat node: the nodes, the chat, channel and direct messages, the traffic, this node's settings; details in [lora](tools/lora.md#meshcore) | `meshcore chan add #test` |
| `reticulum [start \| stop \| preset [n] \| set <MHz> <kHz> <SF> <CR> \| rnode \| log \| selftest]` | S3 | Reticulum: the destinations announced (checked), the traffic; `rnode` makes the console port an RNode for a computer running Reticulum - type `mantis` and Enter to get the console back; details in [lora](tools/lora.md#reticulum) | `reticulum set 867.2 125 8 5` |

The screens (Modules → LoRa: Monitor, Sniffer, Scanner, Waterfall, Logger, Messaging, Range test, Beacon, Meshtastic, MeshCore, Reticulum) drive this from the S3; on the console run it on the C5,
or from the S3 with `c5 lora …`.

## GPS

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `gps [time \| sleep \| wake \| raw \| baud <n>]` | S3 | Show the GPS fix; `time` sets the clock; `sleep`/`wake` power-save; `raw` dumps the incoming bytes; `baud <n>` re-opens the UART at that speed | `gps time` |
| `gps zone [here [m] [name] \| name <n> <name> \| del <n> \| clear]` | S3 | The exclusion zones: list them; add one here (default 100 m, needs a GPS fix), name one, delete one, delete all | `gps zone here 150 Home` |

## Storage (SD card)

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `sd [mount \| unmount \| ls \| cat <file> \| get <file> \| format yes \| probe]` | S3 | SD card: info, mount, list, show, send, format, check wiring | `sd ls` |
| `webshare [start \| stop \| status]` | S3 | SD card over Wi-Fi: opens the access point and the web file browser and shows the network, the password and the address; details in [webshare](tools/webshare.md) | `webshare start` |

`sd get <file>` sends a file to the PC, read by `tools/sdget.py`. `sd probe` checks the slot
wiring when a card will not mount.

## Dual-board link

The link tool runs on both boards; the `c5*` helpers are used from the S3 (master).

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `link [info \| sleep \| wake]` | S3 + C5 | Link status (the speed, the frames that did not check out, how often the link is read); `info` asks the C5 about itself; `sleep`/`wake` power the C5 | `link info` |
| `c5 <command...>` | S3 | Run a console command on the C5 over the link | `c5 wifi scan` |
| `c5wifi` | S3 | Scan Wi-Fi on the C5 and fill the S3's table | `c5wifi` |
| `c5track <bssid> <ch> \| stop` | S3 | Track an access point's signal on the C5 | `c5track AA:BB:CC:DD:EE:FF 36` |
| `c5cap [channel] \| stop` | S3 | Capture on the C5, write the PCAP to the S3's SD card | `c5cap 36` |

## Display and user interface

On boards with a display (the S3), the [user interface](ui.md) adds:

| Command | Board | What it does | Example |
|---------|-------|--------------|---------|
| `screenshot` | S3 | Send the screen to the PC (read by `tools/screenshot.py`) | `screenshot` |
| `tap <x> <y>` | S3 | Simulate a tap on the screen | `tap 120 160` |
| `btn <up\|down\|ok\|back\|right>` | S3 | Simulate a joystick press | `btn right` |
| `joy` | S3 | Show for 15 s which joystick keys read pressed, with their pins (wiring check) | `joy` |
| `screen <name> \| menu` | S3 | Open a tool's screen by name, or the menu | `screen wifi` |
| `splash` | S3 | Show the splash screen again | `splash` |
| `bright [0-100]` | S3 | Show or set the display brightness, in % | `bright 60` |
| `touchcal` | S3 | Calibrate the touch screen | `touchcal` |
| `lcd [test \| id \| probe \| clock <MHz>]` | S3 | Display check: settings, colours, panel ID, wiring, SPI clock | `lcd test` |

- `lcd` with no argument shows the panel, SPI clock, pins, backlight and touch settings.
- `lcd test` shows plain colours, then labelled bars, until the screen is touched.
- `lcd id` reads the panel status, to tell whether it receives commands.
- `lcd probe` finds swapped or unconnected display wires; `reboot` afterwards.
- `lcd clock <MHz>` sets the display SPI clock from the next start; `0` restores the board default.

The `lcd` checks are explained on the [display page](hardware/display-2.8-spi.md#checks-from-the-console).

## Log

Log lines look like this:

```
[    12.345] I hal: esp32s3_nano: Wi-Fi 2.4 GHz, Bluetooth LE, PSRAM, native USB, antenna connector
```

Time since start in seconds, level (`E` error, `W` warning, `I` info, `D` debug), the part of the
firmware that wrote it, the message. `log debug` shows more detail; `log error` only problems.
