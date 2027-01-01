[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 8 · LoRa (868 MHz)

A Semtech **SX1262** long-range radio gives Mantis eleven tools on the **868 MHz** band — from watching
the air, through messaging between your own units, to joining the public meshes. They live under
**Modules → LoRa**, and fall into three groups: **passive** (receive only), **two-way on your own
devices**, and the three **mesh nodes**.

First read [2.9](02-concepts.md#29-lora-and-the-meshes-spreading-factor-sync-word-duty-cycle): to
*read* LoRa you must match the **frequency**, the **spreading factor (SF7–SF12)** and the **sync word**,
not just the frequency — which is why several tools **sweep** the spreading factors.

> **One radio, shared bus.** The SX1262 is on the **C5**, sharing one SPI bus with the W5500, nRF24 and
> CC1101 — so LoRa is **mutually exclusive** with the wired and 2.4 GHz/sub-GHz tools. And **one LoRa
> tool runs at a time**: leaving a screen stops it.

## The law of the band: duty cycle and power

Every tool that **transmits** (Messaging, Range test, Beacon, the mesh nodes, Reticulum's RNode) is
checked by the C5 before each send. It counts the airtime over a rolling hour **per sub-band** and
**refuses** a send that would break the limit, cuts the power to the sub-band's cap, and **listens
before it talks**:

| Sub-band | Duty cycle (airtime / hour) | Power cap |
|----------|-----------------------------|-----------|
| 865–868.6 MHz | 1 % (36 s) | 14 dBm |
| 868.7–869.2 MHz | 0.1 % (3.6 s) | 14 dBm |
| 869.4–869.65 MHz | 10 % (360 s) | 22 dBm (SX1262 max) |
| 869.7–870 MHz | 1 % (36 s) | 14 dBm |

This is why the messaging tools space their sends out, and why a tool will say "no airtime: wait N min".

## 8.1 Passive (receive only)

### Monitor

The look-around screen: **is this frequency alive, and on which SF?** It shows a live RSSI bar, the
noise floor / peak / busy line, and a **Signals (SF)** row — one cell per spreading factor, green where
packets decode with sync 0x12, amber where LoRa is in use but does not decode, outline where nothing is
heard. The **Freq** button cycles 868.1/868.3/868.5/869.525/915/433 MHz.

- **Console (C5):** `c5 lora scan [MHz] [secs] [BW] [sync]`.

### Sniffer

The **read-and-record** screen: it stays on one frequency, SF and sync word and captures every packet —
RSSI, SNR, length, payload, and whether the CRC checks out (green good, red bad). Set them to your
target, or to what the Monitor or Scanner found. **Rec** records to the card.

- **Buttons:** **Freq**, **SF** (7–12), **Sync** (0x12 private, 0x34 LoRaWAN, 0x2B Meshtastic), **Rec**.
- **Console (C5):** `c5 lora sniff [MHz] [SF] [BW] [secs]`.
- **File:** `/mantis/lora/<label>.txt`.

### Scanner

**Which LoRa networks are around?** It visits in turn the frequencies and bandwidths the **known
networks of a region** use (EU 868 / US 915 / EU 433: LoRaWAN, Meshtastic, MeshCore, Reticulum, Mantis),
listens at each with a channel-activity detection, and tells which network it heard — naming the preset
(*Meshtastic LongFast*, *MeshCore EU/UK Narrow*, *LoRaWAN*, *Reticulum RNS example*, *Mantis Messaging*).
Networks talk now and then, so leave it running a few minutes. A found pair's button opens the right
tool on those settings (Meshtastic, MeshCore, Reticulum, Messaging, or the Sniffer).

- **Buttons:** **Plan** (EU 868 / US 915 / EU 433), **Clear**.
- **Console (S3):** `lorascan`, `lorascan start`/`stop`, `lorascan plan [eu868|us915|eu433]`.

### Waterfall

**Where on the band does something transmit, and how often?** It steps the radio across a span reading
the RSSI — energy, any modulation, known or not — and draws a row a second: a live spectrum at the top,
then a waterfall coloured by how far each bin is over the noise floor. Tap to set a **marker**; **Zoom**
on it; **Mon** opens the Monitor on its frequency to find the SF; **Rec** records every row.

- **Buttons:** **868 / 915 / 433** (region), **Zoom / Full**, **Mon**, **Rec**.
- **Console (S3):** `loraband`, `loraband start`/`stop`, `loraband zoom <MHz>`, `loraband rec`.
- **File:** `/mantis/lora/band-<date>-<time>.csv` (each bin's dBm over time — a band heat-map).

### Logger

The **wardriving model** for 868 MHz: walk or drive with it, then put the file on a map to see where a
network is heard. It logs, with the **GPS position**, either the activity (in **Auto**, which SFs are in
use) or every packet (on a fixed SF). It respects the GPS [exclusion zones](07-modules.md#exclusion-zones).
The record is kept even without a fix, so it works indoors too.

- **Buttons:** **Freq**, **SF** (Auto / 7–12), **Sync**, **Start**.
- **File:** `/mantis/lora/log-<date>-<time>.csv` (UTC, position, RSSI/floor/busy, or per-packet RSSI/SNR/
  CRC/payload). Map it as for [wardriving](03-device-to-pc.md#36-the-lora-csvs).

## 8.2 Two-way (your own devices)

> These **transmit**, within the duty cycle. They talk on **your own channel** — a channel name, a key
> and a frequency — so only your units answer.

### Messaging

Short **encrypted text** between Mantis units, off-grid. Units read each other when they share the
**channel name**, **key** and **frequency**; the body is encrypted and authenticated with **AES-128-GCM**,
so another network sees an unreadable frame and cannot forge one. A message shows its state —
*sending / sent / delivered (−80 dBm) / no reply / no airtime: wait N min*. Default 868.5 MHz, SF9.

- **Screen:** the chat (cards, compose bar) with **Setup** (your name, channel, key, frequency).
- **Console (S3):** `msg`, `msg send <text>`, `msg chan <name> [key]`, `msg freq <MHz>`.
- **File:** `/mantis/lora/chat-<date>.txt`.

### Range test

**Ping and echo** between two units, to see how far the link goes and how strong it is both ways. Open
it on both; on the one you carry, **Start** sends pings at intervals, and each shows the reply time, how
the other unit hears you, how you hear it, the share answered, and the **distance** (real distance when
both have a GPS fix, else from the start point). Uses the Messaging channel; pick the SF (same on both).

- **Console (S3):** `range`, `range start`/`stop`, `range listen`, `range sf <7-12>`.
- **File:** `/mantis/lora/range-<date>-<time>.csv` (signal both ways, distance — a coverage map).

### Beacon

A **one-way** test beacon: leave a unit sending at a fixed place, carry another, and see how many
beacons arrive and how strongly — a coverage map of a LoRa link. Unlike the Range test nothing is
answered, so any number of units can listen. **Setup** sets the SF, power, interval and whether to send
the position.

- **Console (S3):** `lorabeacon`, `lorabeacon send`, `lorabeacon sf/power/every`, `lorabeacon rec`.
- **File:** `/mantis/lora/beacon-<date>-<time>.csv` (each beacon heard, missed count, RSSI, distance).

## 8.3 Mesh nodes

> Mantis takes part in these as an **ordinary node, under its own name** — it **never relays or repeats**
> other nodes' packets, never sends in another node's name, and keeps the duty cycle. It reads only the
> parts whose key it has. A **public channel is public**. See
> [Responsible use](11-responsible-use.md#115-lora-868-mhz).

### Meshtastic

A **Meshtastic** node on the device — the popular hobby mesh. It reads node info, positions, telemetry
and the **chat** of the channels whose key it has (the public channel `AQ==` and up to three of yours),
and it takes part: channel messages, **direct messages** encrypted with the pair's key and acknowledged,
its own node info and (optionally) position. Role CLIENT_MUTE (it never repeats). Default preset
**LongFast** (869.525 MHz, SF11, 250 kHz).

- **Screen:** **Nodes** (tap one → Message / Get key), **Chats** (the conversations), **Setup** (names,
  preset, position, power, your channels, Announce).
- **Console (S3):** `mesh`, `mesh send <text>`, `mesh dm <!id|name> <text>`, `mesh chan add <name> [key]`,
  `mesh preset <name>`.

### MeshCore

A **MeshCore** chat node — a newer mesh with signed node **adverts**. It reads the adverts (which fill the
node list), the public channel and the `#hashtag` or private channels whose key it has, and chats:
channel messages and **direct messages** with the returned path and the ack. It never repeats. Default
preset **EU/UK Narrow** (869.618 MHz, SF8, 62.5 kHz).

- **Screen:** **Nodes**, **Chats**, **Setup** (name, preset, position, power, Channels, Traffic, Advert /
  Flood it).
- **Console (S3):** `meshcore`, `meshcore send <text>`, `meshcore dm <name> <text>`, `meshcore advert`.

### Reticulum

**Reticulum on LoRa**, two ways. As a **reader** it lists the **destinations** announced on a Reticulum
network (checking each announce's Ed25519 signature — *signed* or *not verified*) and its traffic. As an
**RNode** it becomes the **LoRa radio of a computer** running Reticulum over USB: the computer sets the
frequency, bandwidth, SF and power, and its packets go on the air through the C5 (within the duty cycle),
while packets heard come back with their RSSI/SNR. An interface stanza for the computer's config:

```
[[Mantis]]
  type = RNodeInterface
  port = COM9            # /dev/ttyACM0 on Linux
  frequency = 867200000
  bandwidth = 125000
  txpower = 7
  spreadingfactor = 8
  codingrate = 5
```

While RNode mode is on the console is silent; **Stop RNode** (or typing `mantis`) gives it back.

- **Screen:** the destinations list, **Setup** (preset, frequency, bandwidth, SF, coding rate), **RNode**.
- **Console (S3):** `reticulum`, `reticulum set <MHz> <kHz> <SF> <CR>`, `reticulum rnode`.

---

◀ Previous: [7 · Modules](07-modules.md) · [Manual index](README.md) · Next: [9 · Utilities](09-utilities.md) ▶
