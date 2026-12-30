[Home](../README.md) · [Documentation](README.md)

# Dual-radio architecture

Mantis runs on **two boards**: an ESP32-S3 as the brain and an ESP32-C5 as the Wi-Fi radio. The
S3 drives the display, touch, SD card, GPS, NFC, infrared and real-time clock; the C5 holds the
Wi-Fi radio (2.4 GHz **and** 5 GHz) and the SPI radio modules (W5500 Ethernet, nRF24, CC1101), does
all the Wi-Fi and wired-network work, and streams its results back to the S3 over a link. A
standalone S3, with no C5 attached, falls back to its own 2.4 GHz radio and still runs the Wi-Fi
tools on the air it can reach. The complete wiring is in the [wiring map](hardware/wiring.md).

The two radios do not work at the same time yet; see [What two radios will unlock](#what-two-radios-will-unlock).

## Roles

| Board | Role |
|-------|------|
| **ESP32-S3** | The brain: display, touch, SD card, GPS, NFC, infrared, real-time clock, battery level, BLE, the user interface, 16 MB flash and 8 MB PSRAM (the tools' big tables live there, `core/psram.h`, so the internal RAM stays free for Wi-Fi, BLE and the tasks). It is the **link master**, the local 2.4 GHz radio when no C5 is attached, and it runs the update over the air for both boards (the C5 fetches it). |
| **ESP32-C5** | The Wi-Fi radio: **2.4 GHz and 5 GHz**, plus the SPI radio modules on one shared bus (W5500 Ethernet, nRF24, CC1101, SX1262 LoRa). It runs the scans, the monitor, the attacks, the capture and the wired-network tools, and streams the results to the S3. It is the **link slave**. 8 MB of PSRAM inside the chip (in use since 0.1.7), no SD card, no display. |

## The link

The two boards are joined by a **UART link only** — there is no inter-board SPI. The S3 is the
master; the C5 answers.

- **UART**, 115200 baud (2 Mbaud while the update moves an app, both boards together), S3 master. S3 side: UART2, TX GPIO 4 → C5 RX, RX GPIO 2 ← C5 TX. C5 side:
  UART1, TX GPIO 24 → S3 RX, RX GPIO 23 ← S3 TX. A third wire, S3 GPIO 9 → C5 EN, resets and wakes
  the C5. TX and RX have 1 kΩ in series and EN has 330 Ω: they protect a board that is off while the
  other is on. Common ground from the battery shield. The framing (byte-stuffed frames
  with a CRC-8) lives in [`lib/MantisCore/src/mantis_link.h`](../lib/MantisCore/src/mantis_link.h),
  the link tool in [`src/tools/link/`](../src/tools/link/).
- The C5 does the radio work on board (scan, count, detect, inject) and sends **results, not every
  frame**: one small frame per network, station, probe, alert or RSSI sample.
- A **capture** is the exception: the C5 writes the PCAP and streams the bytes over the link to the
  S3's SD card (the C5 has no card). 115200 baud cannot carry a full-rate capture, so the handshake
  and Monitor "Rec" paths capture **EAPOL only** — a handshake is a few hundred bytes and fits.
- The C5's single GP-SPI (FSPI) is reserved for the C5's **own** modules (the W5500, the nRF24, the
  CC1101 and the SX1262 LoRa), not for an inter-board stream.
- The **update over the air** uses its own frames on the link (type 0x70,
  [`mantis_otalink.h`](../lib/MantisCore/src/mantis_otalink.h)), frozen so that any S3 can update any C5.
  Since 0.1.7 the C5 reaches smartilab.it for both boards (its Wi-Fi on 2.4 or 5 GHz, or its cable) and
  runs the TLS: it downloads its own app into its free slot, and the S3's into its PSRAM, which the S3
  takes over the link with the speed raised to 2 Mbaud for it (about 130 KB/s, each piece with its
  CRC-32) - see [update](tools/update.md).

## What two radios will unlock

Today the C5 does the Wi-Fi work and the S3 renders it; the two radios do not yet run at the same
time. Running them together is what the next step adds:

| Feature | Why one radio cannot |
|---------|----------------------|
| Deauth **and** handshake capture at once | One radio must choose; today `handshake` kicks first, then listens |
| Hunt **and** lock | One radio hops to discover **or** stays to capture, not both |
| 2.4 GHz **and** 5 GHz together | One radio time-slices the bands |
| Monitor while connected | A test that joins a network blinds a single radio to the air |
| Cross-band evil-twin detection in real time | A copy on another band is missed while the radio is elsewhere |

## How the firmware routes the radio

Each Wi-Fi screen asks the C5 for its data when a C5 is attached, and uses the local radio
otherwise — the pattern is `c5::available() ? c5::requestWifi() : wifiscan::start()` (see
[`src/tools/link/link.h`](../src/tools/link/link.h), namespace `mantis::c5`, and the
`src/ui/screens/*_screen.cpp` files). On the C5 side the link tool runs the matching tool
(`wifiscan`, `monitor`, `deauth`, …) and streams the table back. The local radio is still arbitrated
by [`src/core/wifi_radio.h`](../src/core/wifi_radio.h), which hands the one on-board radio to one
tool at a time; that is the fallback path, not the link.
