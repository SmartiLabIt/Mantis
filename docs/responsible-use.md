# Responsible use

Mantis listens to radio traffic. That is legal in many situations and a crime in others, and the
difference does not depend on how easy the device makes it. Read this page before using the
radio tools.

## What Mantis does, and what it does not

Mantis is a **receive-only** tool. It scans, listens, counts, records and detects. It does **not**:

- disconnect devices from networks (deauthentication or disassociation frames);
- flood the air with fake networks or fake Bluetooth devices;
- jam a frequency or a channel;
- crack passwords or break into networks or devices.

Those functions exist in other projects. They are left out of Mantis on purpose, and changes
that add them will not be part of this project.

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
