# lora - 868 MHz LoRa radio (SX1262)

A Semtech **SX1262** long-range radio (a Waveshare **Core1262-868M** module) for the 868 MHz band. On
Mantis the radio is on the **ESP32-C5**, on the SPI backbone it shares with the W5500, the nRF24 and the
CC1101 (see [Notes](#notes) and the [wiring map](../hardware/wiring.md#lora-core1262-868m)); the
tool runs on the C5 and the S3 drives it over the board link, so the screen on the S3 renders the C5's
data unchanged. Source: [`src/tools/lora/`](../../src/tools/lora/); the low-level SX126x access is in
[`src/drivers/sx1262_radio`](../../src/drivers/).

Two tools work today: a passive activity **Monitor** and a packet **Sniffer** (the **Monitor** and
**Sniffer** screens under Modules → LoRa). More LoRa tools are planned (see [Planned tools](#planned-tools)).

## How it works

The SX1262 is set to continuous receive at the chosen frequency (LoRa modulation, SF7 / BW 125 kHz) and
the tool reads its instantaneous RSSI several times a second. From the stream it keeps:

- the **current** level,
- a rolling **noise floor** (the minimum over a short window) and **peak** (the maximum),
- a **busy** percentage - the share of recent samples more than 8 dB above the floor, i.e. how often
  the channel carries energy, and
- a count of any **LoRa frames** actually demodulated at that spreading factor and bandwidth (a bonus;
  the dedicated sniffer is a [planned tool](#planned-tools)).

RSSI measures **energy**, so the bar reacts to any transmitter in the receiver's bandwidth, whatever the
modulation; the frame counter only catches LoRa traffic that matches the monitor's SF/BW. Receive only -
the monitor never transmits.

The oscillator is a 32 MHz **TCXO** powered from the chip's DIO3 at **1.8 V** (confirmed on the bench);
the antenna RF switch is driven to the receive path by RXEN, with the transmit path left to the chip's
DIO2 (bridged to the module's TXEN on the board).

## Command `lora`

The radio is on the C5, so run these on the C5 with the `c5` prefix (for example `c5 lora probe`), or
the plain `lora` on the C5's own console.

| Command | What it does |
|---------|--------------|
| `lora probe [n]` | Writes a register and reads it back `n` times (default 8) to confirm the SX1262 answers on SPI |
| `lora osc [mV]` | Brings the oscillator up through the TCXO at the given voltage and reports whether the crystal oscillator locks (default 1800 mV) |
| `lora rssi [MHz]` | Receives at a frequency (default 868) and reports the RSSI and whether the PLL locked - the receive-path bench test |
| `lora mon [MHz] [ms]` | Runs the activity monitor locally for a moment and prints the result |
| `lora sniff [MHz] [SF] [BW] [secs]` | Captures LoRa packets at a frequency and modem config (SF, BW kHz, sync 0x12) and prints each one (bench form of the Sniffer) |
| `lora pins` | Checks for solder/wire bridges between the LoRa and shared-bus pins (IO1/8/9/27/28) |

```
mantis> lora probe
  8/8 SPI read-backs matched; device errors 0x0000
  -> SX1262 responds: SPI and power are solid
mantis> lora mon 868.3 3000
  868.300 MHz: RSSI now -110, floor -112, peak -110 dBm, busy 0%, packets 0
```

## Screen

**Modules → LoRa** is a page that lists the LoRa tools, each its own screen; the rest of the
[planned tools](#planned-tools) appear there too, marked "planned", until they are built. **Monitor**
and **Sniffer** work today.

**Monitor** shows the frequency, a live RSSI bar, the rolling floor / peak and the busy percentage, a
recent-activity sparkline, and the count of demodulated LoRa frames with the RSSI and SNR of the last
one. The **Freq** button (or the joystick OK) cycles the frequency through 868.1, 868.3, 868.5, 869.525
(a common Meshtastic default), 915 and 433 MHz - so it is not tied to one region. The monitor runs while
the screen is open.

**Sniffer** captures whole LoRa packets at the chosen frequency, SF7 / BW 125 kHz and sync word, and
lists the most recent ones - each with its RSSI, SNR, length and the first payload bytes, in green when
the CRC checks out. The frequency and the **sync word** (0x12 private, 0x34 public / LoRaWAN, 0x2B
Meshtastic) are cycled by the **Freq** and **Sync** buttons; the sync word must match the target
network or its packets are not demodulated. Receive only.

## Planned tools

The LoRa module is built up one tool at a time, passive first. Everything below stays within
[responsible use](../responsible-use.md): passive monitoring and detection, and two-way use only with
your **own** devices, respecting the ~1% duty-cycle limit on 868 MHz. Jamming, flooding a mesh and
spoofing other people's nodes are deliberately out of scope.

**Receive only (passive):**

1. **LoRa Monitor** - live RSSI, floor/peak, channel-busy and a frame count, on a selectable frequency. **Done.**
2. **Sniffer** - capture whole LoRa packets (length, RSSI, SNR, payload) at a chosen frequency / SF / BW
   / sync word and list them on screen. **Done.** Still to add: logging the packets to `/mantis/lora`
   on the SD card, and sweeping the spreading factor / bandwidth.
3. **Meshtastic node detector** - recognise Meshtastic frames by their presets and sync word and list
   the nodes heard (node id, channel hash, RSSI/SNR, hop limit), without decrypting payloads.
4. **Preset / frequency scanner** - sweep the EU868 channels (and 915 / 433) and the common Meshtastic
   presets to find which band and preset is carrying traffic, the way the Sub-GHz frequency scan works.
5. **Coarse band waterfall** - step the frequency across 863-870 MHz reading RSSI, for a band-activity
   graph.
6. **RSSI / packet logger with GPS tag** - log activity and frames with the GPS fix to an SD CSV, the
   wardriving model applied to 868.

**Two-way, own devices only (transmit, duty-cycle aware):**

7. **Mantis ↔ Mantis messaging** - short text between two Mantis units on a private channel (off-grid),
   a small protocol of our own.
8. **Range test** - ping/echo between two units showing RSSI/SNR against distance, a field tool.
9. **Test beacon** - send a known test frame periodically on a private channel for the range test.

**Mesh-network interoperability (own nodes only; the largest efforts, built last).** All three are LoRa
mesh stacks; with raw access to the SX1262 Mantis can detect them passively and, on your own network,
take part. Built detector-first, then messaging:

10. **Meshtastic** - detect nodes (above), then **messaging**: join as a node on your own channel to
    send and receive text and read the node database. Feasible because we drive the radio directly (the
    reason an AT-command module was rejected); the heaviest piece is the Meshtastic stack itself - the
    exact LoRa PHY per region/preset, the AES-encrypted packet format, protobufs and the flood routing.
11. **MeshCore** - detect its adverts/packets, then take part on your own MeshCore network (its own
    routing and packet format; lighter than Meshtastic but still a full stack).
12. **Reticulum (RNode)** - act as an **RNode-compatible LoRa interface**: speak the RNode serial
    protocol so a host running Reticulum (RNS) uses Mantis as its radio, and/or detect Reticulum LoRa
    traffic. This turns Mantis into a Reticulum radio rather than a standalone node.

Which mesh stacks to support, and in what order, is a product decision - Meshtastic is the most widely
used, so it comes first; MeshCore and Reticulum follow by demand.

## Notes

On the C5 the SX1262 shares the one SPI host with the W5500 Ethernet controller, the nRF24 and the
CC1101, and only one driver can own it. So the LoRa tools and the [wired Ethernet](ethernet.md) (and the
2.4 GHz and Sub-GHz radios) are mutually exclusive: starting the LoRa monitor takes the bus (the wired
link goes down, its status-bar icon disappears), and leaving the screen brings the Ethernet back. Each
takes the bus cleanly from the other; they just do not run at the same instant.

The screen appears only when the board profile has the LoRa pins. See
[responsible use](../responsible-use.md).
