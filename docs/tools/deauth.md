[Home](../../README.md) · [Documentation](../README.md)

# deauth - Deauthentication and WPA handshake

> **Transmits.** Use the deauth tool only on networks you own, or that you are authorized **in
> writing** to test. Read [Responsible use](../responsible-use.md) first. On any other network it
> is illegal in most countries.

Sends 802.11 deauthentication frames to one access point you choose, to test it and to capture the
WPA handshake of the reconnection. Needs Wi-Fi (every board). The handshake capture needs an SD
card. Source: [`src/tools/deauth/`](../../src/tools/deauth/).

<p align="center"><img src="../images/ui-deauth.png" alt="Deauth screen" width="200"></p>

## What it is for

A deauthentication frame tells a device to disconnect from a network. It is a standard part of a
Wi-Fi security audit:

- **802.11w / PMF test**: a network with Protected Management Frames ignores deauth frames. If the
  deauth disconnects your devices, the network is **not** protected and should be.
- **WPA handshake capture**: when a device reconnects it performs the four-way WPA handshake. The
  capture saves it; with it you can test the strength of your own password offline (aircrack-ng,
  hashcat). The handshake does not reveal the password: it lets you try guesses against it.

Mantis aims at **one** access point that is in the Wi-Fi scanner table, so you always know what
you are pointing at. It has no "deauth every network" mode and no jamming:
see [Responsible use](../responsible-use.md#what-mantis-does-not-do).

## Screen

**Deauth**, in the **Attacks** category of the menu:

1. It lists the networks the scanner has seen. **Tap your own network.**
2. A confirmation shows the target, with a reminder that this is for your own networks.
3. **Deauth 10 s** sends deauth frames for ten seconds. **Capture handshake** kicks the clients
   for a few seconds, then listens and saves the handshake to the SD card.
4. The screen shows the state live (frames sent, time left, or "handshake captured").

Leaving the screen stops the attack.

## Commands

| Command | What it does |
|---------|--------------|
| `deauth <bssid>` | Deauth that access point for 10 s (broadcast, all its clients) |
| `deauth <bssid> <client>` | Only that client of it |
| `deauth <bssid> <seconds>` | For a given time, up to 120 s |
| `deauth stop` | Stops |
| `handshake <bssid> [kick s]` | Kicks the clients, then captures the WPA handshake to the SD card |

The BSSID must be in the scanner table: run `wifi scan` first. On the reference build, against the
author's own network:

```
mantis> handshake 02:00:5E:10:00:02
  handshake on "HomeNet" 02:00:5E:10:00:02, channel 1
  kicking 3 s, then listening 20 s.
...
  handshake: captured: 4 EAPOL frames in /mantis/cap-20261206-031234.pcap - a full WPA handshake
```

Copy the file to the PC with [`tools/sdget.py`](storage.md#copying-files-to-the-pc) and open it in
Wireshark, or feed it to aircrack-ng / hashcat to audit your password:

```sh
python tools/sdget.py COM9 /mantis/cap-20261206-031234.pcap
aircrack-ng -w wordlist.txt cap-20261206-031234.pcap
```

## How it works

The deauth frames are injected with `esp_wifi_80211_tx`. From IDF 5 the Wi-Fi library blocks this
for deauth frames; Mantis overrides the check (`ieee80211_raw_frame_sanity_check`), which is why
`platformio.ini` passes `-Wl,--allow-multiple-definition`. The deauth and the capture take turns on
the one radio: `handshake` kicks first, then listens, so nothing is missed.

With an **ESP32-C5** attached the deauth and the handshake run on the C5 (`c5::deauthKick`,
`c5::handshake`), whose radio **reaches targets the S3 cannot hear, 5 GHz included**; the captured
handshake (EAPOL) streams over the link to the S3's SD card. A standalone S3 injects and captures on
its own 2.4 GHz radio.

A deauth works only on **WPA2** and open networks. **WPA3** and any network with 802.11w ignore
it — which is exactly what the test checks.
