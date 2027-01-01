[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 11 · Responsible use & the law

Mantis works with radio traffic. **Most of what it does is listen**; a few tools transmit. Some of this
is legal only on your own networks and devices, or with written permission, and a crime otherwise — and
the difference does **not** depend on how easy the device makes it. This chapter is the short version;
the canonical page is [Responsible use](../responsible-use.md).

## 11.1 What Mantis does

**Listening (any network, almost always legal).** The Wi-Fi and Bluetooth scanners, the packet monitor,
the capture and the attack detection only **receive**. Seeing that a network or a device exists — its
name, channel and signal — is what every phone does.

**Transmitting (your own networks, or with written permission).** A handful of tools transmit, always at
**one target you choose**:

- **deauth** — deauthentication frames to one access point, to test PMF or force a reconnection and
  capture your own handshake ([4.2](04-wifi.md#deauth-and-handshake-capture));
- **ARP MITM** — relays one host's traffic on a wired network and heals the caches on stop
  ([5.6](05-wired-lan.md#56-arp-mitm));
- **MouseJack injection** — types into one wireless keyboard dongle you own
  ([7.3](07-modules.md#73-mousejack));
- **NFC** — writes, clones or emulates your own tags ([7.4](07-modules.md#74-nfc));
- **infrared** — replays a remote you learned, and the TV power-off sweep ([7.5](07-modules.md#75-infrared));
- **sub-GHz** — replays a fixed-code remote you own, such as your gate ([7.6](07-modules.md#76-sub-ghz));
- **LoRa** — Messaging, Range test, Beacon and the mesh nodes, within the duty cycle
  ([8](08-lora.md)).

## 11.2 What Mantis does not do

These are left out **on purpose**:

- **Indiscriminate deauth** ("deauth every network in range") — it would disconnect devices you are not
  allowed to touch.
- **Jamming** a frequency or channel — it is not a targeted test; it drowns the band for everyone in
  range, and it is illegal almost everywhere, including on your own property, because the spectrum is
  shared.
- **Beacon or Bluetooth spam** — flooding the air with fake networks or devices hits everyone around.
  (Mantis *detects* a flood; it does not make one.)
- **Cracking passwords or breaking in.**

The line of Mantis is not "receive versus transmit"; it is **a target you own or are authorized to test,
versus the whole band and everyone on it**. The first is a security audit; the second is interference
with other people. Changes that add the second will not be part of this project.

## 11.3 Rules of thumb

- **Your own networks and devices:** scan, capture and analyse them as you like.
- **Someone else's:** only with their permission, preferably in writing, and within the scope they
  agreed to. A penetration test without a written scope is not a test.
- **Public places:** seeing that a network exists, its name and channel is normal — every phone does it.
  Recording or reading the content of other people's traffic is not.
- **Captured data** can contain personal data (device addresses, network names, traffic). Keep it only as
  long as you need it, do not publish it, delete it when you are done.

## 11.4 Packet capture

A [capture](04-wifi.md#packet-monitor) records **every** frame on the air, not only your network's:
device addresses, network names, and the data frames of everyone around. On protected networks the data
is encrypted; on **open** networks it is readable. So capture on the channel of your own network, for the
time you need; to study how the air is used rather than what is said, keep only the headers
(`capture snap 128`); do not open, keep or share other people's traffic; and delete the files when you
are done (`/mantis/cap-*.pcap`).

## 11.5 LoRa (868 MHz)

The [LoRa tools](08-lora.md) listen to 868 MHz, and some transmit. Messaging, the Range test and the
Beacon talk only with **your own** units. Meshtastic and MeshCore take part in those meshes as an
**ordinary node**, under an identity made on the device — they never relay or repeat other nodes'
packets and never send in another node's name. Every send keeps the band's **duty cycle** and **listens
before it talks**. A **public channel is public**: what you write there every node in range can read, and
it can be carried further. Reading a channel whose key you were given is what every node of that channel
does; adding the key of a private channel you were not given is not.

## 11.6 The law

Laws differ from country to country, and this is **not legal advice**. In general:

- unauthorised access to a computer system or network is a crime almost everywhere (in Italy, article
  615-ter of the Criminal Code);
- intercepting the content of communications not meant for you is a crime in most countries (in Italy,
  article 617-quater);
- in the European Union, personal data in captures falls under the **GDPR**;
- transmitting on radio frequencies is regulated: Mantis keeps to what the ESP32 and the modules are
  certified for.

When in doubt, do not capture: ask the owner of the network, or a lawyer.

## 11.7 Reporting a security problem

If you find a problem in Mantis itself that could put its users at risk, write to SmartiLab through
[smartilab.it](https://smartilab.it) instead of opening a public issue.

---

◀ Previous: [10 · System](10-system.md) · [Manual index](README.md)
