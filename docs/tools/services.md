[Home](../../README.md) · [Documentation](../README.md)

# services - devices on the wired network (mDNS, SSDP, NetBIOS)

Discovers the devices on the wired network by what they announce, three ways: **mDNS** (Bonjour /
zeroconf - a web UI, a printer, a file share, AirPlay, Chromecast, HomeKit), **SSDP/UPnP** (smart TVs,
media servers, the router's IGD) and **NetBIOS** (the computer name of a Windows host). It lists what
answers - the device name, the kind, its IP and port. A "what is on this network" view, over the wire.
Needs the W5500 (capability `Ethernet`). Source: [`src/tools/services/`](../../src/tools/services/).

For a network you own or are authorized to test.

## How it works

With the link up, the tool runs three passes over the wired interface:

- **mDNS**: the Arduino client (ESPmDNS) queries a set of common service types (`_http`, `_ipp` and
  `_printer`, `_smb`, `_airplay`, `_googlecast`, `_ssh`, `_hap` and others).
- **SSDP**: a multicast `M-SEARCH` to 239.255.255.250, reading the `SERVER` line of each reply (UPnP).
- **NetBIOS**: a node-status query to each host on the subnet, reading the unique workstation name out
  of the reply (the builder and parser are in `lib/MantisCore`, `mantis_netbios`, with host tests).

It records one row per endpoint - the name, a friendly kind label, the IP and the port. The whole scan
takes about twenty seconds.

The W5500 is on the C5; this tool runs there, driven from the S3 over the link. Bring the wired link
up first with the [ethernet](ethernet.md) tool (`eth up`). Discovery takes about forty seconds; it
runs on the C5 so the inter-board link stays live while it works.

## Command `services`

| Command | What it does |
|---------|--------------|
| `services` | Shows the services from the last scan |
| `services scan` | Queries the common mDNS services and lists what answers |

```
mantis> services scan
  discovering over mDNS, SSDP and NetBIOS (about twenty seconds)...
  16 services on the wire
  Web          192.168.1.90:80    Office printer
  Printer      192.168.1.90:631   Office printer
  Web          192.168.1.202:80   IP camera
  UPnP         192.168.1.1:1900   POSIX UPnP/1.0 UPnP Stack/...
  PC           192.168.1.50:137   DESKTOP-ABC
  ...
```

## Screen

**Services**, in the **Ethernet** interface, section **Scan**. Tap **Scan** to query mDNS and list the
devices by service, with **Rescan** to run it again. Services past the ones that fit are shown on the
console.

## Notes

It queries the discovery protocols and reads the answers - it does not connect to the services. Only a
network you own or are authorized to test. See [responsible use](../responsible-use.md).
