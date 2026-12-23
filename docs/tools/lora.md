# lora - 868 MHz LoRa radio (SX1262)

A Semtech **SX1262** long-range radio (a Waveshare **Core1262-868M** module) for the 868 MHz band. On
Mantis the radio is on the **ESP32-C5**, on the SPI backbone it shares with the W5500, the nRF24 and the
CC1101 (see [Notes](#notes) and the [wiring map](../hardware/wiring.md#lora-core1262-868m)); the
tool runs on the C5 and the S3 drives it over the board link, so the screen on the S3 renders the C5's
data unchanged. Source: [`src/tools/lora/`](../../src/tools/lora/) and, for the tools that run on the S3,
[`src/tools/loralog/`](../../src/tools/loralog/) (the Logger) and
[`src/tools/loramsg/`](../../src/tools/loramsg/) (Messaging), [`src/tools/lorarange/`](../../src/tools/lorarange/)
(Range test), [`src/tools/meshtastic/`](../../src/tools/meshtastic/) (Meshtastic) and
[`src/tools/meshcore/`](../../src/tools/meshcore/) (MeshCore); the low-level SX126x access is in
[`src/drivers/sx1262_radio`](../../src/drivers/), the time on air and the duty cycle in
[`lib/MantisCore/src/mantis_lora_airtime`](../../lib/MantisCore/src/), the Messaging frame in
[`mantis_loramsg`](../../lib/MantisCore/src/) and the Meshtastic and MeshCore packet reading in
[`mantis_meshtastic`](../../lib/MantisCore/src/) and [`mantis_meshcore`](../../lib/MantisCore/src/), all
with host tests.

Seven tools work today, as screens under Modules → LoRa: the **Monitor**, to look at a frequency and
find which spreading factor a transmission uses; the **Sniffer**, to read the packets once you know it
and record them on the SD card; the **Logger**, to record the activity with the GPS position as you
move, for a map of where a network is heard; **Messaging**, short encrypted text between Mantis units -
the first tool that transmits; the **Range test**, ping and echo between two units with the signal
both ways against the distance; **Meshtastic**, the nodes heard and the public channel's chat; and
**MeshCore**, its nodes, the chat of the channels whose key is known and the traffic - the last two
passively. More LoRa tools are planned (see [Planned tools](#planned-tools)).

## How it works

Both screens drive one receive mode on the C5: the SX1262 listens continuously at the chosen frequency
(LoRa modulation, bandwidth 125 kHz) and the tool reads its instantaneous RSSI several times a second.
From that stream it keeps:

- the **current** level,
- a rolling **noise floor** (the minimum over the last 64 readings) and **peak** (the maximum),
- a **busy** percentage - the share of those readings more than 8 dB above the floor, i.e. how often
  the channel carries energy.

RSSI measures **energy**, so it reacts to any transmitter in the receiver's bandwidth, whatever the
modulation. Reading LoRa packets needs more: the receiver has to match the transmitter's **spreading
factor** (SF) and **sync word**, not only its frequency. The two screens split that work:

- **SF sweep** (Monitor). The receiver listens at SF7 to SF12 in turn, with the sync word 0x12,
  staying longer on the slow factors (about 120 ms for SF7-SF9, up to about 520 ms for SF12, because
  their preambles last longer). What it hears at an SF decides the mark:
  - a **header**: a packet of this SF and sync word is coming in. The sweep waits for its end instead
    of moving on, and marks the SF **readable** if the CRC checks out (in use, if it does not);
  - a **preamble and no header** within about 24 symbols: a packet of another network (another sync
    word) - or a false trigger, since a strong signal at one SF can set the preamble detector at
    another. A channel-activity detection (CAD) at this SF tells which: it correlates the chirps of
    that SF only, whatever the sync word. The SF is marked **in use** only if the CAD confirms.

  After activity at an SF the sweep stays on it for 2 seconds, to catch the packets that follow. A
  mark clears after about 4 seconds with nothing heard at that SF.
- **Fixed SF** (Sniffer). The receiver stays on one SF and one sync word and captures every packet:
  RSSI, SNR, length, payload and whether the CRC checks out.

Receive only: neither screen transmits.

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
| `lora scan [MHz] [secs]` | Runs the Monitor's SF sweep (default 868.3 MHz, 20 s, at most 40) and lists, per SF, the preambles heard, those confirmed by a CAD, the headers and the packets decoded with sync 0x12 |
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
  scanning 869.525 MHz for 40 s (listen per SF; decode tries sync 0x12; CAD checks)...
  SF7 : preamble  75  CAD-ok  69  header   4  decoded   4   DECODED (sync 0x12)
  SF8 : preamble   0  CAD-ok   0  header   0  decoded   0   -
  SF9 : preamble   3  CAD-ok   0  header   0  decoded   0   -
  SF10: preamble   2  CAD-ok   0  header   0  decoded   0   -
  SF11: preamble   3  CAD-ok   0  header   0  decoded   0   -
  SF12: preamble   0  CAD-ok   0  header   0  decoded   0   -
  1 SF(s) with a signal at 869.525 MHz
```

In that run one network was on the air at SF7: most of its packets use another sync word (preambles
confirmed by the CAD), a few use 0x12 and decode. The preambles at SF9-SF11 were false triggers from
that strong SF7 signal, and the CAD rejected them.

## Screen

**Modules → LoRa** is a page that lists the LoRa tools, each its own screen: the **Monitor**, the
**Sniffer**, the **Logger**, **Messaging**, the **Range test**, **Meshtastic** and **MeshCore**, which
work, and the planned **Reticulum**, a page that says what it will do, marked "planned" until it is
built (see [Planned tools](#planned-tools)).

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
Monitor saves nothing and runs while the screen is open.

### Sniffer

The read-and-record screen. It stays on one frequency, SF and sync word, with the bandwidth at 125 kHz:
set them to the target, or to what the Monitor found. The header shows the frequency, the packet count
and a small activity bar; under it, the SF and sync word in use. The list shows the six most recent
packets, newest first - RSSI, length and the first bytes - in green when the CRC checks out, in red when
it does not. Tap a packet to see it whole: length, CRC, RSSI, SNR and the payload in hex (the first 48
bytes; the SD recording has all of it). A tap, or Back, returns to the list.

The footer has four buttons:

| Button | What it does |
|--------|--------------|
| **Freq** | Cycles the same frequencies as the Monitor; starts on 869.525 MHz |
| **SF** | Cycles SF7 to SF12 |
| **Sync** | Cycles the sync word: 0x12 (private), 0x34 (public, LoRaWAN), 0x2B (Meshtastic) |
| **Rec** | Asks for a label and records to `/mantis/lora/<label>.txt` on the SD card; **Stop** closes the file |

A recording starts with a header line and the packets already on the screen, oldest first (with the 48
bytes kept for the screen), then adds every new packet with its full payload - one line each with RSSI,
SNR, CRC, length and the payload in hex. The label names the file (letters, digits, `-` and `_`; a space
becomes `_`); a label already used is overwritten. Leaving the screen closes the recording.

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

The screen shows the channel and its frequency, this unit's name and the **airtime left** this hour, then
the chat, newest at the bottom: your messages with their state, the others' with the sender's name and
signal. **Write** opens the keyboard (up to 150 characters); the arrows scroll the history; **Setup**
sets your name (sent with each message), the channel, the key (empty = none: the channel name alone makes
the key) and the frequency (the same presets as the other tools; 868.5 MHz by default, away from
869.525 MHz, where Meshtastic and many private networks sit). While the screen is open the receive runs;
leaving it stops.

| State of a message of yours | Meaning |
|------|---------|
| sending... / sent, waiting... | handed to the radio / on the air, waiting for an acknowledgement |
| delivered, -80 dBm | at least one unit acknowledged it; the signal of the best reply (x2, x3 for more units) |
| no reply | sent twice, nobody acknowledged it (no unit on the channel in range, or a different key) |
| no airtime: wait N min | the duty cycle of the last hour is used up; it was not sent |
| not sent | the radio did not send it |

How it works:

- **Radio**: SF9, 125 kHz, coding rate 4/5, sync word 0x12, 14 dBm (25 mW, the limit of most of the
  868 MHz band; the C5 caps the power to the sub-band's limit).
- **Duty cycle**: the C5 counts the airtime of every send over a rolling hour, per the ETSI sub-band of the
  frequency - 1 % (36 s an hour) on 868.0-868.6 MHz, 10 % on 869.4-869.65 MHz, 0.1 % on 868.7-869.2 MHz -
  and refuses a send that does not fit. A 40-byte message takes about 0.3 s at SF9. The count is kept in
  the C5's memory: a restart of the C5 starts the hour afresh.
- **Frame**: `'M' 'X'`, version, type (text or acknowledgement), a one-byte channel id, the sender's id
  and a random nonce, all in clear and authenticated; then the body encrypted with **AES-128-GCM** and an
  8-byte tag. The key is the SHA-256 of the channel name and the key, cut to 128 bits. The sender's id is
  random, made once per unit and kept on the device - not derived from its MAC. A text body is the
  sender's name and the message (at most 187 bytes in all).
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
answer. The device does not stand by
while pinging, so the walk can be done with the screen untouched.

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

### Meshtastic

The Meshtastic nodes in range and the public channel, passively (receive only). It listens with a
Meshtastic modem preset - **LongFast** by default: 869.525 MHz, SF11, 250 kHz, sync word 0x2B, a 16-symbol
preamble - in the EU 868 band, where each preset's default channel name picks the frequency slot the way
the Meshtastic firmware does (LongFast, MediumFast, ShortFast... at 250 kHz all sit on 869.525 MHz;
LongSlow and LongModerate at 125 kHz on one of two slots; ShortTurbo, 500 kHz, does not fit the band).

Every Meshtastic packet starts with a 16-byte header in clear: destination, sender, packet id, hop limit
and hop start, and a one-byte **channel hash**. The rest is encrypted with AES-CTR under the channel key.
The default public channel uses the key everybody knows (`AQ==`), so its packets are decrypted and read:

- **node info** - long and short name, hardware model, role;
- **positions** - latitude, longitude, altitude, and the distance from you when the Mantis has a GPS fix
  ("approx." when the node rounds its position on purpose);
- **telemetry** - battery, voltage, channel use and its own airtime;
- **text** - the public chat.

Packets of other channels stay unreadable without their key: they are counted with their channel hash,
and their senders still appear in the list (the sender is in the clear header). A packet relayed by
several nodes is counted once.

The screen lists the nodes, most recently heard first: the name (or the `!xxxxxxxx` id), the signal, the
hops, how long ago and the distance; a tap opens the node (id, names, hardware, role, signal, channel,
position, distance, battery, channel use). **Chat** shows the public messages, newest at the bottom;
**Preset** cycles the presets; the arrows scroll.

A node shows as `!xxxxxxxx` until its node info is heard, and that can take a while: with the default
settings a Meshtastic 2.7 node sends its node info every three hours (and not twice within ten minutes),
its position at long intervals on the default channel, and its device telemetry only to its own app.
Text goes out as soon as it is written.

Console, on the S3: `mesh` lists the nodes - with, when known, the short name, hardware and role, the
kind of the last packet, the position and the telemetry - and the chat; `mesh start` / `stop`,
`mesh preset <name|1-8>`; `mesh selftest` checks the AES-CTR decryption against the NIST SP 800-38A
vector and the LongFast channel hash (8, as in Meshtastic).

Tested against a Heltec WiFi LoRa 32 V3 running the official Meshtastic firmware 2.7.26 (EU_868, LongFast,
default channel) at a few metres: its text messages, its node info (long and short name, hardware, role)
and device telemetry sent from its client were received (-47 dBm, SNR 5-6), decrypted and shown - the node
listed under its name, the detail filled in, the messages in the chat. A position sent from its client went
out with the precision field only, no coordinates, and the firmware's own position broadcast did not come
during the test; reading positions is covered by host tests, on a Position serialized with the official
Meshtastic protobuf definitions.

### MeshCore

The MeshCore nodes in range, the channels whose key is known and the traffic, passively (receive only).
It listens with a MeshCore radio preset - **EU/UK Narrow** by default: 869.618 MHz, SF8, 62.5 kHz, sync
word 0x12, a 16-symbol preamble. **Preset** cycles the community presets of the EU 868 band:

| Preset | Radio | Used in |
|---|---|---|
| EU/UK Narrow | 869.618 MHz, SF8, 62.5 kHz | EU, UK, Switzerland (the current default) |
| Narrow SF7 | 869.618 MHz, SF7, 62.5 kHz | Netherlands, Hungary, Slovakia, Portugal |
| CZ Narrow | 869.432 MHz, SF7, 62.5 kHz | Czech Republic |
| EU/UK Long | 869.525 MHz, SF11, 250 kHz | the former EU/UK default, now deprecated |

A MeshCore packet is a header (route: flood or direct; payload type; version), optional transport codes,
the path - a short hash of each repeater the packet went through - and the payload. What can be read
without being part of the network:

- **adverts** are sent in clear: a node announces its public key, its clock, its type (chat, repeater,
  room server, sensor), an optional position and its name - they fill the node list. The advert's
  signature is not checked;
- **group messages** are encrypted with the channel key (AES-128 with a 2-byte HMAC-SHA256 tag): the
  **public channel**'s key is published, so its messages are always read; a **#hashtag** channel's key is
  derived from its name, and a private channel needs its key - both can be added under **Keys**;
- **direct messages, requests, responses, returned paths and logins** stay encrypted between two nodes'
  keys: only the one-byte hashes of the sender and the receiver are visible (shown with the node's name
  when one known node matches), and for a login the sender's whole public key;
- **acks, traces and discover requests / replies** are listed by kind (a discover reply carries the node's
  type, its SNR and its key).

A packet relayed by several repeaters is counted once (the payload is the same, only the path grows).

The screen has three views:

- **Nodes** - the nodes whose advert was heard, most recent first: name (or the start of the key), type,
  signal, hops, how long ago and, when both have a position, the distance; a tap opens the node (type,
  key, signal, hops or zero-hop, the repeaters its advert came through - named when known -, position,
  distance, the node's own clock, adverts heard).
- **Chat** - the group messages of the known channels, newest at the bottom, with the sender's name, the
  channel (when not the public one), the time and the signal. **Keys** lists the channels with their
  message count: **Add** takes `#name` for a hashtag channel, or a name and the key (16 or 32 bytes, in
  hex or base64) for a private one - up to four besides the public channel, kept on the device; tap one
  to select it for **Remove**.
- **Traffic** - the count of each kind of packet (and of packets on the frequency that are not MeshCore),
  then the latest packets with who sent them to whom.

Adverts are not frequent. With the firmware's defaults a repeater or room server announces itself to its
direct neighbours every one to four hours once configured (every 2 minutes on a fresh install) and
floods an advert through the mesh every 47 hours; a chat node announces itself when its user asks. So
the node list fills slowly, while group messages and traffic show at once.

Console, on the S3: `meshcore` shows the state, the traffic counts, the nodes, the channels of unknown
keys and the chat; `meshcore start` / `stop`, `meshcore preset [name|1-4]` (without a name it lists
them), `meshcore chan` lists the channels - `chan add <#name | name key>`, `chan del <n>` -, `meshcore log`
the latest packets; `meshcore selftest` checks AES-128 (FIPS-197), HMAC-SHA256 (RFC 4231), the public
channel's hash (0x11), the key of `#test` against the value MeshCore publishes, and decrypts a whole group
message built by an independent implementation.

Tested against a Heltec WiFi LoRa 32 V3 running the official MeshCore companion firmware 1.19.0 (EU/UK
Narrow) at a few metres: its flood advert filled the node list - name, type, key, position, its clock -
at -47 dBm, SNR 11; its messages on the public channel, on `#test` and on a `#mantis` channel added from
the touchscreen were decrypted and shown in the chat; a direct message it sent to another contact appeared
in the traffic with the sender's name and the receiver's hash.

## Planned tools

The LoRa module is built up one tool at a time, passive first. Everything below stays within
[responsible use](../responsible-use.md): passive monitoring and detection, and two-way use only with
your **own** devices, respecting the ~1% duty-cycle limit on 868 MHz. Jamming, flooding a mesh and
spoofing other people's nodes are deliberately out of scope.

**Receive only (passive):**

1. **Monitor** - live RSSI, floor/peak, channel-busy and the SF sweep that shows which spreading factor
   a transmission uses, on a selectable frequency. **Done.**
2. **Sniffer** - capture whole LoRa packets (length, RSSI, SNR, payload, CRC) at a chosen frequency / SF
   / sync word, look at each one and record them to `/mantis/lora` on the SD card. **Done.** On the
   screen the bandwidth is 125 kHz; the console `lora sniff` takes the others.
3. **Meshtastic node detector** - recognise Meshtastic frames by their presets and sync word and list
   the nodes heard (node id, channel hash, RSSI/SNR, hop limit), without decrypting payloads. **Done**,
   within [Meshtastic](#meshtastic), which also reads the public channel.
4. **Preset / frequency scanner** - the SF part is in the Monitor (its sweep, on the frequency chosen with
   Freq). Still to build: an automatic sweep of the frequencies and bandwidths - the EU868 channels, 915 /
   433 and the common Meshtastic presets - to find which band and preset carries traffic, the way the
   Sub-GHz frequency scan works.
5. **Coarse band waterfall** - step the frequency across 863-870 MHz reading RSSI, for a band-activity
   graph.
6. **Logger** - log the activity and, on a fixed SF, every packet with the GPS position to a CSV on the
   SD card, the wardriving model applied to 868. **Done.**

**Two-way, own devices only (transmit, duty-cycle aware):**

7. **Mantis ↔ Mantis messaging** - short text between two Mantis units on a private channel (off-grid),
   a small protocol of our own. **Done** (see [Messaging](#messaging)).
8. **Range test** - ping/echo between two units showing RSSI/SNR against distance, a field tool.
   **Done** (see [Range test](#range-test)).
9. **Test beacon** - send a known test frame periodically on a private channel for the range test.

**Mesh-network interoperability (own nodes only; the largest efforts, built last).** All three are LoRa
mesh stacks; with raw access to the SX1262 Mantis can detect them passively and, on your own network,
take part. Built detector-first, then messaging:

10. **Meshtastic** - detect nodes and read the public channel: **done** (see [Meshtastic](#meshtastic)).
    Still to build: **messaging**: join as a node on your own channel to
    send and receive text and read the node database. Feasible because we drive the radio directly (the
    reason an AT-command module was rejected); the heaviest piece is the Meshtastic stack itself - the
    exact LoRa PHY per region/preset, the AES-encrypted packet format, protobufs and the flood routing.
11. **MeshCore** - detect its nodes and read the public and known channels: **done** (see
    [MeshCore](#meshcore)). Still to build: take part on your own MeshCore network (its own routing and
    packet format, Ed25519 identities and per-contact encryption; lighter than Meshtastic but still a
    full stack).
12. **Reticulum (RNode)** - act as an **RNode-compatible LoRa interface**: speak the RNode serial
    protocol so a host running Reticulum (RNS) uses Mantis as its radio, and/or detect Reticulum LoRa
    traffic. This turns Mantis into a Reticulum radio rather than a standalone node.

Which mesh stacks to support, and in what order, is a product decision - Meshtastic is the most widely
used, so it comes first; MeshCore and Reticulum follow by demand.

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

The screens appear only when the board profile has the LoRa pins. See
[responsible use](../responsible-use.md).
