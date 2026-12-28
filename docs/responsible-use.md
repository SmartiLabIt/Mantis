[Home](../README.md) · [Documentation](README.md)

# Responsible use

Mantis works with radio traffic. Most of what it does is listen; a few tools also transmit. Some of
this is legal only on your own networks and devices, or with written permission, and a crime
otherwise — and the difference does not depend on how easy the device makes it. Read this page
before using the radio tools.

## What Mantis does

**Listening (any network, almost always legal):** the Wi-Fi and Bluetooth scanners, the packet
monitor, the capture and the attack detection only receive. Seeing that a network or a device
exists, its name, channel and signal, is what every phone does.

**Transmitting (your own networks, or with written permission):** the **deauth tool** sends
deauthentication frames to one access point you name, to:

- test whether a network is protected against them (802.11w / PMF);
- force a reconnection and capture the WPA handshake, to audit your own password offline.

This is the standard technique of a Wi-Fi security audit. It is aimed at **one** target that you
have scanned, so you always know what you are pointing at.

The other tools that transmit work the same way, on one target you choose:

- the **ARP man-in-the-middle** ([arpmitm](tools/arpmitm.md)) relays the traffic of one host on a
  wired network you own or may test, and heals the ARP caches when it stops;
- **MouseJack injection** ([mousejack](tools/mousejack.md)) types keystrokes into one wireless
  keyboard dongle you own;
- the **NFC** tool ([nfc](tools/nfc.md)) writes, clones or emulates a tag, for your own tags and
  cards;
- the **infrared** tool ([ir](tools/ir.md)) replays a remote you learned and runs the TV power-off
  sweep, for your own equipment;
- the **sub-GHz** tool ([subghz](tools/subghz.md)) replays a fixed-code remote you own,
  such as that of your gate or your doorbell. It does not try codes and does not get around rolling ones.

## What Mantis does not do

- **Indiscriminate deauth** ("deauth every network in range"): it would disconnect devices you are
  not allowed to touch.
- **Jamming** a frequency or a channel: it is not a targeted test, it drowns the band for
  everyone in range, and it is illegal almost everywhere — including on your own property, because
  the spectrum is shared.
- **Beacon or Bluetooth spam**: flooding the air with fake networks or devices hits everyone
  around. (Mantis *detects* a beacon flood; it does not make one.)
- **Cracking passwords or breaking in.**

These are left out on purpose, because the line of Mantis is not "receive versus transmit": it is
**a target you own or are authorized to test, versus the whole band and everyone on it**. The
first is a security audit; the second is interference with other people. Changes that add the
second will not be part of this project.

## Rules of thumb

- **Your own networks and devices:** scan, capture and analyse them as you like.
- **Someone else's network or device:** only with their permission, preferably in writing, and
  within the scope they agreed to. A penetration test without a written scope is not a test.
- **Public places:** seeing that a network exists, its name and its channel is normal: every
  phone does it. Recording or reading the content of other people's traffic is not.
- **Captured data** can contain personal data (device addresses, network names, traffic). Keep
  it only as long as you need it, do not publish it, delete it when you are done.

## Packet capture

The [capture](tools/monitor.md#capture) records every frame on the air, not only those of your
network: device addresses, network names, and the data frames of everyone around. On protected
networks the data is encrypted; on **open** networks it is readable. So:

- capture on the channel of your own network, for the time you need;
- to study how the air is used rather than what is said, keep only the headers:
  `capture snap 128`;
- do not open, keep or share the traffic of other people's networks;
- delete the files when you are done (`/mantis/cap-*.pcap` on the SD card).

The detection of attacks does not need a capture: the monitor alone raises the alerts.

## LoRa (868 MHz)

The [LoRa tools](tools/lora.md) listen to the 868 MHz band, and some transmit:

- **Messaging**, the **Range test** and the **Beacon** talk only with other Mantis units, on a channel of
  your own; the Beacon sends at the interval you set, never more often than the duty cycle allows.
- **Meshtastic** and **MeshCore** take part in those meshes the way an ordinary node does: under an
  identity made on the device and a name of their own, on the public channels and on your own. They
  never relay or repeat other nodes' packets, never send in another node's name, and announce themselves
  at the pace of the firmware (Meshtastic node info every three hours; a MeshCore advert to the
  neighbours when the tool starts, through the whole mesh only when you ask).
- **Reticulum** reads the announces and the traffic of a Reticulum network; as an **RNode** it sends what
  the computer's Reticulum hands it, on the settings the computer chose. That computer decides what goes
  on the air (its announces, and, if you enable transport on it, the packets it forwards for others); the
  Mantis still keeps the duty cycle and the power limit of the sub-band.
- Every send keeps the band's **duty cycle** (counted on the C5 per sub-band: 1 % of the hour on most of
  the band, 10 % on 869.4-869.65 MHz) and **listens before talking**, so it does not start over a packet
  already on the air.
- A public channel is public: what you write there is read by every node in range and can be carried
  further (by repeaters, and by gateways to the internet). A direct message is encrypted between two
  devices, not hidden from their owners.
- Reading a channel whose key you were given is what every node of that channel does; adding the key of a
  private channel you were not given is not.

Jamming the band, flooding a mesh with packets and impersonating other nodes are left out, as everywhere
else in Mantis.

## The law

Laws differ from country to country, and this is not legal advice. In general:

- unauthorised access to a computer system or network is a crime almost everywhere
  (in Italy, article 615-ter of the Criminal Code);
- intercepting the content of communications that are not meant for you is a crime in most
  countries (in Italy, article 617-quater of the Criminal Code);
- in the European Union, personal data in captures falls under the GDPR;
- transmitting on radio frequencies is regulated: Mantis keeps to what the ESP32 and the
  modules are certified for.

When in doubt, do not capture: ask the owner of the network, or a lawyer.

## Reporting a security problem

If you find a problem in Mantis itself that could put its users at risk, write to SmartiLab
through [smartilab.it](https://smartilab.it) instead of opening a public issue.
