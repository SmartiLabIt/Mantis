[Home](../../README.md) · [Documentation](../README.md)

# ethernet - wired network (W5500)

Brings up a wired Ethernet link through a **W5500** controller on the SPI bus and shows the link
info it was given. Needs the W5500 wired (capability `Ethernet`). Source:
[`src/tools/ethernet/`](../../src/tools/ethernet/).

Nobody else on the ESP32 does wired network tools: this is the first of them.

## How it works

The W5500 is a wired Ethernet controller on an SPI bus. It is on the **ESP32-C5**, on that board's
own SPI bus (the C5 has no SD card to share it with), so there is nothing to unmount. The S3 has no
wired interface of its own: this tool, its screen and the other wired tools run **on the C5**, and
the S3 drives them over the inter-board link — `eth up` on the S3 brings the C5's link up and mirrors
its state back, so the screen and the `eth` command look the same as if the controller were local.

Mantis brings the controller up through the Arduino `ETH` class, which drives it with the ESP-IDF
`esp_eth` driver. That makes the wired link a **real network interface** in the TCP/IP stack: DHCP
gives it an address, and ordinary sockets work over the wire — so the same host and port tools can
run on Ethernet as on Wi-Fi. This tool brings the interface up, waits for the link and a DHCP
address, and reports the address, gateway, subnet mask and DNS server, with the link speed and the
controller's MAC address.

Bringing the link up takes a few seconds (install the driver, wait for the cable and DHCP); on the
screen a **"working"** indicator shows first. The other wired tools do not need it first: on the C5
each of them brings the link up by itself and waits for a DHCP address (10 seconds at most) before it
runs, in short steps, so the link between the boards stays live. When a tool cannot run, the S3 says
why: `no cable / no link`, `link up, no DHCP address` or `the W5500 does not answer`. The bus is
shared with the radios, one at a time: a radio tool that keeps running in the background (the LoRa
Beacon, Messaging, a Meshtastic or MeshCore node, Reticulum) takes it back, and the wired tool stops
with `a radio tool has the shared bus` - stop that tool first.

The W5500 shares the C5's SPI bus with the radios, on wires to four modules. The C5 drives the bus's
clock, data-out and chip-select pads at a lower strength than the chip default (`BusPadsDef` in the
board profile): at the default the W5500 read about 2 % of its registers wrong on these wires, enough
to lose received frames, so DHCP never answered.

## Wiring (ESP32-C5)

| W5500 | C5 GPIO | Note |
|-------|---------|------|
| SCK | 9 | SPI backbone, shared with the nRF24 and the CC1101 |
| MOSI (SI) | 8 | SPI backbone |
| MISO (SO) | 1 | SPI backbone |
| SCS (CS) | 10 | the W5500's own chip-select |
| INT | 0 | frame interrupt |
| RST | 5 | hardware reset |
| 3.3V, GND | 3V3-C5, GND | from the backbone (the C5's 3V3 pin); the module's 5V pin stays free |

The pins are in the board profile ([`esp32c5.h`](../../src/hal/boards/esp32c5.h), `ethernet`); the
module's 2 × 5 header and the backbone are in the [wiring map](../hardware/wiring.md#w5500-ethernet),
the gotchas (not GPIO 6 — it is the battery ADC) on the [ESP32-C5 board page](../boards/esp32c5.md).

## Command `eth`

| Command | What it does |
|---------|--------------|
| `eth` | Brings the interface up if needed and shows the link and IP info |
| `eth up` | Brings the interface up (install the driver, wait for link and DHCP) |
| `eth down` | Stops the interface |

```
mantis> eth
  bringing the interface up...
  got 192.168.1.60
  link    up, 100 Mbps full duplex
  MAC     xx:xx:xx:xx:xx:xx
  IP      192.168.1.60
  gateway 192.168.1.1
  subnet  255.255.255.0
  DNS     192.168.1.1
```

If `eth up` prints `no answer from the C5`, the C5 is not responding on the link (check the link and
that the C5 is powered). If it prints `the W5500 does not answer`, the controller did not answer on the
C5's SPI bus: check the chip-select, the bus lines and the 3V3 supply (see the board page). `no cable /
no link` and `link up, no DHCP address` are about the cable and the network.

## Screen

**Ethernet**, in the **Ethernet** interface (on the S3). Tap **Connect** to bring the C5's link up;
the link speed, MAC and the IP info (address, gateway, subnet, DNS) then show. **Refresh** re-reads
the state (a cable plugged in, a DHCP address arriving); **Down** stops the interface.

## Only while a wired tool is in use

The W5500 is held in reset whenever the wired link is down, and the link is not brought up at start:
the W5500's 25 MHz clock has a harmonic at 1575.000 MHz, 420 kHz from the GPS frequency, and it runs
whenever the chip is out of reset, driver or not. Measured outdoors on the prototype, with the GPS
module's jamming indicator (0-255): 120-134 with the W5500 running, 12-16 with it in reset.

So a wired tool brings the link up when it needs it (Connect here, or the sweep of the discovery and
scan tools), and leaving a tool of the **Ethernet** interface takes it down again and puts the W5500
back in reset - unless a wired job keeps running behind the menu (the ARP guard, the neighbour watch,
the ARP MITM); then it goes down when you leave that tool after stopping the job. The status-bar LAN
icon therefore shows only while a wired tool has the link up. Wired networking is mostly used indoors,
where the GPS has no fix anyway.

## Notes

The W5500 is on the C5 (its own SPI bus, no SD card to share it with), driven from the S3 over the
link; its reset line (C5 GPIO 5) is what keeps it stopped. The interface is for a network you own or are authorized to use. The other wired tools — host
discovery and port scan over the wire, service discovery, LLDP/CDP, ARP-watch and the targeted ARP
man-in-the-middle — run on the C5 too and build on this one. See
[responsible use](../responsible-use.md).
