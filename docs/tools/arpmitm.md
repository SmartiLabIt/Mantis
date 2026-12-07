# arpmitm - targeted ARP man-in-the-middle (W5500)

Places Mantis between **one** host and the gateway on the wired network, so their traffic flows
through it. It tells the host that the gateway is at Mantis's MAC, and tells the gateway that the host
is at Mantis's MAC (ARP cache poisoning), then **relays** the frames between them - the host keeps
working while its traffic passes through Mantis. On stop it sends the correct mappings back, so the
caches heal and the two talk directly again. Needs the W5500 (capability `Ethernet`). Source:
[`src/tools/arpmitm/`](../../src/tools/arpmitm/).

**For a network you own or are authorized to test.** It targets one host you choose, not the segment:
no broadcast poisoning, and the relay keeps the host online rather than cutting it off.

## How it works

With the link up, the tool resolves the host's and the gateway's real MAC addresses (an ARP request
each), then:

1. **Poison** (every couple of seconds): an ARP reply to the host saying the gateway is at Mantis's
   MAC, and one to the gateway saying the host is at Mantis's MAC.
2. **Relay**: a tap on the wired receive path ([`net/ethl2`](../../src/net/ethl2.h)) catches the
   frames the two now send to Mantis, rewrites the Ethernet addresses, and forwards each to its real
   destination - so the connection does not drop. It counts the frames each way.
3. **Heal** (on stop): ARP replies with the real MACs, so the caches correct themselves.

The ARP frames are built in lib/MantisCore (`mantis_arp`), with host tests. The detection side is
[arpwatch](arpwatch.md). The link comes up through the [ethernet](ethernet.md) tool - the W5500
shares the SD card's SPI bus, so **the card must be unmounted first**.

Capturing the relayed traffic to the SD card is **not** possible here: the W5500 and the SD share the
SPI bus, so the card is unmounted while Ethernet is up. That is a job for the two-board build, where
Ethernet and the SD do not share a bus.

## Command `mitm`

| Command | What it does |
|---------|--------------|
| `mitm <host-ip>` | Places Mantis between that host and the gateway |
| `mitm stop` | Stops and heals the caches |
| `mitm` | Shows whether it is running and the frames relayed each way |

```
mantis> mitm 192.168.1.205
  starting MITM on 192.168.1.205 (only a network you own or may test)...
  MITM on 192.168.1.205
mantis> mitm
  running on 192.168.1.205: 1608 to gateway, 2909 to host
mantis> mitm stop
  stopped - caches healed
```

## Screen

**ARP MITM**, in the **Ethernet** interface, section **Attack**. Run the [Hosts](ethhosts.md) scan
first; this screen lists the hosts, tap one to select it, then **Start**. While it runs it shows the
host, the gateway and the frames relayed each way, with **Stop** to heal and finish.

## Notes

The relay forwards the traffic unchanged - it does not read or alter it. It is a targeted test of your
own network: run [arpwatch](arpwatch.md) on another device to see it detected. See
[responsible use](../responsible-use.md).
