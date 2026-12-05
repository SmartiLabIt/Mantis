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
| `info` | [sysinfo](tools/sysinfo.md) | Chip, memory, radios, uptime and firmware |
| `board` | [sysinfo](tools/sysinfo.md) | Board profile: capabilities and reserved pins |

## Log

Log lines look like this:

```
[    12.345] I hal: esp32s3_nano: Wi-Fi 2.4 GHz, Bluetooth LE, PSRAM, native USB, antenna connector
```

Time since start in seconds, level (`E` error, `W` warning, `I` info, `D` debug), the part of the
firmware that wrote it, the message. `log debug` shows more detail; `log error` only problems.
