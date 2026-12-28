[Home](../../README.md) · [Documentation](../README.md)

# lora - 868 MHz LoRa radio (SX1262)

A Semtech **SX1262** long-range radio (a Waveshare **Core1262-868M** module) for the 868 MHz band. On
Mantis the radio is on the **ESP32-C5**, on the SPI backbone it shares with the W5500, the nRF24 and the
CC1101 (see [Notes](#notes) and the [wiring map](../hardware/wiring.md#lora-core1262-868m)); the
tool runs on the C5 and the S3 drives it over the board link, so the screen on the S3 renders the C5's
data unchanged. Source: [`src/tools/lora/`](../../src/tools/lora/) and, for the tools that run on the S3,
[`src/tools/lorascan/`](../../src/tools/lorascan/) (the Scanner),
[`src/tools/loraband/`](../../src/tools/loraband/) (the Waterfall),
[`src/tools/loralog/`](../../src/tools/loralog/) (the Logger) and
[`src/tools/loramsg/`](../../src/tools/loramsg/) (Messaging),
[`src/tools/lorarange/`](../../src/tools/lorarange/)
(Range test), [`src/tools/lorabeacon/`](../../src/tools/lorabeacon/) (Beacon),
[`src/tools/meshtastic/`](../../src/tools/meshtastic/) (Meshtastic),
[`src/tools/meshcore/`](../../src/tools/meshcore/) (MeshCore) and
[`src/tools/reticulum/`](../../src/tools/reticulum/) (Reticulum); the low-level SX126x access is in
[`src/drivers/sx1262_radio`](../../src/drivers/), the time on air and the duty cycle in
[`lib/MantisCore/src/mantis_lora_airtime`](../../lib/MantisCore/src/), the Scanner's plans and the known
networks in [`mantis_lora_scan`](../../lib/MantisCore/src/), the Waterfall's grid, zoom and floor in
[`mantis_lora_band`](../../lib/MantisCore/src/), the Messaging frame in
[`mantis_loramsg`](../../lib/MantisCore/src/), the Meshtastic and MeshCore packets (reading and, for
Meshtastic, building them) in [`mantis_meshtastic`](../../lib/MantisCore/src/) and
[`mantis_meshcore`](../../lib/MantisCore/src/), and the RNode protocol and the Reticulum packets in
[`mantis_reticulum`](../../lib/MantisCore/src/), all with host tests. The chat screens share one look,
[`src/ui/chat`](../../src/ui/chat.h).

Eleven tools work today, as screens under Modules → LoRa: the **Monitor**, to look at a frequency and
find which spreading factor a transmission uses; the **Sniffer**, to read the packets once you know it
and record them on the SD card; the **Scanner**, to find which LoRa networks are on the air - it visits
the frequencies of the known networks of a region in turn and tells which one it heard; the
**Waterfall**, the activity across the whole band over time, to see where something transmits, known or
not; the **Logger**, to record the activity with the GPS position as you move, for a map of where a
network is heard; **Messaging**, short encrypted text between Mantis units - the first tool that
transmits; the **Range test**, ping and echo between two units with the signal both ways against the
distance; the **Beacon**, one way: a unit sends a test beacon at an interval, the others count the ones
they hear and map where; **Meshtastic** and **MeshCore**, a node of each mesh on the device - their
nodes, the chat of the channels whose key is known, direct messages, and for MeshCore the traffic;
**Reticulum**, the destinations announced on a Reticulum network and its traffic, and an **RNode** - the
Mantis as the LoRa radio of a computer that runs Reticulum. These are the tools of the plan, all built
(see [The plan](#the-plan)).

| Tool | For | Transmits | Console (S3) | On the SD card, in `/mantis/lora` |
|------|-----|-----------|--------------|-----------------------------------|
| [Monitor](#monitor) | a frequency's activity, and the SF in use | no | `c5 lora scan` | - |
| [Sniffer](#sniffer) | the packets at a frequency, SF and sync word | no | `c5 lora sniff` | `<label>.txt` (Rec) |
| [Scanner](#scanner) | which known networks are on the air | no | `lorascan` | - |
| [Waterfall](#waterfall) | the activity across the band over time | no | `loraband` | `band-<date>-<time>.csv` (Rec) |
| [Logger](#logger) | the activity and the packets, with the GPS position | no | - | `log-<date>-<time>.csv` |
| [Messaging](#messaging) | text between Mantis units | yes | `msg` | `chat-<date>.txt` |
| [Range test](#range-test) | ping and echo: the signal both ways, the distance | yes | `range` | `range-<date>-<time>.csv` |
| [Beacon](#beacon) | a test beacon one way: the beacons missed, the coverage | yes, on Send | `lorabeacon` | `beacon-<date>-<time>.csv` (Rec) |
| [Meshtastic](#meshtastic) | a Meshtastic node | yes | `mesh` | - |
| [MeshCore](#meshcore) | a MeshCore chat node | yes | `meshcore` | - |
| [Reticulum](#reticulum) | the announces and traffic; an RNode for a computer | in RNode mode | `reticulum` | - |

The files can be copied without taking the card out: the **Web Browser** (Utilities → Web Browser, or
**Share** on the SD card screen) serves the card over the S3's Wi-Fi to a phone or PC
([webshare](webshare.md)), and `tools/sdget.py` copies a file over the USB cable ([storage](storage.md)).

## How it works

The screens drive one receive mode on the C5: the SX1262 listens continuously at the chosen frequency
(LoRa modulation, bandwidth 125 kHz on the Monitor; the network's on the Scanner, and on the Sniffer when
the Scanner opens it) and the tool reads its instantaneous RSSI several times a second. From that stream
it keeps:

- the **current** level,
- a rolling **noise floor** (the minimum over the last 64 readings) and **peak** (the maximum),
- a **busy** percentage - the share of those readings more than 8 dB above the floor, i.e. how often
  the channel carries energy.

RSSI measures **energy**, so it reacts to any transmitter in the receiver's bandwidth, whatever the
modulation. Reading LoRa packets needs more: the receiver has to match the transmitter's **spreading
factor** (SF) and **sync word**, not only its frequency. The screens split that work:

- **SF sweep** (Monitor). The receiver listens at SF7 to SF12 in turn, with the sync word 0x12,
  staying longer on the slow factors (about 120 ms for SF7-SF9, up to about 520 ms for SF12 at 125 kHz -
  the same number of symbols at the other bandwidths - because their preambles last longer). What it
  hears at an SF decides the mark:
  - a **header**: a packet of this SF and sync word is coming in. The sweep waits for its end instead
    of moving on, and marks the SF **readable** if the CRC checks out (in use, if it does not);
  - a **preamble and no header** within about 24 symbols: a packet of another network (another sync
    word) - or a false trigger, since a strong signal at one SF can set the preamble detector at
    another. A channel-activity detection (CAD) at this SF tells which: it correlates the chirps of
    that SF only, whatever the sync word. The SF is marked **in use** only if the CAD confirms.

  After activity at an SF the sweep stays on it for 2 seconds, to catch the packets that follow. A
  mark clears after about 4 seconds with nothing heard at that SF.
- **CAD hop** (Scanner). A channel-activity detection at each SF in turn, checked by a second one, then
  a listen at the SF it found; see [Scanner](#scanner).
- **Band sweep** (Waterfall). The receiver steps over the bins of a span reading the RSSI, energy only;
  see [Waterfall](#waterfall).
- **Fixed SF** (Sniffer). The receiver stays on one SF and one sync word and captures every packet:
  RSSI, SNR, length, payload and whether the CRC checks out.

Receive only: none of these screens transmits.

### Sending

Messaging, the Range test, the Beacon, Meshtastic, MeshCore and Reticulum's RNode transmit. The C5
checks every send the same way, whichever tool asks:

| Sub-band | Duty cycle (airtime in a rolling hour) | Power at most |
|----------|----------------------------------------|---------------|
| 863-865 MHz | 0.1 % (3.6 s) | 14 dBm |
| 865-868.6 MHz | 1 % (36 s) | 14 dBm |
| 868.7-869.2 MHz | 0.1 % (3.6 s) | 14 dBm |
| 869.4-869.65 MHz | 10 % (360 s) | 27 dBm allowed; 22 dBm, the SX1262's maximum |
| 869.7-870 MHz | 1 % (36 s) | 14 dBm |
| 433.05-434.79 MHz | 10 % (360 s) | 10 dBm |
| any other frequency (915 MHz...) | 1 % (36 s) | 14 dBm |

- **Duty cycle**: the C5 counts the airtime of every send over a rolling hour, per sub-band, and refuses
  a send that does not fit, and the tool says so (Messaging with how long to wait). The count is kept in
  the C5's memory: a restart of the C5 starts the hour afresh.
- **Power**: what the tool asks, cut to the sub-band's limit and to 22 dBm.
- **Listen before talk**: the C5 does not transmit at once. It waits a random few slots (up to eight of
  2.5 symbols), and while a packet at its SF is being received - a preamble or a header heard - it waits
  for the end and a few slots more; after 4 seconds of a busy channel it sends anyway.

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
| `lora rx [MHz] [SF]` | Runs the receive mode for about 5 seconds at a frequency and SF (default 868.3 MHz, SF7) and prints the energy figures and the packets counted |
| `lora scan [MHz] [secs] [BW] [sync]` | Runs the Monitor's SF sweep (default 868.3 MHz, 20 s, at most 40, 125 kHz, sync 0x12, given in hex) and lists, per SF, the preambles heard, those confirmed by a CAD, the headers and the packets decoded with the sync word |
| `lora hop [MHz] [secs] [BW] [sync]` | The same with the Scanner's CAD hop: the CAD column counts the detections (each checked by a second CAD), the others what the listen after them heard |
| `lora band [startMHz] [endMHz] [bins] [secs]` | Runs the Waterfall's sweep (default 863-870 MHz, 224 bins, 5 s, at most 20) and prints the time a sweep takes, the wait for the RSSI after each retune, the spread of the readings and the five strongest bins |
| `lora sniff [MHz] [SF] [BW] [secs]` | Captures LoRa packets at a frequency and modem config (SF 5-12, BW 62.5 / 125 / 250 / 500 kHz, sync 0x12) for up to 20 s and prints each one - the bench form of the Sniffer, and the way to try another bandwidth |
| `lora tx <MHz> <SF> <text...>` | Sends one test packet (BW 125 kHz, sync 0x12, 14 dBm) if the duty cycle allows it, and reports the result, the airtime and the airtime used in the last hour - your own devices only |
| `lora status` | What the radio is doing: receiving or stopped, frequency, SF, RSSI, packets, the last send and the airtime used |
| `lora pins` | Checks for solder/wire bridges between the LoRa and shared-bus pins (IO1/8/9/27/28) |

```
mantis> lora probe
  8/8 SPI read-backs matched; device errors 0x0000
  -> SX1262 responds: SPI and power are solid
mantis> lora rx 868.3 7
  868.300 MHz SF7: RSSI now -110, floor -112, peak -110 dBm, busy 0%, packets 0
mantis> lora scan 869.525 40
  scanning (listen per SF, CAD checks) 869.525 MHz, 125 kHz for 40 s (decode tries sync 0x12)...
  SF7 : preamble  75  CAD  69  header   4  decoded   4   DECODED (with the sync word)
  SF8 : preamble   0  CAD   0  header   0  decoded   0   -
  SF9 : preamble   3  CAD   0  header   0  decoded   0   -
  SF10: preamble   2  CAD   0  header   0  decoded   0   -
  SF11: preamble   3  CAD   0  header   0  decoded   0   -
  SF12: preamble   0  CAD   0  header   0  decoded   0   -
  1 SF(s) with a signal at 869.525 MHz
```

In that run one network was on the air at SF7: most of its packets use another sync word (preambles
confirmed by the CAD), a few use 0x12 and decode. The preambles at SF9-SF11 were false triggers from
that strong SF7 signal, and the CAD rejected them.

## Screen

**Modules → LoRa** is a page that lists the LoRa tools, each its own screen: the **Monitor**, the
**Sniffer**, the **Scanner**, the **Waterfall**, the **Logger**, **Messaging**, the **Range test**, the
**Beacon**, **Meshtastic**, **MeshCore** and **Reticulum**.

### Monitor

The look-around screen: is this frequency alive, and on which SF? It shows the frequency, a live RSSI
bar (-130 to -30 dBm), the floor / peak / busy line, a recent-activity sparkline, and the
**Signals (SF)** row - one cell per spreading factor, 7 to 12, filled by the SF sweep:

| Cell | Meaning |
|------|---------|
| Green | Packets at this SF decode with sync 0x12: open the Sniffer on this SF |
| Amber | LoRa is in use at this SF, but it does not decode with sync 0x12 (another network code, or a damaged packet) |
| Outline only | Nothing heard at this SF in the last few seconds |

The **Freq** button (or the joystick OK) cycles the frequency through 868.1, 868.3, 868.5, 869.525 (a
common Meshtastic default), 915 and 433 MHz, starting on 868.3 - so it is not tied to one region. The
[Waterfall](#waterfall) opens it on the frequency of a signal it shows; the first press of Freq then
returns to these. The Monitor saves nothing and runs while the screen is open. On the C5's console
`lora scan` runs the same sweep on any frequency, bandwidth and sync word and counts what it found.

### Sniffer

The read-and-record screen. It stays on one frequency, SF and sync word, with the bandwidth at 125 kHz:
set them to the target, or to what the Monitor found. The [Scanner](#scanner) opens it on what it found -
frequency, bandwidth, SF and sync word, the bandwidth shown in the settings line. The header shows the
frequency, the packet count and a small activity bar; under it, the SF and sync word in use. The list
shows the six most recent packets, newest first - RSSI, length and the first bytes - in green when the
CRC checks out, in red when it does not. Tap a packet to see it whole: length, CRC, RSSI, SNR and the
payload in hex (the first 48 bytes; the SD recording has all of it). A tap, or Back, returns to the list.

The footer has four buttons:

| Button | What it does |
|--------|--------------|
| **Freq** | Cycles the same frequencies as the Monitor; starts on 869.525 MHz. Opened from the Scanner, the first tap returns to these, at 125 kHz |
| **SF** | Cycles SF7 to SF12 |
| **Sync** | Cycles the sync word: 0x12 (private), 0x34 (public, LoRaWAN), 0x2B (Meshtastic) |
| **Rec** | Asks for a label and records to `/mantis/lora/<label>.txt` on the SD card; **Stop** closes the file |

A recording starts with a header line and the packets already on the screen, oldest first (with the 48
bytes kept for the screen), then adds every new packet with its full payload - one line each with RSSI,
SNR, CRC, length and the payload in hex. The label names the file (letters, digits, `-` and `_`; a space
becomes `_`); a label already used is overwritten. Leaving the screen closes the recording. On the C5's
console `lora sniff` captures at any bandwidth and prints each packet.

### Scanner

Which LoRa networks are around, and where? The Scanner visits in turn the frequencies and bandwidths the
known LoRa networks of a region use, listens at each for a couple of seconds and adds up what it finds,
round after round. Networks talk now and then, so leave it running for a few minutes.

**Plans.** The **Plan** button picks the region, kept on the device: EU 868, US 915 or EU 433. The known
networks:

| Network | EU 868 | US 915 | EU 433 | Sync |
|---------|--------|--------|--------|------|
| LoRaWAN | 868.1, 868.3, 868.5 and 867.1 to 867.9 MHz, 125 kHz, any SF; 868.3 MHz at 250 kHz, SF7 | sub-band 2: 903.9 to 905.3 MHz, 125 kHz; 904.6 MHz, 500 kHz, SF8 | 433.175, 433.375, 433.575 MHz, 125 kHz | 0x34 |
| Meshtastic | each preset where its default channel name puts it: 869.525 MHz at 250 kHz (LongFast, MediumSlow, MediumFast, ShortSlow, ShortFast), 869.4625 MHz at 125 kHz (LongSlow, LongModerate) | the same rule in 902-928 MHz (LongFast: 906.875 MHz) | the same rule in 433-434 MHz (LongFast: 433.875 MHz) | 0x2B |
| MeshCore | 869.618 MHz (EU/UK Narrow, Narrow SF7) and 869.432 MHz (CZ Narrow), 62.5 kHz; 869.525 MHz, 250 kHz, SF11 (EU/UK Long) | USA/Canada: 910.525 MHz, 62.5 kHz, SF7 | - | 0x12 |
| Reticulum | the example interface of its configuration: 867.2 MHz, 125 kHz, SF8 | - | - | 0x12 |
| Mantis | Messaging and the Range test: 868.1, 868.3, 868.5 and 869.525 MHz, 125 kHz, SF9 | 915 MHz | 433 MHz | 0x12 |

That makes 15 frequency and bandwidth pairs in EU 868, 19 in US 915 and 10 in EU 433. Where two networks
share one, their sync words are tried on alternate visits. The module is matched for 868 MHz: at 433 MHz
it hears poorly.

**How it listens.** At each pair the C5 hops a channel-activity detection (CAD, 8 symbols) over the
spreading factors - SF7 and SF8, whose packets are short, come between each of SF9 to SF12. A CAD
correlates the chirps of one SF, so it catches a packet already on the air, by its preamble or its
payload, at that SF only. Each detection is checked by a second CAD at once: a lone hit is sometimes
noise, and a packet lasts longer than two. The radio then listens at that SF with the sync word of the
network there for 3 seconds, to decode the next packet, and hops on. A visit lasts three passes of the
hop (about 2 s at 125 kHz, 4 s at 62.5 kHz), and 3.5 s more when it found something. The hop runs
hundreds of CADs a round, so its threshold is two steps above the Monitor's (detection peak SF + 15
instead of SF + 13): on one frequency where nothing was being sent, the Monitor's threshold gave a few
hits a minute, this one none, and a real packet still shows.

**The list.** The main page lists the pairs: those where a packet decoded first, then those where LoRa
was seen, then those that likely saw a neighbour's signal, then the quiet ones; up the band within each
group. A row has the frequency and bandwidth, the signal and how long ago, a cell per SF (green: a packet
decoded with the sync word of a network there; amber: LoRa seen, its code unknown) and what it is:

- a packet decoded: the network and its preset - *Meshtastic LongFast*, *MeshCore EU/UK Narrow*,
  *LoRaWAN*, *Reticulum RNS example*, *Mantis Messaging* - or the SF and the sync word when no known
  network uses them;
- LoRa seen, not decoded: the networks that use that SF there, with a question mark (*SF11: Meshtastic
  or MeshCore?*), or *sync unknown*;
- likely a neighbour's signal: *likely 869.525/250*, in grey.

The header shows the plan, the round, how many pairs had activity, the pair being listened to and the
progress of the visit.

**A neighbour's signal.** LoRa chirps are told apart by their slope, the bandwidth squared over 2^SF.
SF11 at 250 kHz has the slope of SF9 at 125 kHz and of SF7 at 62.5 kHz, so a receiver whose band lies
inside a wider signal sees that signal at the lower SF; and a strong signal spills into the channel next
door. A finding that did not decode is marked *likely* the signal of another pair where a packet decoded,
when the two bands overlap, or when the pairs are neighbours and this one is at least 10 dB weaker at an
SF of the same slope.

**A pair.** A tap opens one: the networks that use it, the visits and the sync words tried, the last
activity, the strongest signal, and per SF the visits that saw LoRa, those that decoded, the signal and
when. The button at the foot opens the tool for what it found, on those settings: **Meshtastic** or
**MeshCore** on that preset (in the EU 868 plan; both then take part in their mesh, as when opened from
the menu), **Reticulum** on those settings, **Messaging** on that frequency, or else the **Sniffer** on
the frequency, bandwidth, SF and sync word. On a finding marked *likely*, it opens the pair where the
signal decoded. **Clear** empties the results; a change of plan clears them too. Receive only, nothing is
saved: the results last until the device restarts.

Console, on the S3: `lorascan` shows the plan, the round, the pair listened to and, per pair, the SFs seen
(`9+` when a packet also decoded) with the strongest signal, the visits and what it is; `lorascan start`
/ `stop`, `lorascan plan [eu868 | us915 | eu433]`, `lorascan clear`. On the C5, `lora hop` runs the hop on
one frequency.

Not done: frequencies outside the plans (the [Waterfall](#waterfall) shows the whole band); naming a
LoRaWAN or a Meshtastic network on the air was not tried (the transmitter used sends only sync 0x12): host
tests cover their frequencies and identification.

Tested with the official RNode firmware 1.86 on a Heltec WiFi LoRa 32 V3 a metre away, at low power,
sending a 36-byte packet every 2 seconds through Reticulum (sync 0x12), one setting at a time:

| Sent | Found |
|------|-------|
| 867.2 MHz, 125 kHz, SF8 | decoded: *Reticulum RNS example*; **Open Reticulum** opened the Reticulum tool there, which read the packets |
| 869.525 MHz, 250 kHz, SF11 | decoded: *MeshCore EU/UK Long*; 869.618 and 869.432 (62.5 kHz), 869.525 and 869.462 (125 kHz) marked *likely 869.525/250* |
| 869.618 MHz, 62.5 kHz, SF8 | decoded: *MeshCore EU/UK Narrow*; the 250 and 125 kHz pairs around marked *likely* |
| 868.1 MHz, 125 kHz, SF9 | decoded: *Mantis Messaging*; 867.9 MHz marked *likely* |
| 869.525 MHz, 125 kHz, SF10 | decoded: *SF10, sync 0x12*; **Open in the Sniffer** opened the Sniffer on 869.525 MHz, 125 kHz, SF10, sync 0x12, receiving the packets with a good CRC |

With nothing sent, three rounds lit one pair (867.5 MHz, at SF8 to SF11) at the Monitor's CAD threshold;
at the Scanner's, none, in 40 seconds on that frequency alone. Host tests cover the plans (the Meshtastic
LongFast frequencies 869.525, 906.875 and 433.875 MHz), the identification and the timings.

### Waterfall

Where on the band does something transmit, and how often? The Waterfall steps the radio across a span
reading the RSSI - energy, any modulation, any network, known or not - and draws a row a second.

**The sweep.** The span is split in 112 bins. At each, the C5 retunes, waits for the receiver's first
RSSI measure and reads it; after each retune the RSSI reads the bottom of the scale until then, about 133
periods of the receiver's bandwidth (0.4 ms at 500 kHz, 1.1 ms at 125 kHz, 4.3 ms at 31.25 kHz, measured
on the bench). The receiver's bandwidth is the bin's width, never under 31.25 kHz, so that a sweep stays
short. Every second the C5 sends a row: the strongest reading of each bin over the sweeps of that second.

| Band button | Span | Bins | Receiver | A sweep |
|-------------|------|------|----------|---------|
| **868** | 863-870 MHz | 62.5 kHz | 62.5 kHz | about 0.3 s |
| **915** | 902-928 MHz | 232 kHz | 250 kHz | about 0.1 s |
| **433** | 433.05-434.79 MHz | 15.5 kHz | 31.25 kHz | about 0.5 s |

A sweep reads each bin a few hundred milliseconds apart, so a long packet always shows and a short one
(an SF7 packet lasts tens of milliseconds) shows in some rows, not every one. The module is matched for
868 MHz: at 433 MHz it hears poorly.

**The screen.** At the top, the spectrum: the last row as green bars and, per bin, the strongest reading
since the start as an orange dot, from 5 dB under the noise floor to 55 dB over it. Under it the
frequencies, then the waterfall: a row a second, newest at the top (about the last two minutes), each bin
coloured by how far it is over the floor - dark within 3 dB, then blue, cyan, yellow and red at 40 dB
over and more. The header shows the region (or the zoom) and the noise floor, the smoothed quarter-point
of the readings.

- A tap on the spectrum or the waterfall sets a **marker** on that bin (a dotted line); the header then
  shows its frequency, its last and strongest reading, and in how many rows it was 10 dB or more over the
  floor. A tap on it again removes it.
- **868** / **915** / **433** changes the region, kept on the device; zoomed in, the button is **Full**
  and returns to the whole band.
- **Zoom** shows a quarter of the width around the marker, or else around the strongest signal so far:
  868 MHz goes to 1.75 MHz with 15.6 kHz bins, then to 437.5 kHz (the receiver stays at 31.25 kHz, so the
  shape of a signal shows finer, not narrower).
- **Rec** records every row to `/mantis/lora/band-<date>-<time>.csv`: the time (UTC from the GPS or the
  clock), the milliseconds since the sweep started, the sweeps in the row, then the reading of each bin in
  dBm, under a header with each bin's centre in MHz. **Stop** saves it; changing the span or leaving the
  screen does too. While it records the device does not stand by.
- **Mon** opens the [Monitor](#monitor) on the marker's frequency (or the strongest signal's), to find its
  spreading factor.

A change of span or zoom starts the rows again. Console, on the S3: `loraband` shows the span, the bins,
the noise floor and the signals of the strongest readings (frequency, level, width in bins, rows busy);
`loraband start` / `stop`, `loraband plan [eu868 | us915 | eu433]`, `loraband zoom <MHz>`, `loraband
full`, `loraband rec` / `stop rec`, `loraband clear`. On the C5, `lora band` runs a sweep on the bench.

Tested on the bench, at 863-870 MHz: noise floor about -117 dBm with the receiver at 62.5 kHz (about -110
dBm at 250 kHz, -125 dBm at 31.25 kHz: the narrower the receiver, the lower the floor). A Reticulum RNode
a metre away sending a packet every 2 seconds at 869.525 MHz, 125 kHz, SF10 showed as a column at 869.53
MHz, 5 bins wide, busy in half the rows, -76 dBm at its strongest; zoomed, its 125 kHz width showed;
**Mon** opened the Monitor on 869.539 MHz; a recording of 14 rows had 112 readings each. On this unit a
steady, narrow line shows at 864.000 MHz, about -112 dBm, in every row: 864 MHz is a multiple of the
radio's 32 MHz reference and of the C5's 48 MHz crystal, so it is most likely the device's own. Host
tests cover the spans, the grid, the zoom, the floor, the peaks and the colours.

### Logger

The wardriving model applied to the 868 MHz band: walk or drive with it, then put the file on a map to
see where a network is heard and how strongly. While the screen is open the receive runs, so the levels
show before logging starts. The screen shows the frequency, **REC** with the time logged (or *ready*), a
small level bar, the settings line, the RSSI / floor / busy line, what the receive finds (in Auto, the SFs
in use and the readable ones; on a fixed SF, the packet count and the last RSSI), the GPS state (fix, or
why the rows get no position: no GPS, no fix, inside an exclusion zone), an **Exclusion zones** row with
the number set, and while logging the row counts and the name of the file, with its folder, to find it on
the card afterwards. Stop shows the saved name for a few seconds. A tap on the **Exclusion zones** row
opens the GPS [exclusion zones](gps.md#exclusion-zones) panel (also while logging: a change counts from
the next row); Back returns to the Logger.

| Button | What it does |
|--------|--------------|
| **Freq** | Cycles the same frequencies as the Monitor; starts on 869.525 MHz |
| **SF** | **Auto** (the Monitor's sweep: logs which SFs are in use and which are readable), or SF7 to SF12 (decodes and logs every packet) |
| **Sync** | Cycles the sync word: 0x12 (private), 0x34 (public, LoRaWAN), 0x2B (Meshtastic) |
| **Start** | Opens a new file, `/mantis/lora/log-<date>-<time>.csv`, and starts writing; **Stop** saves it |

While it logs, Freq, SF and Sync are locked, and the device does not stand by even with an auto power-off
time set (a walk leaves the screen untouched). Stop, or leaving the screen, saves the file.

The file is a CSV with one header and two kinds of row:

- **activity**, every 2 seconds: the RSSI now, the floor, the peak and the busy percentage, and in Auto
  the SFs in use and the readable ones (`7 9`);
- **packet**, on a fixed SF, for every packet received: RSSI, SNR, length, CRC (1 = good) and the whole
  payload in hex.

```
utc,latitude,longitude,altitude_m,satellites,type,freq_mhz,sf,sync,rssi_dbm,floor_dbm,peak_dbm,busy_pct,sf_in_use,sf_readable,snr_db,length,crc_ok,payload_hex
2026-12-22T20:40:12Z,,,,,activity,869.525,auto,0x12,-82,-113,-80,34,7,7,,,,
2026-12-22T20:40:42Z,,,,,packet,869.525,7,0x12,-82,,,,,,13,45,1,48656C6C6F2C...
```

- **Time**: UTC, from the GPS when it has the date and time, else from the device clock (set its time
  zone and its time from the GPS once, on the Clock and GPS screens, so the two agree).
- **Position**: latitude, longitude, altitude and satellites with a GPS fix; empty without one - the
  radio record is kept anyway, so the Logger also works indoors. Inside a GPS
  [exclusion zone](gps.md#exclusion-zones) the position is left out (only the satellite count stays).

### Messaging

Short text between Mantis units, off-grid, on a channel of your own. Units read each other when they
share the **channel name**, the **key** and the **frequency**; messages are encrypted and authenticated
with the key, so another network, or someone without it, sees an unreadable frame and cannot forge one.
The first LoRa tool that transmits: your own devices only.

The screen has the channel as its title, the frequency and the **airtime left** this hour beneath, then
the chat as cards - the look shared by the messaging tools (see [the chat look](../ui.md#the-chat-look)) -
newest at the bottom: your messages with their state, the others' with the sender's name and signal. The
compose bar at the bottom opens the keyboard (up to 128 characters); the arrows at the top scroll the
history; the sliders button opens **Setup**: your name (sent with each message), the channel, the key
(empty = none: the channel name alone makes the key) and the frequency (the same presets as the other
tools; 868.5 MHz by default, away from 869.525 MHz, where Meshtastic and many private networks sit). While
the screen is open the receive runs; leaving it stops.

| State of a message of yours | Meaning |
|------|---------|
| sending... / sent, waiting... | handed to the radio / on the air, waiting for an acknowledgement |
| delivered, -80 dBm | at least one unit acknowledged it; the signal of the best reply (x2, x3 for more units) |
| no reply | sent twice, nobody acknowledged it (no unit on the channel in range, or a different key) |
| no airtime: wait N min | the duty cycle of the last hour is used up; it was not sent |
| not sent | the radio did not send it |

How it works:

- **Radio**: SF9, 125 kHz, coding rate 4/5, sync word 0x12, 14 dBm (25 mW, the limit of most of the
  868 MHz band).
- **Duty cycle and listen before talk**: as for every send (see [Sending](#sending)). A 40-byte message
  takes about 0.3 s at SF9: on 868.5 MHz (1 %) about a hundred messages an hour.
- **Frame**: `'M' 'X'`, version, type (text or acknowledgement; the Range test's ping and pong and the
  Beacon use the same frame), a one-byte channel id, the sender's id and a random nonce, all in clear and
  authenticated; then the body encrypted with **AES-128-GCM** and an 8-byte tag. The key is the SHA-256
  of the channel name and the key, cut to 128 bits. The sender's id is random, made once per unit and
  kept on the device - not derived from its MAC. A text body is the sender's name and the message (at
  most 187 bytes in all).
- **Delivery**: a unit that receives a message answers with an acknowledgement after a short random
  delay (so two receivers do not collide). With none after 3 seconds the sender sends it once more,
  then marks it "no reply". A repeat is acknowledged again but shown once.
- **History**: the last 30 messages in memory, and every one appended to
  `/mantis/lora/chat-<date>.txt` on the SD card (time, sender, text, signal or final state).

Console, on the S3: `msg` shows the settings, the airtime and the last messages; `msg start` / `stop`,
`msg send <text>`, `msg name <name>`, `msg chan <name> [key]`, `msg freq <MHz>`; `msg selftest`
encrypts a frame and reads it back, and checks that a changed byte and a wrong key are refused.

Checked on the bench: the encryption self-test passes; a message goes out (42 bytes in 316 ms at SF9),
the duty cycle counts it and the C5 goes back to receiving; with no other unit in range it ends "no
reply" after the second try. The exchange was tested against a second radio - a Heltec WiFi LoRa 32 V3
(SX1262) running a test peer built on RadioLib and the same frame code - in both directions: it decoded
and decrypted the Mantis messages and acknowledged them (the Mantis showed "delivered", -55 dBm at a few
metres), and its own messages appeared in the Mantis chat and were acknowledged in turn.

### Range test

Ping and echo between two Mantis units, to see how far the link goes and how strong it is on the way. Open
the Range test on both: each answers the pings it hears with a pong that says how it heard them. On the
unit you carry press **Start**: it sends a ping at regular intervals, and for each one the screen shows
the outcome and the reply time, how the other unit hears you (**They hear you**: the RSSI and SNR it
measured on your ping) and how you hear it (**You hear them**: the RSSI and SNR of its pong), the share
of pings answered and the **distance**, in metres or kilometres:

- **between the units** when both have a GPS fix: the pong carries the answering unit's position
  (encrypted like the rest; never sent from inside one of its exclusion zones), so the distance is the
  real one even if you did not start next to it;
- otherwise **from the start point** - the first fix after Start - which is the distance to the other
  unit when it stays where you started.

The radio signal alone does not give a usable distance: the same RSSI can mean a few hundred metres
behind walls or kilometres in the open, and the reply time is dominated by the processing delays (the
SX1262 has no ranging engine). A bar per ping shows the signal of the reply, red for a ping with no
answer. The device does not stand by while pinging, so the walk can be done with the screen untouched.

- **Channel**: the Messaging one - its frequency, channel name and key; the frames are the Messaging
  frames, encrypted the same way, so a range test only answers units of your channel.
- **SF**: chosen on this screen (7-12), and it must be the same on both units: SF7 for a short, fast
  test, SF12 for the longest range.
- **Interval**: set by the duty cycle of the band for that SF, with a 15 % margin, at least 3 s - about 8 s
  at SF7 and 23 s at SF9 on 868.5 MHz (1 %), a tenth of that on 869.4-869.65 MHz (10 %). The C5 still
  checks every send.
- **Log**: each ping is a row of `/mantis/lora/range-<date>-<time>.csv` - UTC time, position (left out
  inside the GPS exclusion zones), distance and its kind (`units` between the two, `start` from the start
  point), sequence, result (`ok`, `lost`, `no_airtime`, `not_sent`), reply time, RSSI/SNR both ways, SF
  and frequency - ready for a map.

Console, on the S3: `range` shows the state and the last pings; `range start` / `stop`, `range listen`
(answer pings only), `range sf <7-12>`.

Tested against a second SX1262 radio (a test peer built on RadioLib): pings from the Mantis answered 3 of
3, about 425 ms each, -52 dBm / SNR 11 one way and -55 dBm / SNR 10 the other at a few metres; pings from
the peer answered by the Mantis in turn. The distance between the units is covered by host tests; on the
air it needs two units with a GPS fix.

### Beacon

A test beacon, one way: one unit sends, the others listen. Leave a unit sending at a fixed place - on a
roof, a hill - and carry another: it shows how many beacons arrive of those sent and how strong, and
records each one with where it was heard. Unlike the Range test nothing is answered, so the sending unit
needs no reply and any number of units can listen.

The beacon is a Messaging frame of its own type, encrypted with the channel key like the others: a
sequence number, the interval, the power and SF it was sent with, the unit's name (the one set in
Messaging) and, when **Send my position** is on and the unit has a GPS fix outside its exclusion zones,
its position.

The screen: the channel and SF, the frequency, what this unit is doing (sending every so many seconds and
when the next one goes, or listening), how many it sent; then each unit heard, most recent first - its
name, the signal of its last beacon, how many arrived of those it sent (the sequence numbers tell the
missed ones, shown in amber), how long ago, and the distance when it sent its position and this unit has
a fix. A tap on a unit opens its figures: its id, the beacons received and missed, the last signal, the
lowest, average and strongest, the power, SF and interval it sends with, the distance, when it was last
heard, and how many times it was restarted (its sequence went back to the start). The buttons:

- **Setup**: the **spreading factor** (7-12, the same on every unit), the **power** (2, 8, 14 or 20 dBm;
  the sub-band's limit applies, and the screen shows it: 14 dBm on 868.5 MHz), **every** (auto - as often
  as the duty cycle allows -, 10 s, 30 s, 1 min or 5 min, never under the duty cycle's spacing: about 11 s
  at SF7 and 37 s at SF9 on 868.5 MHz) and **Send my position**. Kept on the device; they cannot change
  while sending.
- **Rec** writes each beacon heard to `/mantis/lora/beacon-<date>-<time>.csv`: UTC time, this unit's
  position (left out inside the GPS exclusion zones), the sender's id and name, sequence, missed since the
  previous one, RSSI, SNR, distance, the sender's power, SF and frequency - ready for a coverage map.
  **Stop** saves it, and so does leaving the screen.
- **Send** starts the beacons, at once and then at the interval; **Stop TX** ends them.

The channel, frequency and key are the Messaging ones. The device does not stand by while it sends or
records. Console, on the S3: `lorabeacon` shows the settings, the beacons sent and the units heard;
`lorabeacon start` / `stop`, `lorabeacon send` / `stop send`, `lorabeacon sf <7-12>`, `lorabeacon power`,
`lorabeacon every`, `lorabeacon pos on|off`, `lorabeacon rec` / `stop rec`.

Tested against a second SX1262 radio (the RadioLib test peer used for Messaging, a metre away):

- the peer sending 15 beacons every 4 s at SF9 while the Mantis stopped listening for a while: 10 of 15
  received, 5 missed, -59 dBm / SNR 11, the peer's name, power, SF and interval read;
- the Mantis sending at SF7 every 11 s (auto): every beacon received by the peer, -56 dBm / SNR 12, sent
  at 14 dBm with 20 dBm set (the limit of 868.0-868.6 MHz);
- a recording while the peer sent: one row per beacon, `missed` 0; a peer restarted (its sequence back to
  1) shown as such; a beacon carrying a position, with no fix on the Mantis indoors, shown as *no fix
  here*.

Host tests cover the beacon's body (with and without a position, a name of the longest length, a
truncated or impossible one refused).

### Meshtastic

A Meshtastic node on the device: it reads the mesh and takes part in it, as a handheld that never relays.
It listens with a Meshtastic modem preset - **LongFast** by default: 869.525 MHz, SF11, 250 kHz, sync word
0x2B, a 16-symbol preamble - in the EU 868 band, where each preset's default channel name picks the
frequency slot the way the Meshtastic firmware does (LongFast, MediumFast, ShortFast... at 250 kHz all sit
on 869.525 MHz; LongSlow and LongModerate at 125 kHz on one of two slots; ShortTurbo, 500 kHz, does not fit
the band).

**Reading.** Every Meshtastic packet starts with a 16-byte header in clear: destination, sender, packet id,
hop limit and hop start, and a one-byte **channel hash**. The rest is encrypted with AES-CTR under the
channel key. The channels whose key is known are decrypted and read - the preset's public channel (the key
everybody knows, `AQ==`) and up to three of your own:

- **node info** - long and short name, hardware model, role, and the node's public key;
- **positions** - latitude, longitude, altitude, and the distance from you when the Mantis has a GPS fix
  ("approx." when the node rounds its position on purpose);
- **telemetry** - battery, voltage, channel use and its own airtime;
- **text** - the chat of the channels, and the direct messages to this node.

Packets of other channels stay unreadable without their key: they are counted with their channel hash,
and their senders still appear in the list (the sender is in the clear header). A packet relayed by
several nodes is counted once.

**Taking part.** The Mantis is a node of its own, with the role CLIENT_MUTE (it never repeats other
nodes' packets) and the hardware model PRIVATE_HW:

- **identity**: a random node number, a long and a short name (`Mantis` and four hex digits by default)
  and a Curve25519 key pair, made once and kept on the device;
- **node info**: sent to everybody when the tool starts and every three hours, again when the names
  change, and to a node that asks for it (at most every two minutes per node);
- **channel messages**: text to the public channel or to one of yours, three hops; the card says when
  another node was heard repeating it;
- **direct messages**: encrypted for the receiver with the pair's key - X25519 of the two key pairs,
  hashed, AES-256-CCM with an 8-byte tag - as the current firmware requires (it refuses text sent to it
  under the channel key). Acknowledged by the receiver, sent again twice 20 s apart if the ack does not
  come. The Mantis acknowledges the messages sent to it, with the ack proof of the current firmware (an
  HMAC under the pair's key), and acknowledges the acks that ask for it, as the firmware does for direct
  text;
- **keys**: a direct message needs the receiver's public key, learned from its node info. A Meshtastic
  2.7 node announces itself every three hours and does not answer a request for its node info within 30
  minutes of its last one, so the key may not be there at once; when a node writes to the Mantis without
  it, the Mantis answers "unknown public key" and the node sends its node info at once - its next message
  goes through. The keys learned (and the names) are kept on the device for 16 nodes, so they still work
  after a restart;
- **position**: off by default; rounded (13 bits, about 3 km) or precise; sent every 15 minutes while
  the tool is open with a GPS fix, never from inside a GPS exclusion zone;
- **power**: 20 dBm by default (10 to 22); the C5 keeps the sub-band's limit and the duty cycle (10 % on
  869.4-869.65 MHz) and listens before talking.

The screen: **Nodes** lists the nodes, most recently heard first - the name (or the `!xxxxxxxx` id), the
signal, the hops, how long ago and the distance; a tap opens the node (id, whether its key is known, names,
hardware, role, signal, position, distance, battery) with **Message** (a direct message) and **Get key**.
**Chats** lists the conversations - the public channel, your channels and the direct messages - with their
last message and how many are new; a conversation shows the messages as cards (see
[the chat look](../ui.md#the-chat-look)) and a compose bar that opens the keyboard. **Setup**: the names,
the preset, the position, the power, your channels (**Add**: a name - the default key - or a name and its
key in base64 or hex; tap one to **Remove** it) and **Announce** (node info now).

| State of a message of yours | Meaning |
|------|---------|
| sending... | waiting for the radio (listen before talk, the duty cycle) |
| sent / sent, waiting for the ack | on the air; a direct message waits for its ack |
| sent, repeated N times | a channel message heard repeated by other nodes |
| delivered -50 dBm | the receiver acknowledged it; the signal of the ack |
| not delivered | no ack after three tries, or the radio refused it |
| not sent: its key is unknown | asked for the receiver's key; it did not come within a minute |

Console, on the S3: `mesh` shows this node, the nodes and the chat; `mesh start` / `stop`,
`mesh preset <name|1-8>`, `mesh send <text>` (public channel), `mesh chsend <ch> <text>`,
`mesh dm <!id|name> <text>`, `mesh name <long> [short]`, `mesh pos off|approx|precise`,
`mesh power <dBm>`, `mesh info` (node info now), `mesh key <node>` (ask for its key),
`mesh chan [add <name> [key] | del <n>]`, `mesh log` (the latest packets: header and what became of
each); `mesh selftest` checks AES-CTR (NIST SP 800-38A), the LongFast channel hash, X25519 against RFC 7748
and decrypts a direct message built by an independent implementation (pycryptodome, AES-256-CCM).

Not done: relaying (on purpose), the AES-CCM ("AEAD") channels of the newest firmware, XEdDSA signatures
(the firmware's default policy accepts unsigned packets), traceroute and the remote administration.

Tested against a Heltec WiFi LoRa 32 V3 running the official Meshtastic firmware 2.7.26 (EU_868, LongFast)
at a few metres:

- reading: its text, node info (names, hardware, role, key) and telemetry were received (-47 dBm) and
  decrypted; position reading is covered by host tests, on a Position serialized with the official
  protobuf definitions (the node did not broadcast its own position during the test);
- the node listed the Mantis under its name, with PRIVATE_HW, CLIENT_MUTE and its public key;
- channel messages both ways; the node repeated the Mantis's (shown "repeated 1 time");
- direct messages both ways, encrypted with the pair's key: the Mantis's acknowledged by the node
  ("delivered"), the node's acknowledged by the Mantis, the acks of the acks exchanged with no
  retransmission left; the first message from a node whose key the Mantis did not have was answered
  "unknown public key", and the node's node info followed;
- the packet encodings (header, Data, User, Position, Routing) are compared byte for byte with the
  official protobuf definitions in host tests.

### MeshCore

A MeshCore chat node on the device: it reads the mesh and takes part in it, never repeating. It listens
with a MeshCore radio preset - **EU/UK Narrow** by default: 869.618 MHz, SF8, 62.5 kHz, sync word 0x12, a
16-symbol preamble. The preset (in **Setup**) is one of the community presets of the EU 868 band:

| Preset | Radio | Used in |
|---|---|---|
| EU/UK Narrow | 869.618 MHz, SF8, 62.5 kHz | EU, UK, Switzerland (the current default) |
| Narrow SF7 | 869.618 MHz, SF7, 62.5 kHz | Netherlands, Hungary, Slovakia, Portugal |
| CZ Narrow | 869.432 MHz, SF7, 62.5 kHz | Czech Republic |
| EU/UK Long | 869.525 MHz, SF11, 250 kHz | the former EU/UK default, now deprecated |

**Reading.** A MeshCore packet is a header (route: flood or direct; payload type; version), optional
transport codes, the path - a short hash of each repeater the packet went through - and the payload:

- **adverts** are sent in clear: a node announces its public key (Ed25519), its clock, its type (chat,
  repeater, room server, sensor), an optional position and its name - they fill the node list. Their
  signature is not checked;
- **group messages** are encrypted with the channel key (AES-128 with a 2-byte HMAC-SHA256 tag): the
  **public channel**'s key is published, so its messages are always read; a **#hashtag** channel's key is
  derived from its name, and a private channel needs its key - both can be added in **Setup**;
- **direct messages, requests, responses and returned paths** between other nodes stay encrypted
  between their keys: only the one-byte hashes of the sender and the receiver are visible (shown with
  the node's name when one known node matches), and for a login the sender's whole public key;
- **acks, traces and discover requests / replies** are listed by kind.

A packet relayed by several repeaters is counted once (the payload is the same, only the path grows).

**Taking part.** The Mantis is a chat node of its own:

- **identity**: an Ed25519 key pair made once and kept on the device (its public key is its address; one
  starting 00 or FF is not used, those are reserved), and a name (`Mantis` and four hex digits by
  default);
- **adverts**, signed with that key: a zero-hop one to the neighbours when the tool starts and when the
  name changes; **Advert** (the neighbours) and **Flood it** (through the mesh) send one on request. The
  position goes in it only when chosen in Setup - rounded to two decimals (about 1 km) or precise - and
  never from inside a GPS exclusion zone;
- **channel messages**: "name: text", encrypted with the channel key, by flood; the card says when a
  repeater was heard repeating it;
- **direct messages** to a node whose advert was heard: encrypted with the pair's key - X25519 of the two
  Ed25519 keys turned into their Montgomery form, as MeshCore does; AES-128 with the HMAC tag - by flood.
  The receiver answers with the path the message came by and the ack inside; with no ack after 25 s the
  message goes again (twice). The Mantis acknowledges the direct messages it receives the same way
  (the returned path with the ack); a repeat is acknowledged again but shown once;
- **contacts**: the keys and names of the chat nodes heard are kept on the device (24), so direct messages
  still work after a restart;
- **power**: 20 dBm by default (10 to 22); the C5 keeps the duty cycle and listens before talking.

The screen: **Nodes** lists the nodes whose advert was heard, most recent first - name (or the start of
the key), type, signal, hops, how long ago and, when both have a position, the distance; a tap opens the
node (type, key, signal, hops or zero-hop, the repeaters its advert came through - named when known -,
position, distance, the node's own clock) with **Message**. **Chats** lists the conversations - the
channels and the direct messages - with what is new; a conversation shows the cards and the compose bar,
as in Meshtastic. **Setup**: the name, the preset, the position in the advert, the power, the **Channels**
(**Add** takes `#name` for a hashtag channel, or a name and the key - 16 or 32 bytes, hex or base64 - for a
private one; up to four besides the public channel, kept on the device; tap one to **Remove** it), the
**Traffic** (the count of each kind of packet, and of packets on the frequency that are not MeshCore, then
the latest packets with who sent them to whom), **Advert** and **Flood it**.

Adverts are not frequent. With the firmware's defaults a repeater or room server announces itself to its
direct neighbours every one to four hours once configured (every 2 minutes on a fresh install) and floods
an advert through the mesh every 47 hours; a chat node announces itself when its user asks. So the node
list fills slowly, while group messages and traffic show at once.

Console, on the S3: `meshcore` shows this node, the traffic counts, the nodes, the channels of unknown keys
and the chat; `meshcore start` / `stop`, `meshcore preset [name|1-4]`, `meshcore send <text>` (public
channel), `meshcore chsend <ch> <text>`, `meshcore dm <name|key prefix> <text>`, `meshcore name <name>`,
`meshcore advert [flood]`, `meshcore loc off|approx|precise`, `meshcore power <dBm>`,
`meshcore chan [add <#name | name key> | del <n>]`, `meshcore log`; `meshcore selftest` checks AES-128
(FIPS-197), HMAC-SHA256 (RFC 4231), the public channel's hash (0x11), the key of `#test` against the value
MeshCore publishes, a whole group message built by an independent implementation, an Ed25519 key from its
seed (against pycryptodome) and the pair key of MeshCore's own test key and another (against an
independent computation). Ed25519 comes from the `rweather/Crypto` library (MIT), a build dependency of
the display board.

Not done: repeating (on purpose), logins to repeaters and room servers, requests (status, telemetry),
traces, and checking the signature of the adverts heard.

Tested against a Heltec WiFi LoRa 32 V3 running the official MeshCore companion firmware 1.19.0 (EU/UK
Narrow) at a few metres:

- reading: its adverts (name, type, key, position, its clock; -47 dBm, SNR 11) and its messages on the
  public channel, on `#test` and on a `#mantis` channel added from the touchscreen;
- the node accepted the Mantis's signed advert and added it as a contact;
- channel messages both ways;
- direct messages both ways: the node's to the Mantis decrypted, and acknowledged by the Mantis with the
  returned path - the node received the very ack it expected; the Mantis's to the node received, and its
  returned path with the ack marked it "delivered".

### Reticulum

Reticulum on LoRa, two ways: a reader of the network, and an **RNode** - the LoRa radio of a computer that
runs Reticulum, over the USB cable.

**Radio.** Reticulum has no fixed preset: the frequency, bandwidth, spreading factor and coding rate are
those of the network, set in **Setup** (or by the computer in RNode mode). The default is the example RNode
interface of Reticulum's own configuration: 867.2 MHz, 125 kHz, SF8, coding rate 4/5. The rest is worked
out the way the RNode firmware does it, so that both ends agree:

- sync word 0x12 (0x1424 in the SX126x registers);
- a preamble of 24 ms, at least 18 symbols (6 ms above 30 kbit/s);
- the bandwidth rounded up to one the SX1262 has (7.8, 10.4, 15.6, 20.8, 31.25, 41.7, 62.5, 125, 250 or
  500 kHz);
- the low data rate optimisation on only when a symbol lasts more than 16 ms in whole milliseconds. At
  SF11 and 125 kHz (16.4 ms) it is off, where the Semtech rule would turn it on; the two ends must match
  or nothing decodes, so the C5 takes it from the tool.

**On the air.** Each LoRa frame starts with one header byte: a random sequence number and a split flag. A
Reticulum packet longer than 254 bytes - they go up to 500 - is sent as two frames with the same header
and put back together on reception.

**Reading.** A Reticulum packet has a clear header: the packet type (data, announce, link request,
proof), the destination type, the hops, the destination hash and, when it came through a transport node,
that node's hash.

- **Announces** are in clear. Each one gives a destination: its hash, the public key of its identity,
  the application (named when it is a known one: LXMF, LXMF propagation, NomadNet node, LXST telephony,
  audio call, rnsh, transport probe, remote management), the display name in its app data (LXMF: the
  first item of a msgpack list; older formats: the text itself), and whether it carries a ratchet key or
  a stamp (the extension Reticulum 1.6 appends to the app data). Each announce is **checked**: the
  destination hash against the public key and the application's name hash, and the **Ed25519
  signature** against the key. A destination whose check fails is listed as "not verified".
- **Data, link requests and proofs** are encrypted end to end: the traffic shows their type, destination
  and size.
- A packet masked with an **interface access code** shows only that; one too short to be a Reticulum
  packet is counted as "not Reticulum".

**RNode.** **RNode** on the screen (or `reticulum rnode` on the console) turns the USB console port into
an RNode, the way the RNode firmware 1.86 speaks to Reticulum (KISS frames; it reports the platform ESP32):

1. Reticulum, given an `RNodeInterface` on that port, finds it, sets the frequency, bandwidth, power,
   spreading factor and coding rate, turns the radio on and checks the settings sent back.
2. The packets it hands over go on the air through the C5 - listen before talk, the duty cycle and the
   power limit of the sub-band. The power is reported back as asked (Reticulum checks it); the C5 sends
   at most the sub-band's limit, and the screen shows both. A packet the duty cycle refuses is dropped:
   Reticulum sends again when it needs to.
3. The packets heard with a good CRC go to the computer with their RSSI and SNR. They are also read as
   above, and so are the ones the computer sends.

While the mode is on, the console is silent - no prompt, echo or log. Typing `mantis` and Enter on the
port, or **Stop RNode** on the screen, gives it back. The S3's console is its native USB, and the
computer's serial lines reset the board when it closes the port: after such a reset the RNode mode comes
back by itself, so Reticulum finds it again when it reconnects. An interface for the computer's
Reticulum configuration:

```
[[Mantis]]
  type = RNodeInterface
  enabled = yes
  port = COM9            # the Mantis's USB serial port (/dev/ttyACM0 on Linux)
  frequency = 867200000
  bandwidth = 125000
  txpower = 7
  spreadingfactor = 8
  codingrate = 5
```

The screen: the main page lists the **destinations** whose announces were heard, most recent first - the
name (or the application and the start of the hash), the signal (or "computer" for one announced by the
RNode's host), the hops, how long ago and **signed** or **not verified**; a tap opens one (the
destination and identity hashes in full, the application, the checks, hops and transport, signal,
announces, ratchet and stamp). **Setup**: the preset, the frequency (typed, in MHz), the bandwidth, the
spreading factor (5-12), the coding rate (4/5-4/8), the **Traffic** (the count of each kind of packet,
then the latest packets) and **Self-test**. **RNode** opens the RNode view: what the computer set, the
packets both ways, the ones not sent, and **Stop RNode**. The settings are kept on the device.

Console, on the S3: `reticulum` shows the settings, the counts, the RNode state and the destinations;
`reticulum start` / `stop`, `reticulum preset [n]`, `reticulum set <MHz> <kHz> <SF> <CR>` (for example
`reticulum set 867.2 125 8 5`), `reticulum rnode`, `reticulum log` (the latest packets); `reticulum
selftest` checks an announce made by Reticulum 1.6.2 itself: the identity and destination hashes, the
Ed25519 signature, that a copy with one changed letter is refused, and the name.

Not done: a Reticulum node of its own on the device (identities, links, LXMF messages), and the RNode
commands for a display, Bluetooth, Wi-Fi, the EEPROM and firmware updates - the device does not have them
as an RNode.

Tested with Reticulum 1.6.2 on a computer and the official RNode firmware 1.86 on a Heltec WiFi LoRa 32
V3 (installed with `rnodeconf`), at a few metres, 867.2 MHz, SF8, 125 kHz:

- two Reticulum instances on the computer, one with the Mantis as its RNode, one with the Heltec:
  Reticulum found and configured the Mantis (its settings check passed); announces went both ways;
  packets of 20 and 380 bytes (131 and 483 on the air, the larger in two frames) went both ways, each
  acknowledged by its proof, in 1.0-1.2 s and 2.0-2.2 s; -59 to -68 dBm, SNR about 12;
- when the instance using the Mantis closed the port, the S3 reset, the RNode mode came back, and the
  next instance found it;
- with the Mantis listening (not as an RNode), the Heltec's announces were listed with their name, signal
  and "signed".

Host tests cover the KISS framing, the split and the reassembly, the settings an RNode works out, and
the parsing of packets and of an announce made by Reticulum 1.6.2.

## The plan

The LoRa module was built up one tool at a time, passive first, following this plan; every tool of it is
done. Everything stays within [responsible use](../responsible-use.md): passive monitoring and detection,
two-way use with your own devices, and taking part in the public meshes as an ordinary node under its own
name, respecting the duty cycle of the 868 MHz band. Jamming, flooding a mesh and spoofing other people's
nodes are deliberately out of scope.

**Receive only (passive):**

1. **Monitor** - live RSSI, floor/peak, channel-busy and the SF sweep that shows which spreading factor
   a transmission uses, on a selectable frequency. **Done.**
2. **Sniffer** - capture whole LoRa packets (length, RSSI, SNR, payload, CRC) at a chosen frequency / SF
   / sync word, look at each one and record them to `/mantis/lora` on the SD card. **Done.** On the
   screen the bandwidth is 125 kHz, or the network's when the Scanner opens it; the console `lora sniff`
   takes the others.
3. **Meshtastic node detector** - recognise Meshtastic frames by their presets and sync word and list
   the nodes heard (node id, channel hash, RSSI/SNR, hop limit), without decrypting payloads. **Done**,
   within [Meshtastic](#meshtastic), which also reads the public channel.
4. **Preset / frequency scanner** - visit the frequencies and bandwidths of the known networks of a
   region (EU 868, US 915, EU 433: LoRaWAN, Meshtastic, MeshCore, Reticulum, Mantis) in turn, find which
   carry LoRa and at which SF, and tell the network. **Done** (see [Scanner](#scanner)).
5. **Coarse band waterfall** - step the frequency across 863-870 MHz reading RSSI, for a band-activity
   graph. **Done** (see [Waterfall](#waterfall)), with US 915, EU 433, a zoom and a recording.
6. **Logger** - log the activity and, on a fixed SF, every packet with the GPS position to a CSV on the
   SD card, the wardriving model applied to 868. **Done.**

**Two-way, own devices only (transmit, duty-cycle aware):**

7. **Mantis ↔ Mantis messaging** - short text between two Mantis units on a private channel (off-grid),
   a small protocol of our own. **Done** (see [Messaging](#messaging)).
8. **Range test** - ping/echo between two units showing RSSI/SNR against distance, a field tool.
   **Done** (see [Range test](#range-test)).
9. **Test beacon** - send a known test frame periodically on a private channel for the range test.
   **Done** (see [Beacon](#beacon)), with the listener's side: the beacons missed, the signal, the
   distance and a CSV of where each was heard.

**Mesh-network interoperability (the largest efforts, built last).** All three are LoRa mesh stacks;
with raw access to the SX1262 Mantis can detect them passively and take part as a node. Built
detector-first, then messaging:

10. **Meshtastic** - detect the nodes, read the known channels, and take part as a node: channel messages,
    direct messages encrypted with the pair's key and acknowledged, node info, position. **Done** (see
    [Meshtastic](#meshtastic)); it never relays.
11. **MeshCore** - detect the nodes, read the known channels, and take part as a chat node: signed adverts,
    channel messages, direct messages with the returned path and the ack. **Done** (see
    [MeshCore](#meshcore)); it never repeats.
12. **Reticulum (RNode)** - read the announces and the traffic, and act as an **RNode-compatible LoRa
    interface**: speak the RNode serial protocol so a computer running Reticulum (RNS) uses Mantis as its
    radio. **Done** (see [Reticulum](#reticulum)); a Reticulum node of its own on the device (LXMF
    messaging) is not part of it.

## Notes

On the C5 the SX1262 shares the one SPI host with the W5500 Ethernet controller, the nRF24 and the
CC1101, and only one driver can own it. So the LoRa tools and the [wired Ethernet](ethernet.md) (and the
2.4 GHz and Sub-GHz radios) are mutually exclusive: opening any LoRa tool takes the bus (the wired link
goes down, its status-bar icon disappears). Leaving the screen does not bring
the Ethernet back: it stays down, with the W5500 in reset (its clock disturbs the GPS), until a wired
tool needs it (see [Ethernet](ethernet.md#only-while-a-wired-tool-is-in-use)).
Each takes the bus cleanly from the other; they just do not run at the same instant. If the receive
does not answer - the C5 was still starting, or another tool had the bus - the screen starts it again
after about 2.5 seconds.

One LoRa tool has the radio at a time: leaving a screen stops it, and so does opening another from it
(the Scanner's button, the Waterfall's **Mon**). When the device stands by after its auto power-off
time, the C5 sleeps and the radio with it; on waking, the screen that was open starts its tool again.
While the Logger logs, the Range test pings, the Beacon sends or records, or the Waterfall records, the
device does not stand by.

The screens appear only when the board profile has the LoRa pins. See
[responsible use](../responsible-use.md).
