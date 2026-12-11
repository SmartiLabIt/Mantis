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

Bringing the link up blocks for a few seconds (install the driver, wait for the cable and DHCP); on
the screen a **"working"** indicator shows first.

## Wiring (ESP32-C5)

| W5500 | C5 GPIO | Note |
|-------|---------|------|
| SCK | 9 | shared SPI clock (with the nRF24) |
| MOSI (SI) | 8 | shared |
| MISO (SO) | 1 | shared |
| SCS (CS) | 10 | the W5500's own chip-select |
| INT | 0 | frame interrupt |
| RST | 5 | hardware reset |
| 3V3, GND | 3V3, GND | the W5500 draws more than a bare sensor; use the board's 3V3 |

The pins are in the board profile ([`esp32c5.h`](../../src/hal/boards/esp32c5.h), `ethernet`); the
full pinout and the gotchas (not GPIO 6 — it is the battery ADC) are on the
[ESP32-C5 board page](../boards/esp32c5.md).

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
that the C5 is powered). If it prints `W5500 not found`, the controller did not answer on the C5's
SPI bus: check the chip-select, the bus lines and the 3V3 supply (see the board page).

## Screen

**Ethernet**, in the **Ethernet** interface (on the S3). Tap **Connect** to bring the C5's link up;
the link speed, MAC and the IP info (address, gateway, subnet, DNS) then show. **Refresh** re-reads
the state (a cable plugged in, a DHCP address arriving); **Down** stops the interface.

## Notes

The W5500 is on the C5 (its own SPI bus, no SD card to share it with), driven from the S3 over the
link. The interface is for a network you own or are authorized to use. The other wired tools — host
discovery and port scan over the wire, service discovery, LLDP/CDP, ARP-watch and the targeted ARP
man-in-the-middle — run on the C5 too and build on this one. See
[responsible use](../responsible-use.md).
