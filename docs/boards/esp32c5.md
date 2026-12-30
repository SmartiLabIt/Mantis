[Home](../../README.md) · [Documentation](../README.md)

# ESP32-C5 boards

Environment: `esp32c5`. Profile: [`src/hal/boards/esp32c5.h`](../../src/hal/boards/esp32c5.h).

> **Status:** the ESP32-C5 is the Wi-Fi radio of the two-board device. As the link **slave** it runs
> the Wi-Fi tools — scan, channels, signal, locate, stations, probes, hidden, WPS, monitor, deauth,
> handshake/EAPOL, evil-twin, honeypot, pwnagotchi, wardrive, loopmax — and streams their results to
> the S3 over the UART link. It drives no display and holds no SD card; a capture streams to the
> S3's card. A W5500 Ethernet module on its SPI bus is wired and working (100 Mbps, DHCP), and an
> nRF24L01+ shares that bus (the `nrf24` 2.4 GHz scanner and `mousejack` run and stream to the S3);
> a CC1101 (433 MHz) is wired and working on the same bus (its tool [`subghz`](../tools/subghz.md) captures,
> scans and replays a remote from the S3's screen), and a LoRa SX1262 (868 MHz) is wired and working
> too (the [`lora`](../tools/lora.md) activity monitor, packet sniffer, network scanner, band waterfall, GPS logger, messaging, range test, test beacon, Meshtastic and MeshCore nodes, Reticulum reader and RNode). Full wiring:
> [wiring map](../hardware/wiring.md#radios-on-the-c5).

## Why the ESP32-C5

It is the first ESP32 with **dual-band Wi-Fi**: it sees networks on 2.4 GHz and on 5 GHz. Many
home and office networks today run on 5 GHz, invisible to the ESP32-S3.

| | |
|---|---|
| Chip | ESP32-C5: 1 RISC-V core at 240 MHz, 384 KB of internal RAM. The chip on the Waveshare board (ESP32-C5HR8) has **8 MB of PSRAM inside**, in use since 0.1.7: about 130 KB of internal heap free at rest, about 125 KB with the Ethernet up, and allocations over 4 KB go to the PSRAM. The board definition is a "no PSRAM" one, so the build adds `-DBOARD_HAS_PSRAM` ([`boards/esp32c5.ini`](../../boards/esp32c5.ini)): without it the Arduino core leaves out its PSRAM start, and the C5 had about 52 KB free, too little to start its Wi-Fi with the Ethernet up. A board without PSRAM runs the same image (`info` shows `PSRAM none`). For the [update over the air](../tools/update.md) the C5 reaches smartilab.it for both boards (TLS buffers in the PSRAM) and holds the S3's new app in the PSRAM until the S3 has taken it |
| Radios | Wi-Fi 6 (802.11 ax) at 2.4 GHz and 5 GHz, Bluetooth LE 5 |
| USB | Two USB-C on the Waveshare board: "UART" (a CH343 to UART0, the console) and "USB" (the chip's USB Serial/JTAG); see [Build and flash](#build-and-flash) |

A capture is **EAPOL-only** over the link: a full-rate capture does not fit the 115200-baud link.

## Pins

| GPIO (IOxx) | Use |
|-------------|-----|
| 24 | Inter-board link **TX** → S3 RX (UART1, 115200, slave), 1 kΩ in series |
| 23 | Inter-board link **RX** ← S3 TX, 1 kΩ in series |
| EN | Reset / wake ← S3 GPIO 9 through 330 Ω (also the LoRa RESET) |
| 9 | **SCK** — SPI backbone (W5500, nRF24, CC1101, LoRa) |
| 8 | **MOSI** — SPI backbone |
| 1 | **MISO** — SPI backbone |
| 10 | W5500 **CS** |
| 0 | W5500 **INT** |
| 5 | W5500 **RST** |
| 4 | nRF24 **CSN** |
| 3 | nRF24 **CE** |
| 7 | CC1101 **CSN**, 10 kΩ pull-up to 3V3 |
| 26 | CC1101 **GDO0** |
| 27 | LoRa **CS** (R3 stays on the board) |
| 28 | LoRa **RXEN** (IO28 is BOOT) |
| 2 | LoRa **BUSY** |
| 25 | LoRa **DIO1**; the nRF24 IRQ is not wired |

The W5500 is wired and working on these pins: `SCK 9, MOSI 8, MISO 1, CS 10, INT 0, RST 5`, VCC on
3V3, two GNDs (one per header side), the module's 5V left unconnected. Verified with VERSIONR = 0x04
and a DHCP link at 100 Mbps. The nRF24, the CC1101 and the LoRa share the same SPI bus,
carried by five wires (SCK, MOSI, MISO, 3V3-C5, GND) that go from one module to the next. The radios
take their 3.3 V from the C5's 3V3 pin (P1-1), never joined to the S3's 3.3 V.

**Do NOT use GPIO 6 as the SPI clock.** It is the chip's native FSPICLK, but on this Waveshare board
GPIO 6 (= ADC A5) is the battery-ADC pin, tied to the LiPo divider with a 100 nF cap to ground — the
clock is dead there, and SPI fails with any MOSI/MISO pins. The SPI runs on free GPIOs through the
matrix instead; keep the clock to a few MHz on these wires (1 MHz here). The bus's clock, data-out
and chip-select pads run at drive strength CAP_1 (`BusPadsDef` in the profile): at the chip default
the W5500 read about 2 % of its registers wrong on the bus to four modules, at CAP_1 none in 640
(`eth probe` reads them). Pins to avoid: **6**
(battery), **2/3/7/25/26/27/28** (strapping), **11/12** (CH343 UART), **13/14** (USB), **15**
(PSRAM), **23/24** (the S3 link — RST must not sit on 23). Free for SPI signals: 0, 1, 5, 8, 9, 10.

### nRF24L01+ (wired and working)

The C5 has one general-purpose SPI bus, so the nRF24 **shares SCK 9, MOSI 8, MISO 1** with the W5500 —
each has its own chip-select and releases MISO when it is not selected. Only two new pins are needed:
**CSN 4, CE 3**. VCC on 3V3 (with the W5500), common GND, with a 100 nF + 100 µF decoupling pair
across VCC/GND next to the module.

- **CSN 4**: a free pin with an internal pull-up at reset, so the nRF24 stays deselected and does not
  disturb the W5500 during boot.
- **CE 3** is a strapping pin, but it only sets the (unused) SDIO timing at reset, so whatever level
  it has at reset the board still boots normally. (Strapping pins are only a problem for a signal that
  must be right at boot, like the SPI clock — not for a chip-enable.)
- **IRQ is not wired.** The nRF24 tools here (`nrf24` RPD channel scan and `mousejack`) poll the
  radio. IO25 is kept for the LoRa DIO1.

**Sharing the bus with the W5500.** Only one driver can own the single SPI host, so the wired Ethernet
and the 2.4 GHz tools are mutually exclusive: starting an nRF24 tool brings the W5500 down and takes
the bus; bringing the wired link up stops the nRF24 tool and takes it back. While the wired link is
down the C5 holds the W5500 in reset (RST, GPIO 5, driven low): its 25 MHz clock has a harmonic in the
GPS band (see [Ethernet](../tools/ethernet.md#only-while-a-wired-tool-is-in-use)). Two details make this
reliable: while the nRF24 holds the bus it drives the W5500's chip-select high (the W5500 would
otherwise float it and drive the shared MISO line, corrupting a read-back); and the radio is re-probed
each time a tool starts, not only once at boot (with the 100 µF cap the nRF24's supply ramps slowly, so
a single boot-time probe can run before its power-on reset finishes). `nrf24 probe [n]` reads a
register back on demand to confirm the radio answers.

### CC1101 (wired and working)

The CC1101 takes the same backbone and adds two pins: **CSN 7**, with a 10 kΩ pull-up to 3V3 so it
stays deselected while the pin is undefined at boot, and **GDO0 26**, the asynchronous data line of
OOK capture and replay. GDO2 is not used. IO7 and IO26 are strapping pins, which is harmless for a
chip-select and a data line. Like the nRF24 it takes the bus only while its tool runs.

### LoRa SX1262

Core1262-868M: CS on IO27 (R3, the 0 Ω that ties it to the RGB LED, stays: at most the LED flickers),
RXEN on IO28 (the BOOT pin, driven by the C5), BUSY on IO2, DIO1 on IO25, RESET on EN (it restarts
with the C5). On the module itself **TXEN and DIO2 are joined by a solder bridge** (neighbouring
pads); neither goes to the C5. In the profile and validated on the bench: the SPI probe answers, the
TCXO locks the oscillator at 1.8 V, and the LoRa tools run on it, driven from the S3's screen over the
link: Monitor, Sniffer, Scanner, Waterfall, Logger, Messaging, Range test, Beacon, Meshtastic, MeshCore
and Reticulum. When it transmits, DIO2 drives the TXEN side of the RF switch by itself
(SetDio2AsRfSwitchCtrl) and RXEN is held low meanwhile - see [lora](../tools/lora.md).

Common ground with the S3. The link is the only wire the C5 needs for the Wi-Fi tools; the module pins
are set when a module is wired.

## Boards

| Board | Pins | Use |
|-------|------|-----|
| Waveshare ESP32-C5-WIFI6-KIT-N32R8-U (WROOM-1U, ext. antenna) | Many | The board on the bench: link plus the FSPI modules (W5500, nRF24, CC1101, LoRa) |
| ESP32-C5-DevKitC-1 / WROOM-1 | Many | Same, with the on-module PCB antenna |
| ESP32-C5 "mini" boards | Few | The link and the radio, no extra modules |

The build target is `esp32-c5-devkitc-1`: the GPIO numbers are the chip's, the same on any C5 board;
only the header silk-screen differs. On the Waveshare board the FSPI pads are on the RST/BOOT-side
header (P1): from 3V3 toward the USB — 3V3, RST, IO2, IO3, IO0, IO1, IO6, IO7, IO8, IO9, IO10, IO26,
IO25, 5V, GND, VBAT. The use of every pad of P1 and P2 is in the
[wiring map](../hardware/wiring.md#board-headers).

## Build and flash

```sh
pio run -e esp32c5 -t upload --upload-port <C5 port>
pio device monitor --port <C5 port>
```

| Environment | Flash | Partition table |
|-------------|-------|-----------------|
| `esp32c5` | 8 MB or more: the DevKitC-1, the Waveshare board | [`mantis_c5_8mb.csv`](../../partitions/mantis_c5_8mb.csv): two 3.9 MB app slots, for the update over the air |
| `esp32c5_mini` | 4 MB: the "mini" boards | [`mantis_c5_4mb.csv`](../../partitions/mantis_c5_4mb.csv): one 2.5 MB app slot, updated from the PC only |

`esp32c5` declares 8 MB also on the 32 MB Waveshare board: the image is the same and the rest of the
flash stays unused. The C5 keeps no files, so neither table has a large filesystem. A board that ran
the older single-app table is flashed once from the PC with the whole set (`-t upload` writes the
bootloader, the partition table, the otadata partition and the app); its settings are kept.

The console is on UART0, which the Waveshare board brings to its "UART" USB-C through a CH343 USB to
serial chip (`ARDUINO_USB_CDC_ON_BOOT=0`). On a board without such a chip, set
`-DARDUINO_USB_CDC_ON_BOOT=1` in `boards/esp32c5.ini` to have the console on the chip's own USB.

Looking at the two USB-C from the front: the **right** one, "UART", carries the console and is the one
for development and for installing (the [Web Flasher](../install.md), esptool): the chip's own USB hangs
on Windows during long sessions, the CH343 does not. The **left** one, "USB", is the chip's own USB
Serial/JTAG: it stays on and installs the firmware too, without the console.

## Check

`info` must show `ESP32-C5` and list `Wi-Fi 5 GHz` among the radios.
