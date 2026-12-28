[Home](../../README.md) · [Documentation](../README.md)

# storage - SD card

Mounts the micro SD card and shows what is on it. The card holds the captures and logs of the radio
tools. Needs a board with an SD slot (capability `SD card`).
Source: [`src/tools/storage/storage.cpp`](../../src/tools/storage/storage.cpp),
driver [`src/drivers/sdcard.cpp`](../../src/drivers/sdcard.cpp).

## The card

- Format: **FAT32** (cards up to 32 GB) or **exFAT** (larger cards).
- Mounted at start. Mantis cannot tell when a card is inserted or removed: after inserting one,
  use `sd mount` or the **Mount** button of the SD card screen; before removing it, `sd unmount`,
  so that no file is left half written.

## Command `sd`

| Command | What it does |
|---------|--------------|
| `sd` | Card type, size, used and free space |
| `sd mount` | Mounts the card |
| `sd unmount` | Unmounts it: it can then be removed |
| `sd ls [folder]` | Lists a folder, the root if none is given |
| `sd cat <file>` | Shows a text file, such as a scan saved by a tool (first 16 KB) |
| `sd get <file>` | Sends a file to the PC, read by `tools/sdget.py` (below) |
| `sd format yes` | Formats the card: a new, empty FAT file system (`sd format` alone only says what it would do). The used space shows in MB too |
| `sd probe` | Checks the wiring: tries the four SD pins in every order and tells which one reaches the card |

The tools save their files in the folder `/mantis`: `sd ls /mantis` lists them.

## What is on the card

In `/mantis` itself, the scans and captures of the Wi-Fi and Bluetooth tools: `wifi-`, `ble-`,
`probes-` and `stations-` CSV files, the packet captures (`cap-*.pcap`) and the handshakes
(`handshakes-*.hc22000`). In a folder per module, the files of its tools:

| Folder | What |
|--------|------|
| `lora` | the LoRa recordings: Sniffer (`<label>.txt`), Waterfall (`band-*.csv`), Logger (`log-*.csv`), Messaging (`chat-<date>.txt`), Range test (`range-*.csv`), Beacon (`beacon-*.csv`) - see [lora](lora.md) |
| `wardrive` | the wardriving logs in WiGLE format, and the points of interest - see [wardrive](wardrive.md) |
| `nfc` | the card dumps and the keys file - see [nfc](nfc.md) |
| `ir` | the infrared remotes learnt - see [ir](ir.md) |
| `subghz` | the Sub-GHz signals saved - see [subghz](subghz.md) |
| `nrf24` | the 2.4 GHz packet captures of Mousejack (`sniff-*.txt`) - see [mousejack](mousejack.md) |

Each tool's page says what its files hold.

On the reference build, with a 512 MB card:

```
mantis> sd
  Type     SD
  Card     0.51 GB
  Files    0.00 GB of 0.51 GB used, 0.51 GB free
mantis> sd ls
  System Volume Information        <folder>
  LOGS.TXT                             257893 bytes
  2 items
```

## Copying files to the PC

The card can stay in the device, two ways:

- **Over Wi-Fi**, with nothing plugged in: **Utilities → Web Browser** (or **Share** on the SD card
  screen) opens an access point on the S3 and a web page to browse the card, download, delete and
  format from a phone or PC - see [webshare](webshare.md).
- **Over the USB cable**: `tools/sdget.py` asks for a file through the console and saves it on the PC.

```sh
python tools/sdget.py COM9 /mantis/cap-20261206-023045.pcap
saved cap-20261206-023045.pcap: 730901 bytes in 1.7 s, CRC D23EFE58 ok
```

The file travels as base64 text with its CRC-32: a file damaged on the way is asked again, up to
three times. About 400 KB a second over USB. The script needs `pyserial`.

## If the card is not found

`sd mount` answers "no card, or not readable" and the log shows `Card Failed! cmd: 0x00`: the
card does not answer at all. A card can be left in this state by an MCU reset with no power cycle, so
each mount first pulses the clock with the card selected (the SD power-up sequence) to bring it back
into SPI mode and then retries a few times; a card stuck only by a reset usually recovers on its own.
If it still fails, push it in until it clicks, then check the four `SD_` wires - a loose or dirty
contact is a hardware fault the firmware cannot work around. `sd probe` tells two swapped wires from a
wire with no contact:

```
mantis> sd probe
  trying the SD pins in every order (24), up to a minute...
  the card answers with SCK 7, MOSI 6, MISO 5, CS 17
```

If no order reaches the card, a wire has no contact or the card is not seated. A card that
answers but is not readable needs to be formatted as FAT32 or exFAT.

## Screen

**Modules → Storage → SD card** lists the card: the folder open and the space used at the top, then its
folders and files with their size; a tap on a folder opens it, the `..` row goes back, the arrows scroll.
**Erase** formats the whole card after a confirmation - a real format: a new, empty FAT file system, which also frees the space that deleting files cannot (clusters
left taken by writes cut short, such as a restart in the middle of a recording); **Share** opens the
[Web Browser](webshare.md). With no card mounted the screen says so and offers **Mount**, with the
result ("Mounted", or "No answer from the card"). While the card is shared over Wi-Fi the screen steps
aside ("Shared over Wi-Fi"). **Hex view**, next to it, reads a file in hexadecimal and ASCII.
