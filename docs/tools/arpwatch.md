[Home](../../README.md) · [Documentation](../README.md)

# arpwatch - ARP man-in-the-middle detection (W5500)

Watches the wired network for the signs of an ARP man-in-the-middle. **Passive** (receive only): it
reads the ARP frames on the wire, learns the IP -> MAC bindings, and raises an alert when one
contradicts what it learned - a known host that moves to a new MAC, or one MAC that starts answering
for several IPs. These are the signatures of the ARP poisoning the [arpmitm](arpmitm.md) tool does.
Run it on a second device to catch a man-in-the-middle in the act. Needs the W5500 (capability
`Ethernet`). Source: [`src/tools/arpguard/`](../../src/tools/arpguard/).

## How it works

With the link up, the tool taps the received ARP frames ([`net/ethl2`](../../src/net/ethl2.h)) and
feeds each (IP, MAC) pair to the detector in lib/MantisCore (`mantis_arpwatch`), which keeps the
bindings (up to 254, a whole /24) and decides when a pair is an alert:

- **MAC changed** - a known IP is now at a different MAC. If that IP is the gateway, it is the classic
  sign of a man-in-the-middle.
- **One MAC, many IPs** - a single MAC now claims several IPs, which is what a host poisoning the
  segment looks like.

The decision is pure and host-tested (`test/test_arpwatch`). It only listens; it never sends.

## Command `arpwatch`

| Command | What it does |
|---------|--------------|
| `arpwatch start` | Begins watching |
| `arpwatch` | Shows the bindings watched and any alerts |
| `arpwatch stop` | Stops |
| `arpwatch clear` | Forgets the bindings and alerts |

```
mantis> arpwatch start
  watching for ARP spoofing
mantis> arpwatch
  watching: 12 bindings, 1 alert
  ! 192.168.1.1 is at AA:BB:CC:DD:EE:FF (MAC changed)
```

## Screen

**ARP watch**, in the **Ethernet** interface, section **Defense**. Tap **Start** to watch; alerts
show in red: the host's IP, and below it the MAC and why (**MAC changed** or **many IPs**), with
**Clear** to reset. The C5 brings the wired link up by itself; when it cannot, the screen says why.

## Notes

The W5500 is on the C5; this tool runs there, driven from the S3 over the link. Run it on a device
that is not the one doing the man-in-the-middle: a single device uses the wired tap for one tool at a
time. Receive only. See [responsible use](../responsible-use.md).
