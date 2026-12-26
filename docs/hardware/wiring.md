# Wiring map

The complete wiring of the two-board build: an **ESP32-S3 Nano** (master) and a **Waveshare
ESP32-C5-WIFI6-KIT** (slave), powered by a shield with two 18650 cells. First the full diagram; then,
for each module, every pin with its wire colour and the board pin it goes to.

Final diagram, version 2026-12-22. The complete shopping list and the order of the work are in
[Build your own](../build-your-own.md).

[Full diagram](#full-diagram) · [Power](#power) · [Modules on the S3](#modules-on-the-s3) ·
[Link](#link-between-the-boards) · [Radios on the C5](#radios-on-the-c5) ·
[Headers](#board-headers) · [Parts](#parts-to-add) · [Checks](#checks) · [In the case](#in-the-case)

## Full diagram

[![Complete Mantis wiring diagram: the S3 with its modules on the left, the C5 with the SPI backbone and the radios on the right, power and notes at the bottom](../images/mantis-wiring-en.png)](../images/mantis-wiring-en.png)

Open the image for full size (6540 × 4725 px). The boards are drawn from the component side.
Italian version: [mantis-wiring.png](../images/mantis-wiring.png).

### Shared pins

[![Pins in use and shared pins: which wires go from one module to the next, and which go to one module only](../images/mantis-shared-pins-en.png)](../images/mantis-shared-pins-en.png)

The same wiring, seen as a soldering plan: a wire shared by several modules goes from the board to the
first module, from that one to the second, and so on. No junction boards are needed. Full size:
[mantis-shared-pins-en.png](../images/mantis-shared-pins-en.png).

### Wire colours

| Wire | Colour | Carries |
|------|--------|---------|
| `5V` | orange | 5 V: the 5V-S3 line and the C5 5V pin |
| `3V3` | red | 3.3 V: 3V3-S3 or 3V3-C5 |
| `GND` | black | ground |
| `BAT+` | dark red | + of the cells, for the battery sense |
| `SPI disp` | blue | SPI of display and touch |
| `disp ctrl` | light blue | display and touch control lines |
| `microSD` | teal | microSD |
| `I²C` | green | I²C (RTC + NFC) |
| `NFC ctrl` | green, dashed | NFC IRQ and RST |
| `GPS UART` | brown | GPS UART |
| `IR / batt` | olive | infrared and battery sense |
| `link` | pink | S3 ↔ C5 link and the C5 EN |
| `C5 SPI` | violet | SPI bus shared by the modules of the C5 |
| `radio ctrl` | lilac | CS / IRQ / RST of the radios |
| `joystick` | magenta | joystick |
| — | none | pin left free |

Reading the diagram:

- A dot is a connection; two wires that cross without a dot are not connected.
- Gold pad = pin in use, grey pad = unused pin, square pad = pin 1.
- A coloured tag is a wire to the common point of the same name: `5V-S3`, `3V3-S3`, `3V3-C5`, `GND`.
  3V3-S3 is the S3's 3V3 pin, 3V3-C5 the C5's 3V3 pin: never join the two.

## Power

The shield makes the 5 V and turns it on and off with its key K1; one diode per board stops a USB cable
from powering the other board, the shield or the PC.

[![Complete Mantis power wiring: the 2 × 18650 shield, one diode per board, the ESP32-S3 and the ESP32-C5 with their 5V, GND and 3V3 pins marked, the ON/OFF button and the battery divider](../images/mantis-power-en.png)](../images/mantis-power-en.png)

Open the image for full size (5520 × 4400 px). The boards are drawn from the component side: check each
pin against the silkscreen of your board before soldering.

```
Shield 2 × 18650 (V8) ──5V──┬──► D1 SS34 ──► 5V-S3   S3 5V pin, about 4.7 V
cells in parallel,          │
protection, 5 V boost       └──► D2 SS34 ──► C5 5V   pin P1-14, band towards the board

K1 key of the shield ══ 2 wires ══ ON/OFF button, momentary, 8 × 8 mm
```

| Rail | Comes from | Feeds |
|------|-----------|-------|
| **5V-S3** | D1, straight from the shield: the current does not go through the S3 | S3 5V pin, display VCC, GPS VCC, IR LED (through 47 Ω) |
| **3V3-S3** | the S3 regulator (3V3 pin) | IR receiver, PN532, RTC: same voltage and same power-up as the chip they talk to |
| **3V3-C5** | the C5's 2 A MP1605 buck (P1-1), on the backbone | W5500, nRF24, CC1101, LoRa |
| **GND** | — | common ground: shield, S3, C5 and every module |

> [!WARNING]
> **Never join 3V3-S3 and 3V3-C5.** J1 (battery) on the C5 stays empty. The shield's 3 V outputs
> are not used.

### ON/OFF button

The button on the side of the case is a **momentary** 8 × 8 mm push button, wired with two thin wires
**in parallel with K1**, the key already on the shield: pressing one is the same as pressing the other.
It does not carry the current of the boards.

- **Short press:** the shield turns on its 5 V output, and the S3 and the C5 start.
- **Long press:** the output turns off, and both boards with it.
- Shields sold as V8 are not all the same: try K1 on yours before soldering. Find the two contacts of K1
  with the multimeter: they close only while the key is pressed.
- Do not put a latching switch there: it would keep K1 pressed.

### Shield settings

- Charging from the shield's micro-USB / USB-C.
- HOLD / NORMAL selector: HOLD, so that the shield does not turn itself off when the load is light.
- If your shield also has an ON/OFF slide switch, leave it on.
- If it does not turn on after fitting the cells, connect the charger once.

### USB plugged in: what happens

| Situation | S3 | C5 | Cells |
|-----------|----|----|-------|
| ON, no USB | shield | shield | discharging |
| ON + USB in the S3 | USB S3 | shield | discharging |
| ON + USB in the C5 | shield | USB C5 | discharging |
| ON + USB in both | USB S3 | USB C5 | almost idle |
| OFF + USB in one board | on its USB, if plugged | on its USB, if plugged | isolated |
| USB in the shield | as above | as above | charging |

ON and OFF are the state of the 5 V output, set with the button.

Never two supplies against each other: flash the S3 and the C5 with the cells fitted and the shield
on. The resistors on the link protect a board that is off. With the S3 off, the C5 may stay in
reset through the EN wire (see the link, below). Battery level and divider: [battery](battery.md).

## Modules on the S3

Each table lists the module's pins, the wire colour in the diagram and where the pin goes: the S3
GPIO with its place on the header, counted from the USB end (*top 10* = top row, 10th pin).

### Display 2.8" ILI9341 + touch XPT2046

**S3** · MSP2807 module · 86 × 50 mm · 14-pin header J2.
Power: VCC to **5V-S3** (3V3 regulator on the module), GND to **GND**.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| VCC | `5V` | 5V-S3 | 5V-S3 strip |
| GND | `GND` | GND | |
| CS | `disp ctrl` | **GPIO 10** · top 10 | |
| RESET | `disp ctrl` | **GPIO 21** · bottom 11 | |
| DC | `disp ctrl` | **GPIO 14** · top 6 | |
| SDI (MOSI) | `SPI disp` | **GPIO 11** · top 9 | joined with T_DIN |
| SCK | `SPI disp` | **GPIO 12** · top 8 | joined with T_CLK |
| LED | `disp ctrl` | **GPIO 48** · bottom 6 | backlight |
| SDO (MISO) | `SPI disp` | **GPIO 13** · top 7 | optional · joined with T_DO |
| T_CLK | `SPI disp` | **GPIO 12** · top 8 | |
| T_CS | `disp ctrl` | **GPIO 15** · bottom 16 | |
| T_DIN | `SPI disp` | **GPIO 11** · top 9 | |
| T_DO | `SPI disp` | **GPIO 13** · top 7 | |
| T_IRQ | — | not wired | the touch is read over SPI; GPIO 16 is the joystick's RIGHT |

- Display and touch share SCK 12, MOSI 11 and MISO 13: the joints are three bridges on the
  14-pin header of the display.
- In the case the display is on the shell and the S3 on the lid: keep these wires as short as the lid
  allows, with a ground between the fast ones (40 MHz; if the picture glitches, `lcd clock 27`).

Check: `lcd`. Display details: [display-2.8-spi](display-2.8-spi.md).

### microSD (on the display module)

**S3** · 4-pin header J4 · SPI bus separate from the display's.
Power: from the display module (VCC 5V).

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| SD_SCK | `microSD` | **GPIO 7** · top 13 | |
| SD_MISO | `microSD` | **GPIO 5** · top 16 | |
| SD_MOSI | `microSD` | **GPIO 6** · top 15 | |
| SD_CS | `microSD` | **GPIO 17** · bottom 14 | |

- In the case the microSD is on the right side.

Check: `sd probe`.

### GPS NEO-6M

**S3** · GY-NEO6MV2 · 25 × 35 mm · UART1 at 9600 baud.
Power: VCC to **5V-S3**, GND to **GND**.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| VCC | `5V` | 5V-S3 | |
| RX | `GPS UART` | **GPIO 8** · top 12 | TX of the S3 |
| TX | `GPS UART` | **GPIO 18** · bottom 13 | RX of the S3 |
| GND | `GND` | GND | |

- TX and RX cross: the GPS TX goes into the S3 RX.
- With its RX wired, the S3 can put the module into backup mode for stand-by and wake it again.

Check: `gps`.

### IR receiver

**S3** · VS1838B · 38 kHz · 3 pins.
Power: VCC to **3V3-S3**, GND to **GND**.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| OUT | `IR / batt` | **GPIO 3** · top 18 | |
| GND | `GND` | GND | |
| VCC | `3V3` | 3V3-S3 | |

- The pin order changes between models: check the silkscreen.

Tool: [ir](../tools/ir.md).

### IR transmitter

**S3** · on perfboard · 940 nm LED · range about 10 m.
Power: LED from **5V-S3**; emitter to **GND**.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| IN | `IR / batt` | **GPIO 47** · bottom 7 | 1 kΩ in series to the base |
| 2N2222 base | `IR / batt` | 1 kΩ ← IN | 10 kΩ from the base to GND |
| Emitter (E) | `GND` | GND | |
| Collector (C) | — | cathode (K) of the IR LED | |
| Anode (A) of the IR LED | `5V` | 47 Ω → 5V-S3 | |

```
5V-S3 ──[ 47 Ω ]── LED A ── LED K ──C┐
                                     2N2222
GPIO 47 ──[ 1 kΩ ]──┬── B           E┴── GND
                    │
                [ 10 kΩ ]
                    │
                   GND
```

Parts: 2N2222 · 1 kΩ · 10 kΩ · 47 Ω · 940 nm IR LED.

- GPIO 47 high = LED on (non-inverting driver).
- On the component side the pad is printed `37`; underneath it reads 47: it is GPIO 47.

### 5-way joystick

**S3** · 41 × 25 mm · contacts close to COM.
No power: COM to **GND**.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| COM | `GND` | GND | |
| UP | `joystick` | **GPIO 16** · bottom 15 | real direction **RIGHT** |
| DWN | `joystick` | **GPIO 46** · bottom 20 | real direction **LEFT**; check the pad under the board |
| LET | `joystick` | **GPIO 38** · bottom 8 | real direction **UP** |
| RHT | `joystick` | **GPIO 39** · bottom 9 | real direction **DOWN** |
| MID | `joystick` | **GPIO 0** · bottom 5 | centre click (OK) |
| SET | — | free | |
| RST | — | free | |

- Solder by the **printed names**, not by the directions: the header points to the right seen from the
  front of the case, so the printed names do not match the real directions.
- Seen from the back with the case open, the header is on the left and the pins are, from the top:
  RST, SET, MID, RHT, LET, DWN, UP, COM.
- Six pins are used, five wires reach the S3, one per direction and one for the click.
- Before soldering, check with a tester: push the stick towards the header, COM and UP must close;
  UP and MID must not conduct between them.
- GPIO 0 is BOOT: OK held at power-on = download mode.
- In the firmware: UP and DOWN move, OK or RIGHT opens, LEFT goes back; in the on-screen keyboard
  LEFT and RIGHT move along the row. See [Navigation keys](../ui.md#navigation-keys-joystick).
  Check with the console command `joy`.
- Until 0.1.2 UP and MID were joined on GPIO 0 and the touch T_IRQ was on GPIO 16: RIGHT could not be
  told from OK, and in the keyboard RIGHT typed a key. Firmware 0.1.3 reads RIGHT on GPIO 16.

### NFC PN532 V3

**S3** · I²C address 0x24 · DIP switch 1 = ON, 2 = OFF.
Power: VCC to **3V3-S3**, GND to **GND**.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| GND | `GND` | GND | 4-pin I²C header |
| VCC | `3V3` | 3V3-S3 | |
| SDA | `I²C` | **GPIO 41** · bottom 17 | shared with the RTC |
| SCL | `I²C` | **GPIO 42** · bottom 18 | shared with the RTC |
| IRQ | `NFC ctrl` | **GPIO 40** · bottom 10 | 8-pin header |
| RSTO | `NFC ctrl` | **GPIO 45** · bottom 19 | 8-pin header |
| SCK · MISO · MOSI · SS · VCC · GND | — | free | rest of the 8-pin header |

- RST 45 is pulsed at boot: it frees the module if it stays in emulation.

Check: `i2c` must find 0x24. Tool: [nfc](../tools/nfc.md).

### RTC DS3231

**S3** · ZS-042 · I²C address 0x68.
Power: VCC to **3V3-S3**, GND to **GND**.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| SCL | `I²C` | **GPIO 42** · bottom 18 | |
| SDA | `I²C` | **GPIO 41** · bottom 17 | |
| VCC | `3V3` | 3V3-S3 | |
| GND | `GND` | GND | |
| 32K · SQW | — | free | |

Check: `i2c` must find 0x68. Details: [rtc-ds3231](rtc-ds3231.md).

### Battery sense

**S3** · half-voltage divider on the cells.
Taken from the BAT+ of the cells: it is there also when the shield is off.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| BAT+ | `BAT+` | R1 100 kΩ → node | from the cells, not from the 5 V |
| Node | `IR / batt` | **GPIO 1** · top 20 | ADC |
| Node | `GND` | R2 100 kΩ → GND | |
| GPIO 1 | `GND` | 100 nF → GND | filter |

Parts: 2 × 100 kΩ · 100 nF.

- With the cells fitted, GPIO 1 reads about 1.5 to 2.1 V: half the cell voltage.

Check: `battery`. Details: [battery](battery.md).

## Link between the boards

Three wires and the common ground: a UART in both directions and the reset of the C5.

### Link S3 ↔ C5

**S3 + C5** · UART at 115200 baud · S3 master, C5 slave.
Common GND from the shield; no power wire between the boards.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| S3 GPIO 4 (TX) | `link` | **C5 IO23** · P2-5 | 1 kΩ in series |
| C5 IO24 (TX) | `link` | **S3 GPIO 2** · top 19 | 1 kΩ in series · P2-4 |
| S3 GPIO 9 | `link` | **C5 EN** · P1-2 | **330 Ω** in series · reset / wake of the C5 |

Parts: 2 × 1 kΩ · 1 × 330 Ω.

- The resistors protect a board that is off while the other is on.
- The EN wire takes 330 Ω, not 1 kΩ. The LoRa RESET sits on the same pin and adds its pull-up, so the
  S3 has to pull harder to bring EN under the reset threshold (about 0.8 V). Measured on 2026-12-22 on
  a unit that had several kΩ on this wire: EN only came down to about 2.2 V and `link wake` did
  nothing. The 330 Ω value is worked out from that measurement (pull-up on EN estimated at 3–4 kΩ),
  and checked on the same unit: with it, `link wake` restarts the C5 both from deep sleep and while
  it runs.
- With the S3 unpowered and the C5 powered, EN is held down through the pin of the S3, so the C5 may
  stay in reset. Power the two boards together, as the shield does, or take the EN wire off to run
  the C5 alone.
- The S3 sends PING, the C5 replies PONG. The S3 drives EN low for a moment to reset or wake the C5,
  otherwise leaves it high-impedance so the C5's own pull-up runs it.

## Radios on the C5

All the radios share the same SPI bus and add only their own control pins. P1 is the lower
header of the C5 (pin 1 = 3V3), P2 the upper one (pin 1 = GND).

### C5 backbone

**C5** · 5 shared wires, in a daisy chain: C5 → CC1101 → nRF24 → W5500, with a short branch to the LoRa.
The radios take 3V3 and GND from the same chain. In the tables below *backbone* means these five wires.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| 3V3-C5 | `3V3` | **C5 3V3** · P1-1 | never joined to 3V3-S3 |
| GND | `GND` | **C5 GND** · P1-15 | |
| SCK | `C5 SPI` | **C5 IO9** · P1-10 | |
| MOSI | `C5 SPI` | **C5 IO8** · P1-9 | |
| MISO | `C5 SPI` | **C5 IO1** · P1-6 | |

- One SPI bus for every radio: one works at a time. Keep the SPI wires short (10 cm at most).
- Solder these wires, no dupont jumpers: false contacts on the shared bus kept every radio silent.

Check: `subghz pins` · `subghz bus`. Board details: [esp32c5](../boards/esp32c5.md).

### W5500 Ethernet

**C5** · 55 × 28 mm with RJ45 · 2 × 5 header: follow the silkscreen.
Power: 3.3V to **3V3-C5**; the 5V pin stays free.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| NC | — | free | |
| INT | `radio ctrl` | **C5 IO0** · P1-5 | |
| RST | `radio ctrl` | **C5 IO5** · P2-9 | needed: the firmware holds the W5500 in reset while the wired link is down (its clock disturbs the GPS) |
| GND | `GND` | backbone GND | |
| 5V | — | free | do not connect it |
| SCLK | `C5 SPI` | backbone SCK | |
| SCS | `radio ctrl` | **C5 IO10** · P1-11 | |
| MOSI | `C5 SPI` | backbone MOSI | |
| MISO | `C5 SPI` | backbone MISO | |
| 3.3V | `3V3` | backbone 3V3-C5 | |

Tool: [ethernet](../tools/ethernet.md).

### nRF24L01+ PA+LNA

**C5** · 2.4 GHz · 41 × 15 mm + SMA · 2 × 4 header, pin 1 = GND.
Power: VCC to **3V3-C5**, with 100 nF + 100 µF next to the module.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| GND | `GND` | backbone GND | pin 1 |
| VCC | `3V3` | backbone 3V3-C5 | 100 nF + 100 µF to GND |
| CE | `radio ctrl` | **C5 IO3** · P1-4 | |
| CSN | `radio ctrl` | **C5 IO4** · P2-8 | |
| SCK | `C5 SPI` | backbone SCK | |
| MOSI | `C5 SPI` | backbone MOSI | |
| MISO | `C5 SPI` | backbone MISO | |
| IRQ | — | free | the firmware polls |

Parts: 100 nF + 100 µF.

Check: `nrf24 probe`. Tool: [nrf24](../tools/nrf24.md).

### CC1101 433 MHz

**C5** · Ebyte E07-M1101D-SMA · 28 × 15 mm (38 with the SMA) · 2 × 4 header.
Power: VCC to **3V3-C5**.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| GND | `GND` | backbone GND | |
| VCC | `3V3` | backbone 3V3-C5 | |
| GDO0 | `radio ctrl` | **C5 IO26** · P1-12 | |
| CSN | `radio ctrl` | **C5 IO7** · P1-8 | 10 kΩ from CSN to 3V3 |
| SCK | `C5 SPI` | backbone SCK | |
| MOSI | `C5 SPI` | backbone MOSI | |
| MISO | `C5 SPI` | backbone MISO | |
| GDO2 | — | free | |

Parts: 10 kΩ.

- The 10 kΩ pull-up keeps the CC1101 deselected at boot.

Check: `subghz pins` · `subghz bus`.

### LoRa Core1262-868M

**C5** · 21 × 26 mm · pins listed as seen from below.
Power: 3V3 to **3V3-C5**.

> [!IMPORTANT]
> **Solder bridge on the module: TXEN to DIO2**, the two pads next to each other. No wire goes from
> these two pads to the C5.

| Pin | Wire | Goes to | Notes |
|-----|------|---------|-------|
| ANT | — | IPEX → pigtail → SMA 868 | antenna |
| GND (left side) | `GND` | backbone GND | |
| CS | `radio ctrl` | **C5 IO27** · P2-7 | R3 stays on the board |
| CLK | `C5 SPI` | backbone SCK | |
| MOSI | `C5 SPI` | backbone MOSI | |
| MISO | `C5 SPI` | backbone MISO | |
| RESET | `link` | C5 EN · P1-2 | restarts with the C5 |
| BUSY | `radio ctrl` | **C5 IO2** · P1-3 | |
| GND (right side, 1st) | `GND` | backbone GND | the other two GND pins stay free |
| RXEN | `radio ctrl` | **C5 IO28** · P2-11 | IO28 = BOOT |
| TXEN | — | **solder bridge to DIO2** | the pad next to it; no wire to the C5 |
| DIO2 | — | **solder bridge to TXEN** | |
| DIO1 | `radio ctrl` | **C5 IO25** · P1-13 | the nRF24 IRQ stays free |
| 3V3 | `3V3` | backbone 3V3-C5 | |

Parts: IPEX → SMA 868 pigtail.

- IO27 already has a 10 kΩ pull-up on the board: fine as a CS. R3, the 0 Ω link to the RGB LED,
  stays: the LED input does not load the line, at most the LED flickers.
- Antenna switch: RXEN high = receive, TXEN high = transmit, never both. DIO2 goes high during a
  transmission and drives TXEN through the bridge; the C5 drives RXEN.
- RXEN is on IO28 because IO28 is BOOT: a line driven by the C5 cannot hold it low at reset. BUSY
  is an output of the module, so it goes on IO2.
- In the firmware profile and validated on the bench: the activity monitor, the packet sniffer, the
  network scanner, the band waterfall, the GPS logger, messaging, the range test, the test beacon, the
  Meshtastic and MeshCore nodes and the Reticulum reader and RNode run on it (driven from the S3's screen
  over the link).

## Board headers

Pins in use with their use; a blank use means the pin is free. The S3 is seen from the component side
with the USB on the left; the C5 from the component side.

<table>
<tr><td valign="top">

**S3 · top row** (from the USB, display side)

| No. | Pin | Use |
|----:|-----|-----|
| 1 | GND | GND |
| 2 | 3V3 | 3V3-S3 |
| 3 | 3V3 | |
| 4 | 3V3 | |
| 5 | RST | |
| 6 | 14 | LCD DC |
| 7 | 13 | MISO display/touch |
| 8 | 12 | SCK display/touch |
| 9 | 11 | MOSI display/touch |
| 10 | 10 | LCD CS |
| 11 | 9 | EN → C5 |
| 12 | 8 | TX → GPS RX |
| 13 | 7 | SD SCK |
| 14 | GND | GND |
| 15 | 6 | SD MOSI |
| 16 | 5 | SD MISO |
| 17 | 4 | TX → C5 (link) |
| 18 | 3 | IR receiver |
| 19 | 2 | RX ← C5 (link) |
| 20 | 1 | BATT ← divider |

</td><td valign="top">

**S3 · bottom row** (from the USB; 0 = BOOT)

| No. | Pin | Use |
|----:|-----|-----|
| 1 | GND | GND |
| 2 | 5V | 5V-S3 |
| 3 | 5V | |
| 4 | 5V | |
| 5 | 0 | Joystick pin MID = OK (BOOT) |
| 6 | 48 | LCD LED |
| 7 | 47 | IR transmitter |
| 8 | 38 | Joystick pin LET = UP |
| 9 | 39 | Joystick pin RHT = DOWN |
| 10 | 40 | NFC IRQ |
| 11 | 21 | LCD RST |
| 12 | GND | GND |
| 13 | 18 | RX ← GPS TX |
| 14 | 17 | SD CS |
| 15 | 16 | Joystick pin UP = RIGHT |
| 16 | 15 | T_CS |
| 17 | 41 | SDA |
| 18 | 42 | SCL |
| 19 | 45 | NFC RST |
| 20 | 46 | Joystick pin DWN = LEFT |

</td></tr>
<tr><td valign="top">

**C5 · P1** (lower, pin 1 = 3V3)

| No. | Pin | Use |
|----:|-----|-----|
| 1 | 3V3 | 3V3-C5 → backbone |
| 2 | EN | EN ← S3 GPIO 9 · LoRa RESET |
| 3 | IO2 | LoRa BUSY |
| 4 | IO3 | nRF24 CE |
| 5 | IO0 | W5500 INT |
| 6 | IO1 | MISO → backbone |
| 7 | IO6 | do NOT use: battery divider |
| 8 | IO7 | CC1101 CSN |
| 9 | IO8 | MOSI → backbone |
| 10 | IO9 | SCK → backbone |
| 11 | IO10 | W5500 CS |
| 12 | IO26 | CC1101 GDO0 |
| 13 | IO25 | LoRa DIO1 |
| 14 | 5V | 5V ← D2 |
| 15 | GND | GND → backbone |
| 16 | BAT | J1 empty: do not use |

</td><td valign="top">

**C5 · P2** (upper, pin 1 = GND)

| No. | Pin | Use |
|----:|-----|-----|
| 1 | GND | GND |
| 2 | TX · IO11 | CH343 (USB-UART) |
| 3 | RX · IO12 | CH343 (USB-UART) |
| 4 | IO24 | TX → S3 GPIO 2 (link) |
| 5 | IO23 | RX ← S3 GPIO 4 (link) |
| 6 | IO15 | PSRAM: do not use |
| 7 | IO27 | LoRa CS |
| 8 | IO4 | nRF24 CSN |
| 9 | IO5 | W5500 RST |
| 10 | NC | |
| 11 | IO28 | LoRa RXEN |
| 12 | GND | GND |
| 13 | IO14 | USB D+ |
| 14 | IO13 | USB D− |
| 15 | GND | GND |
| 16 | BAT | do not use |

</td></tr>
</table>

## Parts to add

The small parts, by place. The complete list, with the modules, the antennas and the screws, is in
[Build your own](../build-your-own.md#1-get-the-parts).

| Where | Parts |
|-------|-------|
| Power | 2 × SS34 · momentary 8 × 8 mm push button |
| Link | 2 × 1 kΩ · 1 × 330 Ω |
| CC1101 | 10 kΩ from CSN to 3V3 |
| Battery sense | 2 × 100 kΩ + 100 nF |
| nRF24 | 100 nF + 100 µF |
| IR transmitter | 2N2222 · 1 kΩ · 10 kΩ · 47 Ω · 940 nm LED |
| LoRa | IPEX → SMA 868 pigtail |
| Assembly | thin wire or ribbon · a small piece of perfboard for the IR transmitter |

## Checks

After assembly: first with the multimeter and no boards fitted, then from the console.

**With the multimeter**

- Without the boards, shield on: output about 5.1 V, after D1 and D2 slightly less (about 4.7 V only
  once the boards are running). Cells between 3.0 and 4.2 V.
- With the boards: 3V3 present on the S3 and on the C5, but the two 3V3 NOT connected to each other.
- S3 GPIO 1 between about 1.5 and 2.1 V.

**From the console**

- S3: `battery` · `i2c` (must find 0x68 and 0x24) · `lcd` · `sd probe` · `gps`
- C5: `nrf24 probe` · `subghz pins` · `subghz bus`

## In the case

Physical layout of the final Mantide, 91.6 × 170.5 × 44 mm; details and measurements in the
[case page](case.md).

| Half | What it carries |
|------|-----------------|
| **Shell** | display with the microSD on the right side, joystick, GPS, IR LED and IR receiver, nRF24, CC1101, antenna sockets |
| **Plate**, screwed to the shell behind the display | ESP32-C5, LoRa, ON/OFF button |
| **Lid** | battery shield, ESP32-S3 Nano, PN532, RTC, W5500 |

- These wires cross between the shell and the lid: from the S3, the display, the touch, the microSD, the
  GPS, the joystick, the infrared and the link to the C5; from the C5, the W5500; the two wires of the
  ON/OFF button; and the 5 V and the ground. Leave enough slack to lay the lid aside.
- The PN532, the RTC and the battery sense stay on the lid with the S3.
- The case has no seat for junction boards: solder the shared wires from one module to the next, as in
  [Shared pins](#shared-pins), and insulate the joints.
- The display sits with the SD slot on the right side: `setRotation(0)`, as in the firmware.

Pins from the firmware board profiles ([`esp32s3_nano.h`](../../src/hal/boards/esp32s3_nano.h),
[`esp32c5.h`](../../src/hal/boards/esp32c5.h)) and the official Waveshare schematic of the C5.
