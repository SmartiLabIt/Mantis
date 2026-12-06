# Serial console

Every Mantis board has a text console on its USB port. It is the way to control Mantis before the
display arrives, and it stays available afterwards for automation and debugging.

## Opening the console

Connect the board, then:

```sh
pio device monitor          # 115200 baud
```

Any serial terminal works (PuTTY, screen, minicom, the Arduino serial monitor): 115200 baud,
8 data bits, no parity, 1 stop bit. Press Enter: the prompt `mantis>` appears.

## Typing commands

- A command is a line of words separated by spaces: `log debug`.
- Command names are not case-sensitive: `INFO` is the same as `info`.
- Group words that contain spaces with double quotes: `ssid "My Home Wi-Fi"`.
- Inside quotes, `\"` is a quote and `\\` a backslash.
- Backspace deletes the last character. Lines up to 160 characters, at most 12 words.
- Messages from the log may appear while you type: the line you are typing is not lost.

## Built-in commands

| Command | What it does |
|---------|--------------|
| `help` | Lists all the commands with a short description |
| `help <command>` | Shows the arguments and the description of one command |
| `version` | Firmware version, commit, build date and board |
| `tools` | Lists the tools, their group and whether this board can run them |
| `log` | Shows the log level |
| `log <level>` | Sets the log level: `error`, `warn`, `info` (default) or `debug`; the first letter is enough |
| `reboot` | Restarts the device |

Tools add their own commands; each tool page in [tools/](tools/README.md) lists them.

| Command | Tool | What it does |
|---------|------|--------------|
| `wifi [scan\|start\|stop\|save\|clear\|dwell [ms]]` | [wifiscan](tools/wifiscan.md) | Wi-Fi networks around, passive scan |
| `stations [scan\|start\|stop\|save\|clear]` | [stations](tools/stations.md) | Wi-Fi client devices around, what they join and look for |
| `locate <bssid>\|stop` | [locate](tools/locate.md) | Find an access point by its signal |
| `probes [scan\|start\|stop\|save\|clear]` | [probes](tools/probes.md) | Networks the devices around are looking for |
| `ble [scan [s]\|start\|stop\|save\|clear]` | [blescan](tools/blescan.md) | Bluetooth LE devices and trackers around, passive scan |
| `monitor [start [ch]\|stop\|hop\|channel <n>\|alerts\|clear]` | [monitor](tools/monitor.md) | Wi-Fi traffic per channel and attack alerts |
| `capture [start [ch]\|stop\|snap <bytes>]` | [monitor](tools/monitor.md#capture) | Wi-Fi frames to the SD card, PCAP for Wireshark |
| `honeypot [start\|stop\|clear]` | [honeypot](tools/honeypot.md) | A decoy access point that logs who connects |
| `deauth <bssid> [client] [seconds]\|stop` | [deauth](tools/deauth.md) | Deauthentication of one network you own or may test |
| `handshake <bssid> [kick s]` | [deauth](tools/deauth.md) | Kick the clients and capture the WPA handshake |
| `info` | [sysinfo](tools/sysinfo.md) | Chip, memory, radios, uptime, time, battery and firmware |
| `board` | [sysinfo](tools/sysinfo.md) | Board profile: capabilities and reserved pins |
| `sd [mount\|unmount\|ls\|cat <file>\|get <file>\|format yes\|probe]` | [storage](tools/storage.md) | SD card: information, mount, list, show, send, erase files, check the wiring |
| `time [set ...\|zones\|zone <n\|TZ>]` | [clock](tools/clock.md) | Date and time: show, set, time zone |
| `battery [test]` | [power](tools/power.md) | Battery voltage and level; `test` checks the wiring of the divider |
| `i2c` | [i2c](tools/i2c.md) | Devices on the I2C bus |

On boards with a display, the [user interface](ui.md) adds:

| Command | What it does |
|---------|--------------|
| `screenshot` | Sends the screen to the PC (read by `tools/screenshot.py`) |
| `tap <x> <y>` | Simulates a tap on the screen |
| `splash` | Shows the splash screen again |
| `bright [0-100]` | Shows or sets the display brightness, in % |
| `touchcal` | Calibrates the touch screen |
| `lcd` | Display settings: panel, SPI clock, pins, backlight, touch |
| `lcd test` | Plain colours, then bars labelled with their colour, until the screen is touched |
| `lcd id` | Reads the status of the panel: tells whether it receives the commands |
| `lcd probe` | Finds swapped or unconnected display wires; `reboot` afterwards |
| `lcd clock <MHz>` | SPI clock of the display, from the next start; `0` for the board default |

The `lcd` checks are explained on the [display page](hardware/display-2.8-spi.md#checks-from-the-console).

## Log

Log lines look like this:

```
[    12.345] I hal: esp32s3_nano: Wi-Fi 2.4 GHz, Bluetooth LE, PSRAM, native USB, antenna connector
```

Time since start in seconds, level (`E` error, `W` warning, `I` info, `D` debug), the part of the
firmware that wrote it, the message. `log debug` shows more detail; `log error` only problems.
