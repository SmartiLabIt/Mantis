[Home](../../README.md) · [Documentation](../README.md)

# ethhosts - wired host discovery (W5500)

Finds the hosts on the wired network with an **ARP sweep**: it sends a "who has?" request to every
address in the local subnet and lists the ones that answer, with their IP and MAC address. ARP is
answered even by hosts that drop pings, so the sweep is quick and reliable on a LAN. It is the host
picker for the targeted ARP man-in-the-middle to come. Needs the W5500 (capability `Ethernet`).
Source: [`src/tools/ethhosts/`](../../src/tools/ethhosts/).

For a network you own or are authorized to test.

## How it works

With the link up, the tool puts a transparent tap on the wired receive path
([`src/net/ethl2`](../../src/net/ethl2.h)): every frame still reaches the normal stack, and the tap
also reads the ARP replies. It then sends an ARP request to each address in the subnet (from the
address and mask the link was given) and, after a short settle, lists the senders it heard. The ARP
frames are built and parsed in lib/MantisCore (`mantis_arp`), with host tests (`test/test_arp`).

Every address is asked twice, so a reply lost the first time is asked for again. The sweep is capped
(1024 addresses) so a large subnet does not take too long; a home /24 (254 addresses) takes a few
seconds. Up to 254 hosts are listed. The W5500 is
on the C5; this tool runs there, driven from the S3 over the link. The C5 brings the wired link up by
itself first; when it cannot, the result says why (no cable, no DHCP address).

## Command `ethhosts`

| Command | What it does |
|---------|--------------|
| `ethhosts` | Shows the hosts from the last sweep |
| `ethhosts scan` | Sweeps the local subnet with ARP and lists the hosts |

```
mantis> ethhosts scan
  sweeping on the C5... (run 'ethhosts' for the result)
mantis> ethhosts
  20 hosts
  192.168.1.1     C8:54:4B:xx:xx:xx
  192.168.1.28    B4:3A:45:xx:xx:xx
  ...
```

## Screen

**Hosts**, in the **Ethernet** interface. Tap **Scan** to sweep the subnet (the link comes up by
itself); the hosts then list, each with its IP and the MAC below it, with **Rescan** to run it again.
The arrows page through a long list.

## Notes

The sweep only sends ARP requests and reads the replies - it does not connect to anything. It lists
the hosts that are up; it is the first of the wired discovery tools and the host picker for the
targeted ARP man-in-the-middle. Only a network you own or are authorized to test. See
[responsible use](../responsible-use.md).
