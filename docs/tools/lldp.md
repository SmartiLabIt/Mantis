[Home](../../README.md) · [Documentation](../README.md)

# lldp - which switch and port you are on (LLDP/CDP)

Shows the switch (or access point, IP phone, NAS) you are plugged into, from the **LLDP** (IEEE
802.1AB) or **CDP** (Cisco) frame it announces itself with: the switch name, the port you are on, the
VLAN and the switch's management address. **Passive** (receive only). Nobody else on the ESP32 does
this. Needs the W5500 (capability `Ethernet`). Source: [`src/tools/neighbor/`](../../src/tools/neighbor/).

## How it works

A managed switch sends an LLDP or CDP frame out of each port about every 30 seconds. Those frames go
to a multicast address, which the W5500 drops by default, so the tool switches it to receive-all-frames
mode ([`net/ethl2`](../../src/net/ethl2.h) promiscuous) while it listens, taps the frames, and parses
the ones that are LLDP (EtherType 0x88CC) or CDP (destination 01:00:0C:CC:CC:CC). The parsing is in
lib/MantisCore (`mantis_lldp`), with host tests (`test/test_lldp`). It never sends.

An **unmanaged** switch (a plain home switch or router) sends nothing, so the tool stays on
"listening" - that is the network, not a fault. The frame counter in the status confirms the link is
live while you wait.

The W5500 is on the C5; this tool runs there, driven from the S3 over the link. The C5 brings the
wired link up by itself before it listens; when it cannot, the screen says why (no cable, no DHCP
address) instead of "Listening".

## Command `lldp`

| Command | What it does |
|---------|--------------|
| `lldp start` | Starts listening |
| `lldp` | Shows the neighbour found, or how many frames have been seen while waiting |
| `lldp stop` | Stops |

```
mantis> lldp start
  listening for LLDP / CDP
mantis> lldp
  LLDP neighbour
  switch   SW-CORE
  port     Gi0/1
  VLAN     100
  mgmt IP  192.168.1.2
  platform Cisco IOS Software ...
```

## Screen

**Neighbor**, in the **Ethernet** interface, section **Scan**. Tap **Start** to listen; the switch,
port, VLAN, management IP and chassis show once a frame arrives. Give it up to ~30 seconds.

## Notes

Receive only - it reads what the switch already broadcasts. See
[responsible use](../responsible-use.md).
