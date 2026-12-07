# services - devices on the wired network, by mDNS service

Discovers the devices on the wired network by the services they announce over **mDNS** (Bonjour /
zeroconf): a web UI, a printer, a file share, an AirPlay or Chromecast target, a HomeKit accessory. It
asks for a short list of the common service types and lists what answers - the device name, the kind
of service, its IP and port. A "what is on this network" view, over the wire. Needs the W5500
(capability `Ethernet`). Source: [`src/tools/services/`](../../src/tools/services/).

For a network you own or are authorized to test.

## How it works

With the link up, the tool uses the Arduino mDNS client (ESPmDNS) over the wired interface to query
each of a set of common service types (`_http`, `_ipp` and `_printer`, `_smb`, `_airplay`,
`_googlecast`, `_ssh`, `_hap` and others). For each answer it records the instance name, the IP and
the port, and labels it with a friendly service name. One row per endpoint (a device that answers for
several services shows once per IP and port).

The link is brought up through the [ethernet](ethernet.md) tool - the W5500 shares the SD card's SPI
bus, so **the card must be unmounted first**.

## Command `services`

| Command | What it does |
|---------|--------------|
| `services` | Shows the services from the last scan |
| `services scan` | Queries the common mDNS services and lists what answers |

```
mantis> services scan
  asking mDNS for the common services (about ten seconds)...
  12 services on the wire
  Web          192.168.1.90:80   Xerox(R) C235 Color MFP
  Printer      192.168.1.90:631  Xerox(R) C235 Color MFP
  Web          192.168.1.202:80  HIKVISION DS-2CD2047G2-L
  ...
```

## Screen

**Services**, in the **Ethernet** interface, section **Scan**. Tap **Scan** to query mDNS and list the
devices by service, with **Rescan** to run it again. Services past the ones that fit are shown on the
console.

## Notes

It queries mDNS and reads the answers - it does not connect to the services. Only a network you own or
are authorized to test. SSDP/UPnP and NetBIOS discovery can join this view later. See
[responsible use](../responsible-use.md).
