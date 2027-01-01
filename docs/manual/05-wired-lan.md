[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 5 · Wired LAN (Ethernet)

Plug Mantis into a wired network through its **W5500** Ethernet port (on the left side) and it becomes
a proper host on the LAN: it gets an address by DHCP, discovers the other hosts and what they run, sees
which switch and port it is on, and — on your own network — can sit in the middle of one host's traffic
or watch for someone else doing exactly that.

> **Where it runs.** The W5500 is on the **ESP32-C5**, on that board's SPI bus; the S3 has no wired
> port of its own. So every Ethernet tool runs on the C5 and the S3 shows it. You do not need to bring
> the link up first — each tool raises it by itself and waits for a DHCP address.
>
> **Shared bus.** On the C5 the W5500 shares one SPI bus with the nRF24, the CC1101 sub-GHz and the
> SX1262 LoRa radios, and only one can own it at a time. So the **wired tools and those radios are
> mutually exclusive**: opening a LoRa or 2.4 GHz tool drops the wired link, and a wired tool takes the
> bus back. The link is also held in reset while it is down, because the W5500's clock has a harmonic
> near the GPS frequency — which is fine, as wired work is usually indoors where the GPS has no fix.

For a network you own or are authorized to test.

## 5.1 Ethernet (the link)

Brings the wired link up and shows what the network handed it: the address, gateway, subnet mask, DNS
server, link speed and the controller's MAC. This turns the wire into a **real network interface** in
the TCP/IP stack, so ordinary sockets — and the host and port tools below — work over it, exactly as on
Wi-Fi.

- **Screen:** **Ethernet** (Ethernet interface) — **Connect** brings the link up, **Refresh** re-reads
  it (a cable plugged in, a DHCP address arriving), **Down** stops it.
- **Console `eth`:** `eth` (up + info), `eth up`, `eth down`.
- If it fails, the message says where: `no cable / no link`, `link up, no DHCP address`, or
  `the W5500 does not answer` (check the chip-select, the bus and the 3V3 supply).

## 5.2 Hosts

Finds the hosts on the LAN with an **ARP sweep**: it sends a "who has this address?" request to every
address in the local subnet and lists the ones that answer, with their IP and MAC. ARP is answered even
by hosts that ignore pings, so the sweep is quick and reliable; a home `/24` takes a few seconds. It is
also the **host picker** for the ARP man-in-the-middle.

- **Screen:** **Hosts** (Ethernet) — **Scan** sweeps the subnet, **Rescan** repeats.
- **Console `ethhosts`:** `ethhosts scan`, then `ethhosts`.

## 5.3 Port scan

Port-scans **one host** over the wire (the gateway by default) for a short list of common services,
reporting the open ports with their names (SSH, HTTP, HTTPS, SMB, printer…). It opens a TCP connection
to each port and reports the ones that answer; it does **not** log in or send data. The wired
counterpart of the Wi-Fi [Network](04-wifi.md#network-link-info--port-scan) tool. It scans one host
well rather than sweeping the whole subnet.

- **Screen:** **Port scan** (Ethernet) — **Find** lists the hosts, tap one to scan it.
- **Console `ethscan`:** `ethscan scan [ip]`, then `ethscan`.

## 5.4 Services

A "what is on this network?" view over the wire. It discovers devices by what they **announce**, three
ways:

- **mDNS** (Bonjour/zeroconf) — web UIs, printers, file shares, AirPlay, Chromecast, HomeKit;
- **SSDP / UPnP** — smart TVs, media servers, the router's IGD;
- **NetBIOS** — the computer name of a Windows host.

It lists one row per endpoint: the name, a friendly kind, the IP and port. It **queries and reads the
answers** — it does not connect to the services. The whole scan takes about forty seconds.

- **Screen:** **Services** (Ethernet → Scan) — **Scan**, **Rescan**.
- **Console `services`:** `services scan`, then `services`.

## 5.5 Neighbor (LLDP / CDP)

Shows **which switch and port you are plugged into**, from the **LLDP** (802.1AB) or **CDP** (Cisco)
frame a managed switch announces itself with about every 30 seconds: the switch name, the port, the
VLAN and the switch's management address. **Passive** — it sets the W5500 to receive-all-frames mode,
taps the frames and parses them; it never sends. An **unmanaged** switch (a plain home switch) sends
nothing, so it stays on "listening" — that is the network, not a fault. Give it up to ~30 seconds.

- **Screen:** **Neighbor** (Ethernet → Scan) — **Start**.
- **Console `lldp`:** `lldp start`, `lldp`, `lldp stop`.

## 5.6 ARP MITM

> **Transmits.** Your own wired network, or one you are authorized to test.

Places Mantis **between one host and the gateway**, so their traffic flows through it — a targeted
[man-in-the-middle](02-concepts.md#25-arp-poisoning-and-the-man-in-the-middle--and-how-to-catch-it). It
tells the host that the gateway is at Mantis's MAC, and the gateway that the host is at Mantis's MAC
(**ARP cache poisoning**), then **relays** the frames between them — the host keeps working while its
traffic passes through. On stop it sends the correct mappings back, so the caches **heal** and the two
talk directly again.

It targets **one** host you choose, not the whole segment (no broadcast poisoning), and the relay keeps
the host online rather than cutting it off. The relayed traffic is forwarded unchanged — it is not read,
altered or saved. It counts the frames each way.

- **Screen:** **ARP MITM** (Ethernet → Attack) — run **Hosts** first, tap a host, **Start**; while it
  runs it shows the host, the gateway and the frames relayed each way, with **Stop** to heal and finish.
- **Console `mitm`:** `mitm <host-ip>`, `mitm` (status), `mitm stop`.
- **Learn it safely:** run [ARP watch](#57-arp-watch) on a *second* device to see the attack detected.

## 5.7 ARP watch

The **defence**, and the other half of the lesson above. **Passive**: it reads the ARP on the wire,
learns the IP→MAC bindings, and raises an alert when one contradicts what it learned — the signatures of
an ARP poisoning attack:

- **MAC changed** — a known IP (above all the **gateway**) is suddenly at a different MAC;
- **One MAC, many IPs** — a single MAC starts answering for several addresses.

Run it on a device that is **not** the one doing the MITM (a single device's wired tap serves one tool
at a time).

- **Screen:** **ARP watch** (Ethernet → Defense) — **Start**; alerts show in red with the reason,
  **Clear** resets.
- **Console `arpwatch`:** `arpwatch start`, `arpwatch`, `arpwatch stop`, `arpwatch clear`.

---

◀ Previous: [4 · Wi-Fi](04-wifi.md) · [Manual index](README.md) · Next: [6 · Bluetooth LE](06-bluetooth.md) ▶
