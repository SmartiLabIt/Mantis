[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 7 · Modules

The **Modules** interface gathers the add-on radios and sensors: **GPS**, the **nRF24** 2.4 GHz radio
(scan and MouseJack), **NFC**, **Infrared** and **Sub-GHz**. (LoRa is large enough to have its own
[Part 8](08-lora.md); the Storage, Battery, Display and Clock pages that also live under Modules are in
[Utilities](09-utilities.md) and [System](10-system.md).)

> **Which board, and the shared bus.** GPS, NFC and Infrared are on the **S3** and run independently.
> The **nRF24** and **Sub-GHz** (CC1101) radios are on the **C5**, sharing one SPI bus with the W5500
> Ethernet and the LoRa radio — so those radios and the wired tools are **mutually exclusive**: opening
> one takes the bus from whatever had it.

Some of these tools **transmit** (MouseJack injection, IR replay, Sub-GHz replay) or **act on a tag**
(NFC write/clone/emulate) — marked below, for your own equipment only. See
[Responsible use](11-responsible-use.md).

## 7.1 GPS

Reads the **u-blox NEO-6M** module and shows the fix: position, altitude, speed, satellites in view and
used, and **UTC** time. The module streams NMEA sentences over a UART; Mantis keeps the latest fix. A
**first fix from cold** can take a few minutes even under a clear sky while the module downloads the
satellites' orbit data — keep it still, antenna to the sky; later fixes are quick because the module's
backup cell keeps that data.

The GPS is also a **time source** (set the clock from it) and the keeper of the **exclusion zones**.

### Exclusion zones

A zone is a centre, a radius and a name ("Home", "Office"), kept on the device (up to 4). Inside any
zone, the tools that record a position **leave it out** — [Wardrive](04-wifi.md#wardrive) logs nothing
there and the [LoRa Logger](08-lora.md#logger) writes its rows without a position. The zones panel shows
whether you are inside a zone and lists them by name with their **distance** (never the coordinates, so
a screenshot never reveals where they are).

- **Screen:** **GPS** (Modules → GPS) — **Set clock** (with a fix), **Zones** (Add here / Delete /
  Rename / Delete all). The same panel opens from Wardrive and the LoRa Logger.
- **Console `gps`:** `gps`, `gps time` (set clock), `gps sleep`/`wake`, `gps raw`,
  `gps zone here [m] [name]`, `gps zone del <n>`, `gps zone clear`.

> **Interference note:** the GPS signal is weak; the W5500's clock has a harmonic near the GPS
> frequency, so Mantis keeps the W5500 in reset unless a wired tool is in use. Wired work and a GPS fix
> do not usually happen together (one indoors, one outdoors).

## 7.2 nRF24

Sweeps an **nRF24L01+** across its 126 channels and shows where the 2.4 GHz band is busy — Wi-Fi,
Bluetooth, drones, wireless mice and keyboards, not only Wi-Fi. It measures **energy, not packets**: a
steady carrier stands up as a bar, but it cannot tell who emits (see
[2.6](02-concepts.md#26-the-24-ghz-side-energy-enhanced-shockburst-and-mousejack)). It maps channels to
the overlapping Wi-Fi channels so you can see where Wi-Fi sits.

**Jammer detection:** a broadband jammer lights up most of the band at once (unlike Wi-Fi/BLE, which
cluster); when a large fraction of channels is active at a high level, the screen shows a red
**JAMMER?** warning.

- **Screen:** **Scan** (Modules → nRF24 → Scan) — a bar per channel, the busiest marked.
- **Console `nrf24`:** `nrf24`, `nrf24 stop`, `nrf24 probe [n]` (or `c5 nrf24 …` on the C5).

## 7.3 MouseJack

> **Injection transmits — your own hardware only.**

Detects the 2.4 GHz **nRF24 dongles** of wireless mice and keyboards, **captures** their packets, and
can **inject** keystrokes into a vulnerable one. It puts the radio in promiscuous mode and keeps only
the 32-byte candidates whose **CRC** checks out — the filter that turns radio noise into a list of real
dongles (Enhanced ShockBurst). **MouseJack** is the flaw where many dongles accept **unencrypted
keystroke** frames, so a nearby radio can type into the computer; injection is blind, best-effort, and
patched dongles refuse it.

- **Screen:** **Mousejack** (Modules → nRF24 → Mousejack) — tap a dongle, then **Inject** (type on the
  keyboard) or **Capture** (record to the card).
- **Console `mousejack`:** `mousejack`, `mousejack stop`, `mousejack inject <addr> <ch> <text>`.
- **File:** `/mantis/nrf24/sniff-*.txt` (captured packets with channel, address, raw bytes).

## 7.4 NFC

> **Write, clone and emulate act on a tag — your own tags and cards only.**

Reads, dumps, edits, clones, writes, formats and emulates **13.56 MHz** contactless tags with a
**PN532** reader (see [2.8](02-concepts.md#28-nfc--rfid-at-1356-mhz-uid-keys-ndef-emulation)): MIFARE
Classic, MIFARE Ultralight / NTAG, and the UID of ISO 14443-4 smartcards. It does **not** read 125 kHz
tags or magnetic-stripe cards.

- A tag answers with its **UID** and a code that names its type. **MIFARE Classic** sectors are locked
  by **keys**: Mantis tries a dictionary of well-known keys and you can add your own
  (`/mantis/nfc/keys.txt`, or **+Key** on a dump) — known keys only, no cracking attack.
- **NTAG / Ultralight** often hold an **NDEF** message (a URL or text); Mantis reads and writes those.
- **Bank cards** (ISO 14443-4): only the **UID** is read — the payment data is cryptographically
  protected and **cannot** be cloned, by design.
- **Emulation:** an NTAG dump is emulated in full (a phone reads the real content); a MIFARE Classic can
  only present its UID. **Cloning** writes a dump onto a blank/"magic" card.

- **Screen:** **NFC** (Modules → NFC) — present a tag for its UID, type and NDEF, then **Dump**, **View**
  (hex/ASCII, editable, **+Key**), **Write** (clone / write dump / NDEF URL / NDEF text / format /
  password / load saved dump) and **Emul**.
- **Console `nfc`:** `nfc`, `nfc dump`, `nfc clone`, `nfc write`/`format`, `nfc key <hex>`/`keys`,
  `nfc url <u>`/`text <t>`, `nfc ndef`, `nfc emulate`, `nfc list`.
- **Files:** `/mantis/nfc/*.bin` (raw) and `*.txt` (readable), `keys.txt` (your key list).

## 7.5 Infrared

> **The emitter transmits — your own equipment.**

Receives and replays **infrared** remote signals with a 38 kHz receiver and a 940 nm LED — learn a
remote and play it back (TVs, air conditioners, set-top boxes). **Learn** captures the signal as a raw
mark/space timing list, so **any** remote works even when its protocol is unknown; **Send** replays it,
five times, the way a remote repeats on a key press. The IR parts are on the S3's GPIOs (no bus
contention), with roughly ten metres of range.

A full-width **Universal power-off** sweeps a built-in table of common TV power codes (a "TV-B-Gone") —
Samsung, LG, Sony and Philips today.

- **Screen:** **Infrared** (Modules → Infrared) — a live **activity** indicator (point any remote to
  check the wiring), then **Learn**, **Send**, **Save**, **Load**, **Clear**, **Universal power-off**.
- **Console `ir`:** `ir`, `ir learn`, `ir send`, `ir off`, `ir save <name>` (plus bench tools `ir dump`,
  `ir sendf <hz>`, `ir loop`).
- **Files:** `/mantis/ir/` (the remotes learned).

## 7.6 Sub-GHz

> **Replay transmits — your own remotes only.**

Listens below 1 GHz with a **CC1101**, captures a simple remote and sends it back (see
[2.7](02-concepts.md#27-sub-ghz-remotes-ook-fixed-codes-and-why-replay-has-limits)). It reads **OOK**,
the modulation of simple remotes, and decodes the **EV1527 / PT2262** fixed-code families (it shows the
code and bit count); an unknown capture is kept and replayed as raw timings. Three screens under
**Modules → Sub-GHz**:

- **Read / Replay** — **Listen** (arm and wait for a key press, held close to the antenna), **Replay**
  (send it back), **Save** (name it to `/mantis/subghz`), **Freq** (step the common bands).
- **Frequency scan** — sweeps ten common bands and draws a bar per band; press the remote during the
  sweep and its band rises as the **peak**; **Use peak** jumps there to capture.
- **Saved signals** — browse the `/mantis/subghz` library; **Replay** or **Delete**.

**Limits:** OOK only (FSK remotes are not read); **fixed codes only** — a rolling-code remote (car keys,
recent gates) changes the code each press, so a replay does nothing and Mantis does not try to get
around it. The module and antenna are for **433 MHz**.

- **Console `subghz`** (on the C5, for the bench): `subghz`, `subghz freq <MHz>`, `subghz learn [ms]`,
  `subghz send`, `subghz dump`, `subghz probe`.
- **Files:** `/mantis/subghz/<name>.sub` (the frequency and raw on/off timings).

---

◀ Previous: [6 · Bluetooth LE](06-bluetooth.md) · [Manual index](README.md) · Next: [8 · LoRa](08-lora.md) ▶
