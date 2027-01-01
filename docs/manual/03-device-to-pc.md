[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 3 · From the device to the PC

Mantis can be used entirely on its own, but most of the radio tools **record to the SD card**, and
some of those files are meant to be finished on a computer — a capture opened in Wireshark, a
handshake tested against a wordlist, a wardrive put on a map. This part is the bridge: how to get
the files off the card, what each one is, and what to do with it.

## 3.1 Getting the files off the card

You do **not** have to take the card out. There are three ways, in order of convenience:

<p align="center"><img src="images/diagram-sd-to-pc.svg" alt="From the device to the PC: USB (sdget.py) or Wi-Fi (web file browser) to Wireshark, aircrack/hashcat, or a map" width="840"></p>

**Over Wi-Fi — the web file browser (nothing plugged in).** On the device, **Utilities → Web
Browser** (or **Share** on the SD card screen) turns the S3's Wi-Fi into a small access point with a
web page that lists the card. On a phone or PC, join the network shown on screen (for example
`Mantis-22CC`) with the password shown, then open `http://192.168.4.1/` in a browser. You can browse
folders, **download** files, delete them and format the card. The access point is password-protected
(a random number, one per device) and turns itself off after five minutes if nobody connects. Full
details: [webshare](09-utilities.md#sd-card-over-wi-fi).

<p align="center"><img src="../images/web-file-browser.png" alt="The web file browser: the space used, the folder open, files with Get and delete, and Format" width="680"></p>

**Over USB — `sdget.py` (one file).** With the cable on the S3's console port, on the PC:

```sh
python tools/sdget.py COM9 /mantis/cap-20261206-023045.pcap      # Linux: /dev/ttyACM0
saved cap-20261206-023045.pcap: 730901 bytes in 1.7 s, CRC D23EFE58 ok
```

The file travels as text with a CRC-32 (a damaged transfer is retried), about 400 KB/s. The script
needs `pyserial`. `sd ls /mantis` in the console lists what is there first.

**The card itself.** You can also power the device down, take the card out and read it in a card
reader. Always **unmount** first (`sd unmount`, or power off) so no file is left half-written.

> The `tools/` folder holds the PC-side helpers used in this manual: `sdget.py` (copy a file),
> `settime.py` (set the clock, §[10.5](10-system.md#105-clock)), `screenshot.py` (grab the screen).
> They need Python with `pyserial` (and `Pillow` for screenshots).

## 3.2 What is on the card

Everything the tools record lives under **`/mantis`**. In the folder itself are the Wi-Fi and
Bluetooth scans and captures; each module has a sub-folder:

| File / folder | Written by | What it is |
|---------------|-----------|------------|
| `cap-<date>-<time>.pcap` | [Monitor capture](04-wifi.md#packet-monitor), [deauth handshake](04-wifi.md#deauth-and-handshake-capture) | Raw frames with a radiotap header — open in **Wireshark** |
| `handshakes-<date>-<time>.hc22000` | [Handshakes (EAPOL)](04-wifi.md#handshakes-eapol--pmkid) | WPA handshakes/PMKIDs in **hashcat 22000** format |
| `alerts.csv` | [Monitor](04-wifi.md#packet-monitor) | The attack alerts, with time, channel, addresses and name |
| `wifi-*.csv`, `stations-*.csv`, `probes-*.csv`, `ble-*.csv` | the scanners (**Save**) | Snapshots of a scan list |
| `wardrive/wardrive-*.csv`, `wardrive/poi.csv` | [Wardrive](04-wifi.md#wardrive) | Access points with GPS position, **WiGLE** format |
| `lora/*.csv`, `lora/*.txt` | the [LoRa tools](08-lora.md) | Sniffer, Waterfall, Logger, Range test, Beacon and chat logs |
| `nfc/*.bin`, `nfc/*.txt`, `nfc/keys.txt` | [NFC](07-modules.md#74-nfc) | Tag dumps (raw and readable) and your MIFARE key list |
| `ir/*` | [Infrared](07-modules.md#75-infrared) | The remotes learned |
| `subghz/*.sub` | [Sub-GHz](07-modules.md#76-sub-ghz) | The saved sub-GHz signals |
| `nrf24/sniff-*.txt` | [MouseJack capture](07-modules.md#73-mousejack) | 2.4 GHz dongle packets |

Each tool's chapter says exactly what its files hold.

## 3.3 Open a capture in Wireshark

A `.pcap` from the [packet monitor](04-wifi.md#packet-monitor) opens directly in
[Wireshark](https://www.wireshark.org/). Because Mantis writes a **radiotap** header, each frame
carries its channel and signal:

- the frame list shows 802.11 management (beacons, probes), control and data frames;
- **Frequency/Channel** and **Signal strength (dBm)** are in the radiotap section of each frame;
- useful display filters: `wlan.fc.type_subtype == 0x08` (beacons), `eapol` (handshake frames),
  `wlan.fc.type_subtype == 0x0c` (deauthentication).

Remember a capture on a busy channel holds **everyone's** frames; on open networks the data is
readable. Keep only what you need and delete the rest.

## 3.4 Audit your own Wi-Fi password

A captured handshake lets you test, **offline and on your own network**, whether the password resists
guessing. The handshake never reveals the password — you try candidate passwords against it.

Mantis writes handshakes two ways:

- **hashcat 22000** — from the [Handshakes tool](04-wifi.md#handshakes-eapol--pmkid)
  (`/mantis/handshakes-*.hc22000`). Feed it to hashcat directly:

  ```sh
  hashcat -m 22000 handshakes-20261206-120000.hc22000 wordlist.txt
  ```

- **PCAP** — from the [deauth handshake capture](04-wifi.md#deauth-and-handshake-capture)
  (`/mantis/cap-*.pcap`). Open it in Wireshark, or test it with aircrack-ng:

  ```sh
  aircrack-ng -w wordlist.txt cap-20261206-031234.pcap
  ```

  (or convert it to 22000 with `hcxpcapngtool` and use hashcat, which is much faster on a GPU).

If hashcat/aircrack finds the password, it was in your wordlist — a sign to choose a longer,
less-guessable one. This is only legal on **your own** network (or one you are authorized in writing
to test).

## 3.5 Put a wardrive on a map

The [wardrive](04-wifi.md#wardrive) log is a **WigleWifi-1.4 CSV**: one row per access point with its
BSSID, name, security, channel, signal and GPS position. Two things to do with it:

- **Upload it to [wigle.net](https://wigle.net)** — it imports the format directly and adds your
  sightings to the map (and your own account's stats).
- **Open it in any mapping tool** — it is a plain CSV with `latitude`/`longitude` columns, so a
  spreadsheet, QGIS, or a quick script plots it. The `poi.csv` file holds the points of interest you
  marked.

Use the GPS **exclusion zones** (set around home, for instance) so those places are never written to
the file — see [GPS](07-modules.md#71-gps).

## 3.6 The LoRa CSVs

The [LoRa tools](08-lora.md) write CSVs under `/mantis/lora` that open in a spreadsheet or a mapping
tool:

- **Waterfall** `band-*.csv` — the signal in dBm of each frequency bin over time: a heat-map of the
  band.
- **Logger** `log-*.csv` — activity and decoded packets with the GPS position as you move: the
  wardriving model for 868 MHz, ready to map where a network is heard.
- **Range test** `range-*.csv` and **Beacon** `beacon-*.csv` — signal both ways, distance and the
  beacons missed: a coverage map of a LoRa link.
- **Sniffer** `<label>.txt` and **Messaging** `chat-*.txt` — the packets captured and the chat log.

Each has a header row naming its columns; the LoRa chapter describes them.

## 3.7 NFC dumps, sub-GHz signals, 2.4 GHz captures

These files are mostly for **reuse on the device**, but they are readable on a PC too:

- **NFC** (`/mantis/nfc`) — each tag is a raw `.bin` and a readable `.txt` (the identity, the sectors
  read, any NDEF, and a hex+ASCII table). `keys.txt` is your own MIFARE key list, one 12-hex key per
  line, which you can edit on the PC. Load a saved dump back with **View → Load saved dump** to
  re-write or emulate it.
- **Sub-GHz** (`/mantis/subghz`) — each saved signal is a small text `.sub` file: the frequency, then
  the raw on/off timings. Replay it from **Saved signals**.
- **MouseJack** (`/mantis/nrf24`) — the captured dongle packets, each with its channel, address and
  raw bytes.

---

◀ Previous: [2 · Behind the scenes](02-concepts.md) · [Manual index](README.md) · Next: [4 · Wi-Fi](04-wifi.md) ▶
