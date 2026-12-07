# ethernet - wired network (W5500)

Brings up a wired Ethernet link through a **W5500** controller on the SPI bus and shows the link
info it was given. Needs the W5500 wired (capability `Ethernet`). Source:
[`src/tools/ethernet/`](../../src/tools/ethernet/).

Nobody else on the ESP32 does wired network tools: this is the first of them.

## How it works

The W5500 is a wired Ethernet controller on an SPI bus. On the Nano it sits on the SD card's bus
(the secondary SPI bus) with its own chip-select, so the SD card and the W5500 share the three bus
lines. Only one of the two can own the bus at a time, though: the SD card is driven by the Arduino
SPI driver and the W5500 by the ESP-IDF `esp_eth` driver, so the **card must be unmounted before
the link comes up** (and the link brought down to use the card again). See the wiring below.

Mantis brings the controller up through the Arduino `ETH` class, which drives it with the ESP-IDF
`esp_eth` driver. That makes the wired link a **real network interface** in the TCP/IP stack: DHCP
gives it an address, and ordinary sockets work over the wire — so the same host and port tools can
run on Ethernet as on Wi-Fi. This tool brings the interface up, waits for the link and a DHCP
address, and reports the address, gateway, subnet mask and DNS server, with the link speed and the
controller's MAC address.

Bringing the link up blocks for a few seconds (install the driver, wait for the cable and DHCP); on
the screen a **"working"** indicator shows first.

## Wiring (ESP32-S3 Nano)

| W5500 | Nano GPIO | Note |
|-------|-----------|------|
| SCK | 7 | shared with the SD card |
| MISO (SO) | 5 | shared with the SD card |
| MOSI (SI) | 6 | shared with the SD card |
| SCS (CS) | 2 | the W5500's own chip-select |
| INT | 4 | frame interrupt |
| RST | 8 | hardware reset |
| 3V3, GND | 3V3, GND | the W5500 draws more than a bare sensor; use the board's 3V3 |

The pins are in the board profile ([`esp32s3_nano.h`](../../src/hal/boards/esp32s3_nano.h),
`ethernet`). On another board, set them there.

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

If a card is mounted it prints `unmount the SD card first (shared SPI bus)`: run `sd unmount`, then
bring the link up. If it prints `W5500 not found (check wiring)`, the controller did not answer on
the SPI bus: check the chip-select, the bus lines and the 3V3 supply.

## Screen

**Ethernet**, in the **Ethernet** interface. Tap **Connect** to bring the link up (unmount the SD
card first — they share the bus); the link speed, MAC and the IP info (address, gateway, subnet,
DNS) then show. **Refresh** re-reads the state (a cable plugged in, a DHCP address arriving);
**Down** stops the interface and hands the bus back to the SD card.

## Notes

The W5500 shares the SPI bus with the SD card, and only one of the two can be up at a time (they use
different SPI drivers): unmount the card before bringing the link up, and bring the link down to use
the card again. A board that splits the work across two chips can move Ethernet off this bus. The
interface is for a network you own or are authorized to use. More wired tools (host and port scan
over the wire, LLDP, packet capture) build on this one. See
[responsible use](../responsible-use.md).
