# Roadmap

Where Mantis is going. The aim is the most complete ESP32 Wi-Fi/Bluetooth field tool: more tools
than the alternatives, two radios, wired-network tools, and a polished interface. Ideas drawn
from the field (ESP32 Marauder, Flipper Zero, Spacehuhn, cifertech and others) and from the goals
of SmartiLab.

Status: **done** (on the device), **next** (being built), **planned**, **hardware** (needs a
module on hand), **excluded** (left out on purpose, see the end).

## Wi-Fi — reconnaissance (passive, any network)

| Tool | Status |
|------|--------|
| Access-point scanner (signal, channel, security, standards, WPS) | done |
| Device / station tracker (clients, what they join and look for) | done |
| Locate an access point by its signal (meter) | done |
| Packet monitor per channel, frames by kind | done |
| Probe-request logger (which networks devices remember and search for) | done |
| EAPOL / WPA handshake sniffer (passive, no deauth) | done |
| PMKID sniffer (clientless handshake, from the AP's first message) | done |
| Pwnagotchi beacon detector | done |
| Espressif / known-device detector (by address) | planned |
| SmartiLab LoopMaxPro device finder (AP-mode SSID, and mDNS on the network) | done |
| WPS audit (which access points leave WPS on) | done |
| Hidden-SSID revealer (from probes and associations) | done |
| Channel / airtime congestion map | done |
| Signal history and per-AP timeline | done |
| Wardriving: log access points with position, WiGLE CSV | done |
| Wardriving points of interest (POI) and exclusion zones | done |

## Wi-Fi — audit (transmits, your own networks or written authorization)

| Tool | Status |
|------|--------|
| Targeted deauthentication of one access point | done |
| WPA handshake capture via deauth | done |
| 802.11w / PMF protection test | done |
| Active PMKID request (join your AP to force the PMKID) | planned |
| WPS PIN audit (reaver-style) on your own access point | planned |
| LAN link info and host port scan in station mode (open ports, SSH/Telnet, SMB), authorized networks | done |

## Wi-Fi — defence (passive detection)

| Tool | Status |
|------|--------|
| Deauth-flood detection | done |
| Evil-twin detection (same name, open and protected) | done |
| Karma / rogue access point detection | done |
| Beacon-flood detection | done |
| Alert log on the SD card | done |
| **Threats** dashboard screen (the detections, at a glance) | done |
| Honeypot: a decoy access point that logs who connects (its own name, no portal) | done |

## Bluetooth LE

| Tool | Status |
|------|--------|
| Scanner with device makers and kinds | done |
| Tracker detection (Apple Find My/AirTag, SmartTag, Tile, Chipolo, Google) | done |
| Follow one tracker by its signal (a meter, to walk toward it) | done |
| Tracker-away-from-owner and following-you alert | done |
| Flipper Zero detector (by its BLE advertised name) | done |
| BLE spam / flood detector (Flipper, Sour Apple, SwiftPair) | done |
| GATT explorer (connect to your device, list services) | done |
| iBeacon / Eddystone decoder | done |
| BLE HID keystroke injection (Bad BT), authorized hosts | planned |

## 2.4 GHz with the nRF24L01+ (module on hand)

| Tool | Status |
|------|--------|
| 2.4 GHz spectrum analyser (activity on 126 channels, not only Wi-Fi) | done |
| Broadband jammer detection on the spectrum | done |
| Wireless mouse / keyboard detector (Mousejack-style) | done |
| MouseJack keystroke injection into a vulnerable dongle | done |
| nRF24 packet capture to the SD card | done |

## Sub-GHz with a CC1101 (module wired on the C5)

| Tool | Status |
|------|--------|
| Sub-GHz receiver and 300-900 MHz activity view | next |
| Record and replay a signal from a device you own (your own remote) | next |

## LoRa (868 MHz, SX1262)

| Tool | Status |
|------|--------|
| 868 MHz activity monitor (passive) | hardware |
| LoRa packet sniffer and Meshtastic-node detector | hardware |
| Off-grid messaging between Mantis devices | hardware |
| LoRa range test (RSSI / SNR over distance) | hardware |
| Meshtastic interoperability (join your own channel, send and receive) | planned |

## RFID, NFC and contact keys (module on hand)

| Tool | Status |
|------|--------|
| 13.56 MHz NFC (PN532): read, dump, hex-edit, MIFARE key dictionary, clone, write, format, NTAG password, emulate | done |
| 125 kHz RFID: read and clone your own tag (RC522 / RDM6300) | hardware |
| iButton / 1-Wire key read (contact) | hardware |

## Infrared (module on hand)

| Tool | Status |
|------|--------|
| Receiver activity indicator (module wired, GPIO 3 / 47) | done |
| Learn a remote button (raw capture), replay it, save to SD and reload from a library | done |
| Universal TV power-off sweep | done |
| Protocol decode to name a signal | next |

## Wired network with a W5500 (module on hand) — nobody else on ESP32 does this

| Tool | Status |
|------|--------|
| Link and IP info (DHCP, gateway, DNS) | done |
| LLDP / CDP: which switch and which port you are on | done |
| Host discovery: ARP sweep (IP + MAC of the hosts up) | done |
| Service discovery: mDNS (devices by the services they announce) | done |
| Service discovery: SSDP / UPnP, NetBIOS names | done |
| Targeted ARP man-in-the-middle of one host (your network), relay and heal | done |
| ARP man-in-the-middle detection (a known IP's MAC changes, one MAC many IPs) | done |
| Port scan of a host (your network or authorized) | done |
| Packet capture of the wire (PCAP) | planned |

## Capture, data and sensors

| Tool | Status |
|------|--------|
| PCAP capture with radiotap (channel + signal), for Wireshark | done |
| File browser and card erase | done |
| File download to the PC over USB | done |
| CSV export from every list | done |
| Real-time clock, battery, I2C scan, system info | done |
| Environment sensors (temperature, pressure, movement) | hardware |

## Host interaction (USB, ESP32-S3 native)

| Tool | Status |
|------|--------|
| USB HID keystroke injection (BadUSB), authorized machines | planned |
| USB mass storage: expose the SD card to a PC | planned |
| U2F / FIDO2 security key | planned |

## Utilities

| Tool | Status |
|------|--------|
| TOTP two-factor codes (uses the real-time clock) | done |
| GPIO control and UART bridge | planned |
| Hex view of a file on the card | done |
| QR code on screen (share the honeypot details or a handoff) | done |

## Platform

| Item | Status |
|------|--------|
| Multi-board HAL (ESP32-S3, ESP32-C5) | done |
| Categorised interface with icons | done |
| **Two-board device** (ESP32-S3 brain + ESP32-C5 Wi-Fi radio over the UART link) | done |
| **Simultaneous dual radio** (both radios at once) and the single custom PCB | planned |
| GPS module for wardriving and time | done (on the S3; GPIO 18) |
| Permanent build: perfboard SPI backbone, ON/OFF switch and USB isolation, 5-way joystick, 3D-printed Mantide case ([wiring](hardware/wiring.md), [case](hardware/case.md)) | next |
| Custom single PCB with everything | planned |
| Install and update from the SmartiLab cloud (browser flash, OTA) | planned |
| Automated recon missions (scripted Wi-Fi / BLE scan sequences) | planned |
| Settings and flash backup / restore to the SD card | planned |

## Left out on purpose

Mantis draws a line: a target you own or are authorized to test, not the whole band and the
people on it. These are **not** on the list, because they hit devices and people who did not
consent. Mantis **detects** them instead.

| Not built | Why |
|-----------|-----|
| Beacon flood / SSID spam, incl. "Rickroll" fake-network spam | Fills every nearby device's network list; mass disruption of people who did not consent |
| Probe-request flood | Pollutes the air for everyone around |
| Bluetooth spam (Sour Apple, SwiftPair/Microsoft, Samsung, Flipper pop-ups) | Harasses every phone and watch in range |
| Evil twin / captive portal that collects credentials | Impersonates a real network and phishes passwords |
| Broadcast "deauth everything" | Disconnects devices you are not allowed to touch |
| Jamming | Indiscriminate interference; illegal almost everywhere, even on your own property |
| Sub-GHz brute force / replay against devices you do not own (gates, car remotes) | Hits other people's property; often illegal |
| Find My / AirTag beacon spoofing (a covert Apple-network tracker) | Covert tracking of people without consent |

Mantis **detects** every one of these (beacon flood, evil twin, deauth flood, BLE spam detector),
which is the useful and lawful side of the same knowledge.

See [Responsible use](responsible-use.md).
