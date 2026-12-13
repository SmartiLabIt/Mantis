# Dual-radio architecture

Mantis runs on **two boards**: an ESP32-S3 as the brain and an ESP32-C5 as the Wi-Fi radio. The
S3 drives the display, touch, SD card, GPS, NFC, infrared and real-time clock; the C5 holds the
Wi-Fi radio (2.4 GHz **and** 5 GHz) and the SPI radio modules (W5500 Ethernet, nRF24, CC1101), does
all the Wi-Fi and wired-network work, and streams its results back to the S3 over a link. A
standalone S3, with no C5 attached, falls back to its own 2.4 GHz radio and still runs the Wi-Fi
tools on the air it can reach. The complete wiring is in the [wiring map](hardware/wiring.md).

Simultaneous use of both radios (attack while capturing, 2.4 and 5 GHz at once) and a single custom
PCB are still ahead; see [What two radios will unlock](#what-two-radios-will-unlock).

## Roles

| Board | Role |
|-------|------|
| **ESP32-S3** | The brain: display, touch, SD card, GPS, NFC, infrared, real-time clock, battery level, BLE, the user interface, 16 MB flash and 8 MB PSRAM. It is the **link master**, and the local 2.4 GHz radio when no C5 is attached. |
| **ESP32-C5** | The Wi-Fi radio: **2.4 GHz and 5 GHz**, plus the SPI radio modules on one shared bus (W5500 Ethernet, nRF24, CC1101; LoRa proposed). It runs the scans, the monitor, the attacks, the capture and the wired-network tools, and streams the results to the S3. It is the **link slave**. No PSRAM in use (~85 KB free heap), no SD card, no display. |

## The link

The two boards are joined by a **UART link only** — there is no inter-board SPI. The S3 is the
master; the C5 answers.

- **UART**, 115200 baud, S3 master. S3 side: UART2, TX GPIO 4 → C5 RX, RX GPIO 2 ← C5 TX. C5 side:
  UART1, TX GPIO 24 → S3 RX, RX GPIO 23 ← S3 TX. A third wire, S3 GPIO 9 → C5 EN, resets and wakes
  the C5. Each of the three wires has 1 kΩ in series, which protects a board that is off while the
  other is on. Common ground from the battery shield. The framing (byte-stuffed frames
  with a CRC-8) lives in [`lib/MantisCore/src/mantis_link.h`](../lib/MantisCore/src/mantis_link.h),
  the link tool in [`src/tools/link/`](../src/tools/link/).
- The C5 does the radio work on board (scan, count, detect, inject) and sends **results, not every
  frame**: one small frame per network, station, probe, alert or RSSI sample.
- A **capture** is the exception: the C5 writes the PCAP and streams the bytes over the link to the
  S3's SD card (the C5 has no card). 115200 baud cannot carry a full-rate capture, so the handshake
  and Monitor "Rec" paths capture **EAPOL only** — a handshake is a few hundred bytes and fits.
- The C5's single GP-SPI (FSPI) is reserved for the C5's **own** modules (the W5500, the nRF24, the
  CC1101 and the planned LoRa), not for an inter-board stream.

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

The two-board device is the step before the planned single custom PCB, which carries both chips and
the GPS module on one board.
