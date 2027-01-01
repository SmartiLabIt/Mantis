[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 2 · Behind the scenes

The tools make far more sense once you know what is actually happening on the air. This part
explains the ideas they are built on — what a handshake is, what "man-in-the-middle" means, why a
capture is a `.pcap` file — each in plain terms, with a note on **which Mantis tools use it** and
where to read their details. You can skip it and come back; the interface chapters (4–10) link to
the relevant section whenever one of these ideas turns up.

> Throughout: **listening** to the air is what every phone does and is almost always legal;
> **transmitting** at, or reading the traffic of, something you do not own is not. The tools that
> transmit are marked in their chapters. See [Responsible use](11-responsible-use.md).

## 2.1 How a radio listens: promiscuous mode and channel hopping

Normally a Wi-Fi radio only hands software the frames addressed to it, on the one channel it is
joined to. A security tool needs more: it needs to **see every frame in the air**, addressed to
anyone. That mode is called **promiscuous** (or *monitor*) mode — the radio receives every frame on
its current channel and passes it up untouched, and sends nothing.

One radio can only be on **one channel at a time**. The 2.4 GHz band has 13 channels, 5 GHz has
many more, so to watch the whole band a tool **hops**: it sits on a channel for a fraction of a
second (Mantis uses 250 ms), counts what it hears, then moves to the next. A full round of the 13
2.4 GHz channels takes about 3 seconds. The cost is that hopping only samples each channel — a short
exchange on a channel the radio is not on at that instant is missed. That is why, to *capture* a
particular network, you lock the tool to its channel.

**In Mantis:** the [packet monitor](04-wifi.md#packet-monitor) and all the Wi-Fi scanners listen
this way. On the two-board device the monitor runs on the C5 and can watch **5 GHz** as well as
2.4; it shows one band at a time. The same idea drives the [nRF24 scanner](07-modules.md#72-nrf24)
(sweeping 126 channels) and the LoRa [Waterfall](08-lora.md#waterfall) (stepping across the band).

## 2.2 The Wi-Fi handshake, EAPOL, and PMF

When a device joins a WPA2/WPA3 network it does not send the password. Instead the two sides run a
**four-way handshake**: four short messages (an **EAPOL** exchange) that prove each side knows the
password and agree on a fresh set of encryption keys for the session. The password itself never
crosses the air.

<p align="center"><img src="images/diagram-handshake.svg" alt="The WPA four-way handshake: M1 ANonce, M2 SNonce+MIC, M3 install keys, M4 ack" width="760"></p>

Why it matters for a security audit:

- The handshake is **tied to the password**. If you capture the four frames, you can — **offline,
  on your own network** — test password guesses against them: for each guess, redo the maths the
  handshake used and see if it matches. This does **not** reveal the password and does not touch the
  network; it measures whether your password is strong enough to resist guessing. The tools for this
  are `aircrack-ng` and `hashcat` ([Part 3](03-device-to-pc.md#34-audit-your-own-wi-fi-password)).
- To capture a handshake you usually need a device to **re-join** the network. A short
  **deauthentication** nudges a connected device off; it reconnects a second later and the handshake
  is in the air to be caught. That is the one legitimate use of the deauth tool against your own
  network.

**PMF (Protected Management Frames, 802.11w)** is the defence. A network with PMF on **ignores**
deauthentication frames, so they cannot be used to kick devices off it. Running a deauth against your
own network is therefore also a **test**: if your devices drop, PMF is off and should be on; if
nothing happens, you are protected. WPA3 requires PMF.

**In Mantis:** [deauth and handshake capture](04-wifi.md#deauth-and-handshake-capture) (Wi-Fi →
Attack). The capture is saved to the SD card as a `.pcap`/`.hc22000`; the monitor can also grab the
handshake (EAPOL) when it records. On the two-board device the handshake is captured on the C5, so it
reaches **5 GHz** networks too.

## 2.3 The capture file: PCAP and radiotap

A **packet capture** is a file holding raw frames exactly as they were on the air, in the standard
**PCAP** format that [Wireshark](https://www.wireshark.org/) and every network tool reads. Mantis
writes each captured frame with a **radiotap** header — a small prefix that records, per frame, the
**channel** (frequency) it was heard on and its **signal strength** in dBm. So in Wireshark you see
not only the frame but where and how strongly it was received.

Two practical points:

- Mantis keeps the first **512 bytes** of each frame by default — every header and the start of the
  data. `capture snap 128` keeps only the headers (smaller files, enough to study *how* the air is
  used rather than *what* is said); `capture snap 2346` keeps whole frames.
- On protected networks the **data is encrypted**; on **open** networks it is readable. A capture
  contains the traffic of **everyone** around, so capture on your own channel, for the time you need,
  and delete it when done — see [Responsible use](11-responsible-use.md#114-packet-capture).

**In Mantis:** the [packet monitor's capture](04-wifi.md#packet-monitor). The handshake capture
writes the same format. Get the file off the card and open it on a PC — [Part 3](03-device-to-pc.md).

## 2.4 Fake networks: evil twin, karma, and the floods

The packet monitor does not only count frames; it **watches for attacks**. Four patterns it names:

- **Evil twin** — the same network name announced **open** by one access point and **protected** by
  another: a fake copy of a network you trust, without its password, set up so your devices join it
  by mistake and their traffic flows through the attacker. (Several *protected* access points with the
  same name are normal — that is a mesh or an office, not an attack.)
- **Karma AP** — one access point that answers to **many** names at once: it replies "yes, that's
  me" to whatever network a phone asks for, to lure devices that are looking for a network they know.
  Tools like the "Wi-Fi Pineapple" do this.
- **Deauth flood** — a burst of deauthentication/disassociation frames thrown at a network to knock
  devices off it: often the first step of a bigger attack (including setting up an evil twin).
- **Beacon flood** — dozens of fake networks broadcast at once, to hide a real one or to spam the
  list of networks.

Mantis **detects** these and raises an alert (on screen, in the log, and in `/mantis/alerts.csv`); it
never **makes** them. The detection logic is tested frame by frame on the PC so that ordinary traffic
does not trip it.

**In Mantis:** [Monitor / Threats](04-wifi.md#packet-monitor). The defensive Wi-Fi tools
([honeypot](04-wifi.md#honeypot), [evil twin detector](04-wifi.md#evil-twin),
[pwnagotchi detector](04-wifi.md#pwnagotchi-detector)) are built on the same listening.

## 2.5 ARP, poisoning, and the man-in-the-middle — and how to catch it

On a local network, a device that knows another's **IP address** still needs its **MAC address** (the
hardware address) to send it a frame. It finds it with **ARP**: "who has 192.168.1.1? tell me your
MAC." The answer is cached. ARP has no security — a device believes **any** answer it hears.

**ARP poisoning** abuses that. To sit between a host and the gateway (the router), an attacker:

1. tells the **host** "the gateway's MAC is *mine*", and
2. tells the **gateway** "the host's MAC is *mine*".

Both now send to the attacker what they meant for each other. If the attacker **relays** the frames
on to their real destination, neither side notices — the connection keeps working while all its
traffic passes through the middle. This is a **man-in-the-middle (MITM)**. Done honestly, on your own
network, it is how you see exactly what a device talks to.

<p align="center"><img src="images/diagram-arp-mitm.svg" alt="ARP man-in-the-middle: Mantis poisons the host and gateway ARP caches and relays their traffic" width="820"></p>

Mantis's [ARP MITM](05-wired-lan.md#56-arp-mitm) is deliberately **targeted**: one host you choose, not
the whole segment. It relays the traffic unchanged (the host stays online), counts the frames each
way, and on stop **heals** the caches — it sends the correct MAC mappings back so the two talk
directly again.

**ARP watch** is the other side: the **defence**. It listens to the ARP on the network and warns when
a mapping changes suspiciously — when one MAC suddenly claims the gateway's IP, the signature of a
poisoning attack. Run the MITM on one device and ARP watch on another and you will see the attack
detected: that is the intended way to learn both.

**In Mantis:** [ARP MITM](05-wired-lan.md#56-arp-mitm) and [ARP watch](05-wired-lan.md#57-arp-watch), in
the wired **Ethernet** interface (they run on the C5, where the W5500 is). The MITM **transmits** —
your own network only.

## 2.6 The 2.4 GHz side: energy, Enhanced ShockBurst, and MouseJack

The 2.4 GHz band carries more than Wi-Fi: Bluetooth, drones, and wireless mice and keyboards. The
**nRF24L01+** radio lets Mantis look at it two ways:

- **Energy, not packets.** Sweeping the 126 channels and reading the radio's power detector shows
  *where* the band is busy — a steady carrier stands up as a bar — but not *who* is transmitting. A
  broadband **jammer** lights up most of the band at once (unlike Wi-Fi/BLE, which cluster on a few
  channels); Mantis flags that as a possible jammer. This is the [nRF24 scanner](07-modules.md#72-nrf24).
- **Packets, by their checksum.** Wireless mice and keyboards speak **Enhanced ShockBurst (ESB)**, a
  small Nordic protocol. By listening in promiscuous mode and keeping only the 32-byte candidates
  whose **CRC** checks out, Mantis turns radio noise into a list of real dongles. This is
  [MouseJack](07-modules.md#73-mousejack).

**MouseJack** is a family of flaws in those dongles: many accept **unencrypted keystroke** frames, so
a nearby radio can **type** into the computer as if it were the keyboard. Mantis can inject keystrokes
into a vulnerable dongle you own — the classic test — but it is blind and best-effort, and patched
dongles refuse it. **Transmits — your own hardware only.**

## 2.7 Sub-GHz remotes: OOK, fixed codes, and why replay has limits

Simple remotes — many gates, garage doors, doorbells — work below 1 GHz (often 433.92 MHz) with the
simplest modulation there is: **OOK** (on-off keying), the carrier switched on and off in a pattern.
The **CC1101** radio demodulates that to a stream of on/off timings, and Mantis records the pattern as
a list of pulse and pause lengths. Playing the same pattern back is a **replay**.

The key distinction:

- **Fixed-code** remotes send the **same** code every time (the EV1527/PT2262 families). A replay of a
  recording **works** — which is exactly why you can copy your own gate remote onto the device.
- **Rolling-code** remotes (car keys, most recent gates) change the code at **every** press. A replay
  of an old code does nothing, and Mantis **does not try to get around it** — no code-guessing, no
  capture-and-block tricks.

Mantis can also **scan** ten common sub-GHz bands to find a remote's frequency when you do not know
it, and save a captured signal to the card for later.

**In Mantis:** [Sub-GHz](07-modules.md#76-sub-ghz) (Modules → Sub-GHz: Read / Replay, Frequency scan,
Saved signals). **Replay transmits — your own remotes only.**

## 2.8 NFC / RFID at 13.56 MHz: UID, keys, NDEF, emulation

Contactless tags and cards at **13.56 MHz** (the MIFARE family, NTAG stickers, the contactless part of
bank cards) answer a reader with a **UID** (a serial number) and a code that names their **type**. The
**PN532** reader lets Mantis work with them:

- **MIFARE Classic** stores data in **sectors**, each locked by a **key**. Mantis reads a sector only
  if it knows its key; it tries a dictionary of the well-known keys, and you can add your own
  (`/mantis/nfc/keys.txt`). It does **not** run a "nested" cracking attack — known keys only.
- **NTAG / Ultralight** have no keys; their content is often an **NDEF** message — a URL or text, the
  kind a phone reads from a sticker. Mantis reads and writes those.
- **Bank cards and other ISO 14443-4 smartcards**: only the **UID** is read. The payment data is
  cryptographically protected and **cannot be copied** — by design, no reader can clone it.

**Emulation** makes the device pretend to *be* a tag: an NTAG dump is emulated in full (a phone reads
the real content), a MIFARE Classic can only present its UID (it cannot be emulated live). **Cloning**
writes a dump onto a blank/"magic" card.

**In Mantis:** [NFC](07-modules.md#74-nfc) (Modules → NFC). Writing, cloning and emulating **act on a
tag** — your own tags and cards only.

## 2.9 LoRa and the meshes: spreading factor, sync word, duty cycle

**LoRa** is a long-range, low-rate radio on the 868 MHz band (in Europe). Unlike Wi-Fi, to *read* a
LoRa transmission you must match three things, not just the frequency:

- **Spreading factor (SF7–SF12)** — how slowly and robustly the data is sent. Higher SF goes further
  and is slower. A receiver set to the wrong SF hears energy but decodes nothing, which is why Mantis
  **sweeps** the spreading factors to find the one in use.
- **Sync word** — a one-byte "network id" (0x12 private, 0x34 LoRaWAN/public, 0x2B Meshtastic). The
  wrong sync word means no decode.
- **Duty cycle** — the **legal** limit on how much you may transmit: on most of the 868 MHz band, 1 %
  of each hour (10 % on one narrow sub-band). Mantis counts the airtime of every send and **refuses**
  one that would break the limit, and it **listens before it talks**. This is the law of the band, and
  it is why the messaging tools space their sends out.

On top of LoRa, three **mesh networks** let many nodes relay for each other. Mantis can **read** them
(the parts whose key it has) and **take part as an ordinary node**, under its own name — it **never
relays or repeats** other nodes' packets, never sends in another node's name:

- **Meshtastic** — the popular hobby mesh; Mantis reads node info, positions and the chat of the
  channels whose key it has, and sends channel and direct messages.
- **MeshCore** — a newer chat mesh with signed node "adverts"; Mantis reads and chats the same way.
- **Reticulum** — a networking stack; Mantis reads its announces and traffic, and can act as an
  **RNode**: the LoRa radio for a computer running Reticulum over USB.

A **public channel is public**: what you write there every node in range can read. A direct message is
encrypted between two devices.

**In Mantis:** the eleven [LoRa tools](08-lora.md) (Modules → LoRa). Messaging, Range test, Beacon and
the three mesh nodes **transmit** — within the duty cycle, on your own channels or the public meshes.

---

◀ Previous: [1 · Introduction](01-introduction.md) · [Manual index](README.md) · Next: [3 · From the device to the PC](03-device-to-pc.md) ▶
