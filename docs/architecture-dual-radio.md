# Dual-radio architecture (planned)

Mantis is built to grow into a **two-radio** device: an ESP32-S3 as the brain and an ESP32-C5 as
a radio coprocessor. Two independent radios do what a single-radio tool (and most ESP gadgets)
cannot: attack and capture at the same time, hunt on one channel while locked on another, and
watch 2.4 GHz and 5 GHz at once.

This page is the plan. Today Mantis runs on one board; the firmware is written so the second radio
slots in without rewriting the tools.

## Roles

| Board | Role |
|-------|------|
| **ESP32-S3** | The brain: display, touch, SD card, user interface, 16 MB flash, PSRAM, the tool logic, and **radio #1** (Wi-Fi 2.4 GHz + BLE) |
| **ESP32-C5** | The radio coprocessor: **radio #2** with **5 GHz** (and 2.4 GHz + BLE). Runs a small "radio firmware"; the S3 drives it |

The C5 alone already covers 5 GHz on one radio, time-sliced. The second board adds **simultaneity**.

## The link

Raw full-rate capture is too much for a UART. The plan:

- **SPI** (S3 master, C5 slave) for the frame stream: tens of Mbit/s, enough for promiscuous capture.
- **UART** for control: set channel, start/stop scan, set the promiscuous filter, inject.
- Where the rate is high, the C5 does the work on board (scan, count, detect) and sends **results
  and only the frames of interest**, not every frame.

## What two radios unlock

| Feature | Why one radio cannot |
|---------|----------------------|
| Deauth **and** handshake capture at once | One radio must choose; today `handshake` kicks first, then listens |
| Hunt **and** lock | One radio hops to discover **or** stays to capture, not both |
| 2.4 GHz **and** 5 GHz together | One radio time-slices the bands |
| Monitor while connected | A test that joins a network blinds a single radio to the air |
| Cross-band evil-twin detection in real time | A copy on another band is missed while the radio is elsewhere |

## How the firmware stays ready

The tools never call the radio directly for ownership: they go through
[`src/core/wifi_radio.h`](../src/core/wifi_radio.h), which hands the one radio to one tool at a
time. That seam is where a second radio slots in: a tool will ask for "a radio" (local, or the C5
over the link), and a second tool can hold the other at the same time. The tool code
(`wifiscan`, `monitor`, `stations`, `deauth`) does not change — only the backend behind the seam.

The dual-radio board is the headline of the planned custom PCB, together with the GPS module.
