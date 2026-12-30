[Home](../../README.md) · [Documentation](../README.md)

# monitor - Packet monitor, attack detection, capture

Shows the Wi-Fi traffic on every channel, watches it for attacks, and records it to the SD card
for [Wireshark](https://www.wireshark.org/). Needs Wi-Fi (every board); the capture needs an SD
card. Source: [`src/tools/monitor/`](../../src/tools/monitor/); detection:
[`lib/MantisCore/src/mantis_detect.cpp`](../../lib/MantisCore/src/mantis_detect.cpp).

<p align="center"><img src="../images/ui-monitor.png" alt="Monitor screen" width="200"></p>

## How it listens

The radio is put in **promiscuous mode**: it receives every frame on its channel, addressed to
anyone, and sends nothing, hopping over the channels 250 ms on each (a round of the 13 channels at
2.4 GHz takes about 3 seconds).

With an **ESP32-C5** attached the monitor runs on the C5 and shows **one band at a time** — the two
buttons on the screen switch between 2.4 GHz (channels 1–13) and 5 GHz (channels 36–165); it hops
within the chosen band and streams its figures and alerts to the S3 over the link. A standalone S3
monitors its own 2.4 GHz band.

Frames are counted by kind:

| Kind | What it is |
|------|------------|
| Management | Beacons of the access points, probe requests of devices looking for networks, probe responses, authentication, association, deauthentication |
| Control | Acknowledgements and the short frames that organise who transmits |
| Data | The traffic itself, encrypted on protected networks |

The Wi-Fi radio does one job at a time: opening the monitor stops the [Wi-Fi scanner](wifiscan.md),
and the other way round.

## Attack detection

| Alert | What it means | When it is raised |
|-------|---------------|-------------------|
| **Deauth flood** | Someone sends deauthentication or disassociation frames to throw devices off a network: the first step of many attacks | At least 5 such frames during one watch of a channel and at least 10 a second. A device leaving sends one or two. At most one alert per channel every 10 s |
| **Evil twin** | The same network name is announced **open** by one access point and **protected** by another: a fake copy of a known network, without its password, to make devices join it | The two heard within a minute. Told once a minute per name. Several protected access points with the same name (a mesh, an office) are normal |
| **Karma AP** | One access point announces itself under 4 or more network names: it answers to whatever name a phone asks for (tools such as the "Pineapple") | Once per access point |
| **Beacon flood** | 30 or more new access points within 10 seconds: fake networks broadcast in bulk | Not during the first 30 s, when every network is new. At most once every 30 s |

Alerts appear on the screen (the header turns red for 15 seconds), in the console log, and are
added to `/mantis/alerts.csv` on the SD card with time, channel, addresses and name. The deauth
alert gives the sender and the target (*everyone* for a broadcast deauthentication).

The detection is tested on the PC (`pio test -e native`, suite `test_detect`): the attacks are
simulated frame by frame, together with the normal traffic that must not raise an alert. Mantis
never transmits, so it cannot generate an attack to test itself on the air.

## Capture

`capture start` (or **Rec** on the screen) records every frame the monitor receives into
`/mantis/cap-<date>-<time>.pcap`:

- **PCAP** format with a **radiotap** header: Wireshark shows for each frame its channel
  (frequency) and its signal in dBm.
- The first **512 bytes** of each frame are kept: every header, and the beginning of the data.
  `capture snap 2346` keeps whole frames; `capture snap 128` makes smaller files.
- Frames go through a 512 KB buffer in PSRAM (16 KB on boards without; the C5 has its PSRAM since
  0.1.7), emptied to the card by a
  task of its own: the radio is never slowed down. If the card cannot keep up, frames are counted
  as *dropped*.
- The 4 bytes of the frame check sequence are left out: the Wi-Fi driver does not deliver a valid
  one in promiscuous mode, and Wireshark would mark every frame as damaged.
- Capturing on one channel misses nothing on it; hopping records a little of every channel.

On the two-board device the capture runs on the **ESP32-C5** and streams the
PCAP over the 115200-baud link to the S3's SD card. A full-rate capture does not fit that link, so
the Monitor's **Rec** button captures the **WPA handshake (EAPOL) only** — tiny, and the one thing
worth catching over the link; it works on 5 GHz too. The full-frame capture above is the standalone
path on a board with its own radio.

Get the file without removing the card:

```sh
python tools/sdget.py COM9 /mantis/cap-20261206-023045.pcap
```

then open it in Wireshark. **Read [Responsible use](../responsible-use.md) first**: a capture
contains the traffic of everyone around.

## Commands

| Command | What it does |
|---------|--------------|
| `monitor` | State, frames per second by kind, frames per second on each channel, alerts |
| `monitor start` | Starts, hopping over the channels |
| `monitor start 6` | Starts on channel 6 |
| `monitor hop` | Back to hopping |
| `monitor band <1\|2>` | Monitors one band: 1 = 2.4 GHz, 2 = 5 GHz (the two-board monitor on the C5) |
| `monitor channel 6` | Stays on channel 6 |
| `monitor alerts` | The alerts, newest first |
| `monitor clear` | Forgets the alerts (the file on the card stays) |
| `monitor stop` | Stops; also stops a capture |
| `capture start [channel]` | Starts a capture, and the monitor if needed |
| `capture` | Frames, size and dropped frames of the capture |
| `capture stop` | Ends the capture and closes the file |
| `capture snap <bytes>` | Bytes kept of each frame, 64 to 2346 (before starting) |

On the reference build, on channel 1:

```
mantis> monitor
  on channel 1
  frames/s  total 74  management 39  control 26  data 9
            beacons 39  probe requests 0  deauth 0
  ch      1    2    3    4    5    6    7    8    9   10   11   12   13
  /s     74   24    0    0   12    0    0    0    0    0    0    0    0
  0 alerts
  capturing to /mantis/cap-20261206-022401.pcap: 1507 frames, 373 KB, 0 dropped
```

## Screen

**Monitor** in the menu starts the monitor on the 2.4 GHz band.

- One bar per channel of the band being watched, frames per second on a logarithmic scale, the
  channel being listened to in white. The header shows the band and the current channel.
- Below: frames per second by kind, beacons, probe requests and deauthentication frames (red when
  there are any), and the number of alerts: tap it, or the red header, for the list.

| Button | Action |
|--------|--------|
| 2.4 GHz | Watch the 2.4 GHz band (channels 1–13) |
| 5 GHz | Watch the 5 GHz band (channels 36–165, needs the ESP32-C5) |
| Rec / Stop | Starts or ends a capture; the header shows **REC**. On the two-board device this is a handshake (EAPOL) capture streamed to the SD |

The highlighted band button is the one in use; the other switches to its band. Until the C5 has
streamed the band's channels the graph shows *measuring…*.

Going back to the menu stops the monitor, unless a capture is running: it then goes on in the
background, until `capture stop`, **Stop**, or another tool takes the radio.
