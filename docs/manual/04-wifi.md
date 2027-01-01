[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 4 · Wi-Fi

The largest interface: eighteen tools across 2.4 **and** 5 GHz (with the ESP32-C5; a standalone S3
covers its own 2.4 GHz). Almost all only **listen** — the two in **Attack** transmit, and are marked.
The menu groups them as **Scan** (reconnaissance), **Attack**, and **Defense**.

> On the two-board device every Wi-Fi tool runs on the **C5** and the S3 shows it, so the scans,
> monitor, handshakes and attacks reach **5 GHz** as well as 2.4. The C5's radio does one job at a
> time: starting one Wi-Fi tool stops another that was using the radio.

The scanners all share one look — a list with **▲▼** to page, **Pause/Scan**, and **Save** to write
the list to the SD card. Tap a row for its details.

## 4.1 Scan

### Wi-Fi scanner

The starting point: the access points around, with name, BSSID, channel, signal, security and
standards. **Passive** — it listens only for the beacons every access point broadcasts, and never
sends a probe, so the networks do not see it. It keeps a table of up to 200, with the last and best
signal and when each was heard; a hidden network shows as *(hidden)*.

- **Screen:** **Wi-Fi** in the menu. Tap a row for the full detail (band, best signal, WPS, first/last
  heard). Signal guide: −50 very strong, −70 good, −85 weak, −95 at the limit.
- **Console `wifi`:** `wifi scan` (one pass), `wifi start`/`stop`, `wifi save`, `wifi clear`,
  `wifi dwell [ms]` (listening time per channel, 50–1500, default 150 — longer finds weak networks).
- **File:** `/mantis/wifi-<date>-<time>.csv`.

### Devices

The **client devices** around (phones, laptops, smart things), not the access points — their signal,
the network each is joined to, and the networks each is **looking for**. Passive. Many phones use a
**random MAC** for privacy (marked as such); a device with a fixed MAC is shown with its maker. Walk
around and a device's signal rises as you near it — a way to locate one.

- **Screen:** **Devices** (Wi-Fi → Scan). Tap a device for its detail.
- **Console `stations`:** `stations scan`/`start`/`stop`/`save`/`clear`.

> A device's presence and the networks it remembers are **personal data** — see
> [Responsible use](11-responsible-use.md).

### Probe requests

The networks the devices around are **looking for**. When a phone searches for a network it remembers
it broadcasts a *probe request* with the name; this lists them, with how many devices asked and the
signal — revealing where a device's owner has been. Recent phones mostly send **broadcast** probes
with no name (counted as *no name — scanning*); named ones come from older devices or a phone with its
Wi-Fi settings open. See the concept in [2.2](02-concepts.md#22-the-wi-fi-handshake-eapol-and-pmf).

- **Screen:** **Probes** (Wi-Fi → Scan). **Console `probes`:** `scan`/`start`/`stop`/`save`/`clear`.

### Channels

A congestion map of the 2.4 GHz band, and which channel to use. The 2.4 GHz channels overlap
(only **1, 6 and 11** do not), so the tool counts the access points on each, weighs the overlap, and
points to the freest of 1/6/11. Passive — a filtered view of the scanner.

- **Screen:** **Channels** (Wi-Fi → Scan) — a bar per channel, the best in the accent colour.
- **Console `channels`:** `channels`, `channels start`/`stop`.

### Hidden SSIDs

Reveals the names of **hidden** networks. A hidden network beacons with an empty name, but the name
still travels in the clear when a device probes it by name or joins it; this watches those frames and
fills the name in. Passive. A name shows only once some device uses the network. A hidden SSID is not
a security measure — it leaks the moment the network is used.

- **Screen:** **Hidden SSIDs** (Wi-Fi → Scan). **Console `hidden`:** `hidden`, `start [ch]`, `stop`,
  `clear`.

### Locate

Find one access point **physically**: it locks on the network's channel and shows its signal on a
large meter. Walk around — the number rises as you get closer, with a word (Very close … Far) and an
arrow. A directional antenna makes it sharper. Passive.

- **Screen:** **Locate** (Wi-Fi) — pick a network, then the meter. **Console `locate`:**
  `locate <bssid>`, `locate`, `locate stop`.

### Signal timeline

Watches one access point's signal over ~30 seconds and draws it as a line — steady, drifting or
fading — while you move the device, check an antenna or watch a link. Locks on the channel (does not
hop). Passive.

- **Screen:** **Signal** (Wi-Fi → Scan) — pick a network; the graph shows now / min / max / avg.
- **Console `signal`:** `signal <bssid>`, `signal`, `signal stop`.

### WPS audit

Lists the access points that leave **WPS** on. WPS lets a device join without the passphrase, and its
8-digit **PIN** method is a known weak point (guessable offline), so it is worth knowing which access
points advertise it. Passive — it reads the WPS flag from the beacons; it does **not** test the PIN.
The fix is on the router: turn WPS (or at least its PIN) off.

- **Screen:** **WPS** (Wi-Fi → Scan). **Console `wps`:** `wps`, `wps start`/`stop`.

### Network (link info & port scan)

**Joins** a Wi-Fi network you own, reads what it handed you (address, gateway, subnet, DNS), and
**port-scans one host** (the gateway by default) for common services. It scans one host well rather
than sweeping the subnet; it does not log in or change anything.

- **Screen:** **Network** (Wi-Fi → Scan) — **Scan** joins and scans the gateway, **Rescan**, **Leave**.
  Set the network in System → Updates (the network button) or the console.
- **Console `netscan`:** `netscan net <ssid> <pass>` (save + join), `netscan scan [ip]`,
  `netscan join`/`leave`/`forget`.

> Joins a network and connects to a host — **your own network, or one you may test.**

### LoopMax finder

Finds SmartiLab [LoopMaxPro](https://smartilab.it) devices around — in access-point mode (passive, by
their `LoopMax-XXXX` name) and on your network (by the mDNS service `_loopmaxpro._tcp`, after Mantis
**joins** a network you give it). It only lists.

- **Screen:** **LoopMax** (Wi-Fi → Scan) — **Scan** (AP mode), **LAN** (mDNS on the saved network).
- **Console `loopmax`:** `loopmax ap`, `loopmax net <ssid> <pass>`, `loopmax browse`.

### Wardrive

Logs the access points around, each **tagged with the GPS position and time**, to a WiGLE CSV — then
you put it on a map to see where networks are. Needs Wi-Fi, a GPS fix and an SD card. Passive; nothing
is logged until the GPS has a fix, so no access point is ever written without a position.

- **Exclusion zones** keep places (like home) out of the file: inside a zone nothing is logged. They
  belong to the GPS, shared with the [LoRa Logger](08-lora.md#logger). **Points of interest** mark the
  current position to a separate file.
- **Screen:** **Wardrive** (Wi-Fi → Scan) — **POI** marks a point, **Zones** opens the exclusion zones.
- **Console `wardrive`:** `wardrive`, `wardrive stop`, `wardrive poi [label]`; zones with `gps zone`.
- **Files:** `/mantis/wardrive/wardrive-*.csv` (WigleWifi-1.4) and `poi.csv`. Map them — see
  [3.5](03-device-to-pc.md#35-put-a-wardrive-on-a-map).

## 4.2 Attack

> **These two transmit.** Use them only on **your own** network, or one you are authorized **in
> writing** to test. On any other network it is illegal in most countries. Read
> [Responsible use](11-responsible-use.md).

### Deauth and handshake capture

Sends 802.11 **deauthentication** frames to **one** access point you pick from the scanner table — so
you always know what you are pointing at. There is no "deauth every network" mode and no jamming. Two
legitimate uses on your own network:

- **PMF / 802.11w test** — a network with Protected Management Frames **ignores** deauth. If your
  devices drop, PMF is off and should be on; if nothing happens, you are protected.
- **Handshake capture** — the deauth makes a device **reconnect**, and the four-way
  [WPA handshake](02-concepts.md#22-the-wi-fi-handshake-eapol-and-pmf) of the reconnection is caught
  and saved, to audit your own password offline. A deauth works only on WPA2/open; WPA3 and PMF ignore
  it.

<p align="center"><img src="../images/ui-deauth.png" alt="Deauth screen: the target network and the confirmation" width="200"></p>

- **Screen:** **Deauth** (Wi-Fi → Attack) — tap your network, confirm, then **Deauth 10 s** or
  **Capture handshake**. Leaving the screen stops it.
- **Console:** `deauth <bssid>` (10 s), `deauth <bssid> <client>`, `deauth <bssid> <seconds>`,
  `deauth stop`; `handshake <bssid> [kick s]` (kick, then capture to the card).
- **File:** the handshake capture is `/mantis/cap-*.pcap`. Audit it with aircrack-ng/hashcat —
  [3.4](03-device-to-pc.md#34-audit-your-own-wi-fi-password).

### Handshakes (EAPOL / PMKID)

The **passive** companion to deauth: it listens for the EAPOL-Key frames of the four-way handshake and
for **PMKIDs**, and saves them in **hashcat's 22000** format. It never transmits — it just waits for a
device to join. A PMKID alone, or the M1+M2 of a handshake, is enough to test a password offline. The
network name is part of the hash, so run `wifi scan` first. Staying on one channel (`eapol start
<ch>`) is more reliable than hopping, since the four frames pass in a tenth of a second. On the C5 it
hears **5 GHz** handshakes — a headline capability.

- **Screen:** **Handshakes** (Wi-Fi → Attack) — each row is a capture (PMKID / full / partial), tap
  for detail; **Save** writes the file.
- **Console `eapol`:** `eapol start [channel]`, `eapol`, `eapol save`, `eapol stop`, `eapol clear`.
- **File:** `/mantis/handshakes-<date>-<time>.hc22000` → `hashcat -m 22000`.

## 4.3 Defense

### Packet monitor

Shows the Wi-Fi traffic on every channel, **watches it for attacks**, and records it to the card for
Wireshark. The radio is put in [promiscuous mode](02-concepts.md#21-how-a-radio-listens-promiscuous-mode-and-channel-hopping)
and hops the channels, counting frames by kind (management, control, data). On the C5 it watches one
**band** at a time — 2.4 GHz (channels 1–13) or 5 GHz (36–165).

<p align="center"><img src="../images/ui-monitor.png" alt="Packet monitor: a bar per channel, frames per second, alerts" width="200"></p>

**Attack detection** (see [2.4](02-concepts.md#24-fake-networks-evil-twin-karma-and-the-floods)):

| Alert | What it catches |
|-------|-----------------|
| **Deauth flood** | a burst of deauth/disassoc frames knocking devices off a network |
| **Evil twin** | the same name announced open by one AP and protected by another |
| **Karma AP** | one AP answering to 4+ different names |
| **Beacon flood** | 30+ new access points within 10 seconds |

Alerts appear on screen (the header turns red), in the log, and in `/mantis/alerts.csv`. Mantis only
**detects**; it never makes these.

**Capture** (`capture start`, or **Rec**) records every frame to `/mantis/cap-<date>-<time>.pcap` with
a [radiotap header](02-concepts.md#23-the-capture-file-pcap-and-radiotap). It keeps the first 512 bytes
of each frame by default (`capture snap 128` = headers only, `2346` = whole frames). On the two-board
device **Rec** captures the **handshake (EAPOL) only** (the link is too slow for a full capture; this
works on 5 GHz too).

- **Screen:** **Monitor** (Wi-Fi → Defense) — the band buttons switch 2.4/5 GHz, **Rec** starts a
  capture. Tap the alert count (or the red header) for the list.
- **Console:** `monitor`, `monitor start [channel]`, `monitor band <1|2>`, `monitor alerts`,
  `monitor stop`; `capture start [channel]`, `capture`, `capture stop`, `capture snap <bytes>`.
- **Files:** `/mantis/cap-*.pcap`, `/mantis/alerts.csv`. Open the capture in Wireshark —
  [3.3](03-device-to-pc.md#33-open-a-capture-in-wireshark).

### Evil twin

A steady, named list of access points that **impersonate a network by its name** — the detector side
of the monitor's evil-twin alert. Passive; it groups the scanner's access points by name and reports a
mismatch, with a confidence:

| Finding | Confidence |
|---------|------------|
| Open copy of a protected network | **High** `[!!]` |
| Weaker security than its twin (WEP/WPA vs WPA2) | Medium `[! ]` |
| Several APs share a name, same security | Low `[ i]` — usually a mesh |

The first two are strong signs, because a real mesh uses the **same** security on every access point.
On the C5 it compares across **2.4 and 5 GHz**.

- **Screen:** **Evil Twin** (Wi-Fi → Defense) — tap a row for the suspect and the genuine AP.
- **Console `eviltwin`:** `eviltwin`, `eviltwin start`/`stop`.

### Honeypot

Puts up an **open** access point with **Mantis's own name** (`Mantis-XXXX`) and logs which devices
connect — a defensive decoy to see who auto-joins open networks on your own turf. It is **not** an evil
twin: it copies no real network, serves no page, and asks for nothing; it records only the address of a
device that joins.

- **Screen:** **Honeypot** (Wi-Fi → Defense) — **Start decoy**, the list of devices, **Stop**.
- **Console `honeypot`:** `honeypot start`, `honeypot`, `honeypot stop`, `honeypot clear`.

### Pwnagotchi detector

Finds [Pwnagotchi](https://pwnagotchi.ai/) units nearby — small devices that collect WPA handshakes.
They announce themselves in beacons with a custom element (ID 222) carrying a JSON with the unit's
name, version and handshake count; this reads those, so you know a handshake-collector is in range.
Passive. The defence against one collecting **your** handshakes is PMF and a strong passphrase.

- **Screen:** **Pwnagotchi** (Wi-Fi → Defense) — tap a unit for its totals and address.
- **Console `pwnagotchi`:** `pwnagotchi`, `pwnagotchi start [channel]`, `pwnagotchi stop`, `clear`.

---

◀ Previous: [3 · From the device to the PC](03-device-to-pc.md) · [Manual index](README.md) · Next: [5 · Wired LAN](05-wired-lan.md) ▶
