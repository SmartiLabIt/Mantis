[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 6 · Bluetooth LE

Seven tools for **Bluetooth Low Energy** — the scanner and two readers under **Scan**, and four
defensive tools under **Defense**. All are passive except the **GATT** explorer, which connects.

> **BLE, not classic Bluetooth.** The ESP32-S3 and C5 speak **Bluetooth LE** only. The name a phone
> shows in its Bluetooth settings ("Galaxy S23") is sent over **classic** Bluetooth, which Mantis does
> not have — so a phone usually appears by the random address of its BLE advertisements, without a
> name. Bluetooth runs on the **S3**.
>
> **Privacy.** Many devices, phones above all, change their BLE address every few minutes, so the same
> phone shows as several rows over time. The addresses and device names you capture are personal data —
> keep them to yourself. See [Responsible use](11-responsible-use.md).

## 6.1 Scan

### Bluetooth LE scanner

The starting point: the BLE devices around, from their **advertisements**. Passive — it never sends a
scan request, so devices cannot tell they were seen. A device's name appears only if it advertises one;
otherwise it is listed by maker, kind, services or address. It keeps a table of up to 128 with the last
and best signal.

It also **recognises trackers** and common device types from their advertisement data — AirTag / Apple
Find My, Samsung SmartTag, Tile, Chipolo, Google Find My (trackers, listed first in orange; *away from
owner* in red), plus AirPods, iBeacon, Eddystone, Fast Pair and the maker of many nameless devices. For
each device it also lists the 16-bit service UUIDs it advertises, which you can look up in the
Bluetooth SIG assigned numbers.

- **Screen:** **Bluetooth** in the menu. Tap a row for address, type, signal, tracker state, maker,
  kind, services and advertised power.
- **Console `ble`:** `ble scan [seconds]`, `ble start`/`stop`, `ble save`, `ble clear`.
- **File:** `/mantis/ble-<date>-<time>.csv`.

### Beacons

Decodes the **iBeacon** and **Eddystone** advertisements around — the two common beacon formats, where
a small transmitter announces an identity (and, for Eddystone, sometimes a URL) that apps use for
location and context. Passive; it reads what the beacon broadcasts (a URL is shown, **not** opened).

| Format | Carries |
|--------|---------|
| iBeacon | a 128-bit UUID, major & minor numbers, the measured power at 1 m |
| Eddystone-URL | a short URL |
| Eddystone-UID | a 10-byte namespace and a 6-byte instance |
| Eddystone-TLM | telemetry |

- **Screen:** **Beacons** (Bluetooth → Scan). **Console `beacon`:** `beacon`, `start`/`stop`, `clear`.

### GATT explorer

> **Connects — your own devices, or with authorization.**

Connects to one BLE device and lists its **GATT** tree — the services and characteristics a device
exposes (battery, device information, a vendor's own service), each characteristic with its properties
(`R` read, `W` write, `N` notify, `I` indicate…). It reads the **structure** only; it does not read or
change the values. Standard Bluetooth SIG UUIDs are named; a vendor's 128-bit UUID is shown in full.

- **Screen:** **GATT** (Bluetooth → Scan) — pick a device, it connects (a few seconds), lists the tree,
  disconnects.
- **Console `gatt`:** `gatt <address>`, `gatt` (last result).

## 6.2 Defense

These four are all **passive** and read the same scanner; they are the "is something watching or
spamming me?" side of Bluetooth.

### Trackers

Watches for Bluetooth **trackers that may be travelling with you** — an AirTag or similar slipped into a
bag or car. The scanner already marks trackers that advertise they are *away from their owner*; this
tool rates each by how long it has been around:

| Level | Meaning |
|-------|---------|
| **Following you?** `[!!]` | Away from its owner and heard steadily for ~5 minutes |
| **Lingering nearby** `[! ]` | Around for a while (~2 min), or separated but not yet for long |
| **Nearby** `[ i]` | A tracker is in range |

A scanner sitting still cannot prove a tracker is *moving* with you, so the high level is a prompt to
look, not a verdict — carry the device for a while and a real shadow stays while a neighbour's tag drops
away. The tracker's own maker has an app to find and disable one.

- **Screen:** **Trackers** (Bluetooth → Defense). **Console `tracker`:** `tracker`, `start`/`stop`.

### Tag Locate

The step after Trackers: lock onto one tracker and **walk toward it** with a large signal meter (the
Bluetooth version of the Wi-Fi [Locate](04-wifi.md#locate)). The number rises as you near it, with a
trend arrow and the best value so far. Passive — it never connects to or touches the tracker.

- **Screen:** **Tag Locate** (Bluetooth → Defense) — pick a tracker, then the meter.
- **Console `btlocate`:** `btlocate <address>`, `btlocate`, `btlocate stop`.

### Flipper detector

Finds [Flipper Zero](https://flipperzero.one/) devices nearby — over BLE a Flipper advertises the name
`Flipper <name>` while its Bluetooth is on and not connected to a phone. Passive; a best-effort
signature (a custom firmware can rename it). The signal helps you walk toward it.

- **Screen:** **Flipper** (Bluetooth → Defense). **Console `flipper`:** `flipper`, `start`/`stop`.

### BLE Spam detector

Detects **floods of fake BLE advertisements** — the pop-up spam some tools send to phones and watches
(Apple "Sour Apple" proximity pairing, Microsoft Swift Pair, Samsung pop-ups, Google Fast Pair). A
flood is a **churn** of many random addresses carrying the same vendor payload, so the signal is the
**number of distinct advertisers** in one vendor family seen recently:

| Count in one family | Level |
|---------------------|-------|
| up to 7 | None (a few real devices use these) |
| 8–15 | Possible |
| 16 or more | **Flood** |

A sudden "Flood" in one family, where there were none, is the mark of a spam tool. Mantis **detects**
this; making such a flood is on the list of things it [does not do](11-responsible-use.md).

- **Screen:** **BLE Spam** (Bluetooth → Defense) — a banner with the worst level, a row per family.
- **Console `blespam`:** `blespam`, `start`/`stop`.

---

◀ Previous: [5 · Wired LAN](05-wired-lan.md) · [Manual index](README.md) · Next: [7 · Modules](07-modules.md) ▶
