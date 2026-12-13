# Case 3D: the Mantide

The 3D-printed enclosure of Mantis, in the **Mantide** shape. The real modules sit inside, each on a
printed seat with its own fixing; the display plugs in without cables; four perfboards hold the
connections, the battery divider and the infrared parts; every cable has its route; a lid with four
screws gives access to the two 18650 cells and to the coin cell of the RTC. The wiring it holds is in
the [wiring map](wiring.md).

| | |
|---|---|
| Size | 103.7 × 165.7 × 50 mm without antennas; body 81.5 mm wide |
| Battery | V8 shield with 2 × 18650 cells in parallel, cells towards the lid; KCD11 switch on the left side |
| Print | front shell 47.5 mm deep and a 2.5 mm lid; fits a Bambu Lab A1 mini (180 mm) |
| Materials | graphite PETG, dark front panel, translucent eyes, lime legs, logo and NFC mark as inlays |

[Inside](#inside) · [Shell supports](#the-475-shell-and-its-supports) · [Fixings](#how-each-module-is-held) ·
[Perfboards](#the-four-perfboards) · [Cables](#cables) · [Ribbon](#the-30-wire-ribbon) ·
[Assembly](#assembly-bench-first-then-inside) · [Drawings](#dimensioned-drawings) ·
[Fusion](#in-fusion) · [Measure first](#measure-before-printing)

## Where everything goes

| Area | What |
|------|------|
| Front | display in the centre, logo and joystick below it, GPS between the eyes |
| Middle layer | S3 perfboard at the bottom and C5 perfboard at the top, both plugged onto the display; a 30-wire ribbon between them |
| Back | shield with the 18650 cells; CC1101 and nRF24 standing at the sides; W5500, LoRa and RTC in the head |
| Lid | PN532 under the NFC mark, 4 M3 screws |
| Edges | ON/OFF and RJ45 on the left; SD, 2.4 GHz SMA and C5 USB-C on the right; 433 and 868 MHz SMA and the two IR parts at the top, flush; S3 USB-C and shield charging at the bottom |

## Inside

The outline is the Mantide's, scaled to **111 %** of the original: **103.7 × 165.7 × 50 mm**. The
display is fitted as in the prototype, with the SD coming out of the **right side**: the firmware
stays as it is. Every part below, cables included, is modelled as a volume with its real
measurements and checked by a script: none touches another (at least 0.8 mm apart) and all stay
inside the walls.

<img src="../images/case-inside.svg" alt="Internal plan of the Mantide case: modules and seats seen from the front, posts and rests in orange" width="420">

*Internal plan: modules and seats seen from the front; posts, rests and guides in orange.*

- **Three layers, fitted from the front to the back.** On the front the display, joystick and GPS;
  in the middle two perfboards joined by a ribbon; at the back the shield with the two 18650 cells,
  CC1101 and nRF24 standing at the sides, and W5500, LoRa and RTC in the head. The PN532 is on the
  lid.
- **The display plugs in, it is not wired.** J4 (the SD, at the bottom) goes into a female header on
  the **S3 perfboard**; J2 (14 pins, at the top) goes into a female header on the **C5 perfboard**.
  The two perfboards are screwed down after being plugged in: the display aligns them.
- **A 30-wire ribbon** (2 × 15 connectors, 2.54 mm pitch) carries from the C5 perfboard to the S3
  perfboard the display and touch signals, the link, I²C, GPS, IR and NFC, with 8 grounds among the
  fast wires. The 5 V from the switch reaches the two perfboards on two wires of its own.
- **Every module has its own lead** ending in a connector on the nearest perfboard: it unplugs
  without desoldering. The cables that cross the case have a traced route, checked like the parts.
- **From the lid** (4 M3 screws in heat-set inserts) you reach the 18650 cells, the RTC's CR2032 and
  the CC1101 and nRF24, which slide out of their seats. The PN532 comes away with the lid.

## The 47.5 shell and its supports

<img src="../images/case-shell.svg" alt="Empty Mantide front shell seen from the front, with the supports numbered 1 to 14" width="420">

*The empty front shell, seen from the front as in the tables. The numbers are the support types;
the dashed lines are the cables to route.*

| No. | Support | Starts from | Holds |
|----:|---------|-------------|-------|
| 1 | Display posts × 4 | front | display, Ø3.2 holes |
| 2 | Joystick posts × 4 | front | joystick |
| 3 | S3 perfboard posts × 3 | front | S3 perfboard |
| 4 | Shield rests × 4 | wall | V8 shield |
| 5 | C5 perfboard posts × 4 | front | C5 perfboard |
| 6 | CC1101 comb seat | wall | CC1101, standing |
| 7 | nRF24 comb seat | wall | nRF24, standing |
| 8 | W5500 ledge + rib | wall | W5500 (the RJ45 enters its window) |
| 9 | IR guides × 2 | wall | IR perfboards |
| 10 | GPS posts × 4 | front | GPS |
| 11 | LoRa posts × 2 | front | LoRa adapter |
| 12 | RTC cradle | wall | RTC |
| 13 | Cable-tie bridges × 4 | wall | cables, with 2.5 mm ties |
| 14 | Lid screw posts × 4 | wall | lid screws |
| 15 | Stops on the lid | lid | CC1101, nRF24 and RTC, with the lid closed |

The module posts start from the inner face of the front (D 2.5) and reach under the part they hold;
rests, combs, ledge, guides, cradle and bridges come out of the wall. The coordinates of each are in
the [seats table](#printed-seats-and-fixings).

## How each module is held

| Module | How it stays in place | Support | Screws |
|--------|-----------------------|---------|--------|
| **Display 2.8"** | glass against the front, 4 screws in its Ø3.2 holes on the 4 mm posts | 1 | 4 × M3 × 6 |
| **Joystick** | 4 screws on the 5.5 mm posts; the lever comes out of the hole | 2 | 4 × M2 × 6 |
| **GPS** | 4 screws on the 4.5 mm posts; the antenna faces the front between the eyes | 10 | 4 × M2 × 6 |
| **ESP32-S3 Nano** | has no holes and needs none: it is soldered by its 30 pins to the S3 perfboard, and the perfboard is screwed | — | — |
| **S3 perfboard** | pushed onto the display's J4, then 3 screws on the 16.6 mm posts | 3 | 3 × M2.5 × 6 |
| **C5 perfboard** | pushed onto the display's J2, then 4 screws on the 16.6 mm posts | 5 | 4 × M2.5 × 6 |
| **ESP32-C5** | plugged into the two 1 × 16 female headers of the C5 perfboard: it slides out | — | — |
| **Shield V8** | 4 screws in its corner holes, on rests coming out of the walls (8 mm high at the bottom, a 5 mm block at the top) | 4 | 4 × M3 × 8 |
| **CC1101 · nRF24** | standing in a comb seat on the wall; a stop under the lid holds them down | 6 · 7 · 15 | — |
| **W5500** | resting on ledge and rib, the RJ45 in its window; one screw if the module has a hole above the ledge | 8 | 1 × M2 × 6 |
| **LoRa** | 2 screws on the 9.3 mm posts | 11 | 2 × M2 × 6 |
| **RTC DS3231** | slid into the cradle on the wall of the head; the lid stop locks it | 12 · 15 | — |
| **IR TX · IR RX** | the 3 × 5 perfboards snap into the guide; LED and receiver in the hole in the edge | 9 | — |
| **PN532** | on the lid, under the NFC mark, on 2 printed pins through its holes | lid | — |
| **KCD11 · SMA · USB-C** | the KCD11 snaps in, the three SMA with their nut, the panel USB-C socket on the bottom with its own screws | — | those of the socket |

Self-tapping screws go into the posts' pilot holes: Ø1.7 for M2, Ø2.1 for M2.5, Ø2.6 for M3. These are
typical values for PETG: try yours on a test piece before printing the shell. Posts of 4 to 6 mm are
too thin for heat-set inserts; the M3 inserts (Ø4.0 hole) go only in the 4 Ø7 posts of the lid, which
is opened often.

## The four perfboards

| Board | Size | What is on it | Connectors | Fixing holes Ø2.7 |
|-------|------|---------------|------------|-------------------|
| **S3 perfboard** | 25 × 14 holes, 63.5 × 35.6 mm | ESP32-S3 soldered by its pins (components towards the display); D1 SS34 on the 5 V; 3 × 1 kΩ on the link (TX, RX, EN); 2 × 100 kΩ + 100 nF divider from the cells' + to GPIO 1 | 1 × 4 female for the display's J4 (front); 6-pin joystick; 5V-SW + GND; cells +; 2 × 15 ribbon at 90° | (3.4; 31) (60.1; 31) (3.9; 5) |
| **C5 perfboard** | 28 × 11 holes, 71.1 × 27.9 mm | ESP32-C5 on two 1 × 16 female headers (it slides out); SPI backbone SCK IO9, MOSI IO8, MISO IO1 + 3V3-C5 + GND; D2 SS34; 10 kΩ CSN → 3V3 (CC1101); 100 nF + 100 µF (nRF24); 1 kΩ on BUSY (LoRa); the display's T_CLK, T_DIN, T_DO joined to its SCK, MOSI, MISO | 1 × 14 female for the display's J2 (front); 90° ports on the bottom edge for CC1101 and nRF24; ports for W5500, LoRa, GPS, RTC, PN532, IR TX, IR RX; 5V-SW + GND; 2 × 15 ribbon | (4.1; 5.5) (4.1; 24.5) (67.1; 5.5) (67.1; 24.5) |
| **IR TX** | 3 × 5 holes, 9 × 13 mm | 940 nm LED (flush with the upper right edge), 2N2222, 47 Ω, 1 kΩ, 10 kΩ | 3 wires: 5V, GND, IR TX | none: guide |
| **IR RX** | 3 × 5 holes, 9 × 13 mm | VS1838B (flush with the upper left edge) | 3 wires: 3V3, GND, IR RX | none: guide |

Holes in mm from the bottom-left corner of the board, seen from the front of the case (component
side). Cut the boards from a double-sided, 2.54 mm pitch perfboard; drill the fixing holes where they
fall, even between two pads. The ports are 90° male pins: the leads lie flat and the layer in front
of the boards stays under 2.6 mm.

## Cables

| From | To | Wires | How and where it runs |
|------|----|------:|-----------------------|
| Display J4, SD (4) | S3 perfboard | — | plugs in directly |
| Display J2 (14) | C5 perfboard, then the ribbon | — | plugs in directly |
| S3 perfboard | C5 perfboard | 30 | 2 × 15 IDC ribbon, 1.27 mm cable pitch, 9 cm between the connectors; runs in front of the shield |
| Shield 5V and GND | KCD11, then S3 perfboard and C5 perfboard | 2 + 2 + 2 | AWG22, faston on the KCD11; the wire to the C5 runs up the left wall |
| Shield, + of the cells | S3 perfboard (divider) | 1 | AWG26 |
| Joystick | S3 perfboard | 6 | 6 cm dupont |
| CC1101 · nRF24 | C5 perfboard, ports on the bottom edge | 7 · 7 | 12 cm dupont ribbon: runs down in front of the module, passes under the C5 perfboard and enters from below |
| W5500 · LoRa | C5 perfboard | 8 · 10 | 6–8 cm dupont |
| GPS · RTC · PN532 | C5 perfboard (S3 section) | 4 · 4 · 6 | dupont; the PN532 with 15 cm, so the lid can be laid aside |
| IR TX · IR RX | C5 perfboard (S3 section) | 3 · 3 | 6 cm dupont |
| USB-C of the S3 | socket on the bottom | — | 10 cm USB-C extension with a 90° plug: runs down on the right and through the bridge on the bottom |
| CC1101 | 433 MHz SMA at the top | — | 15 cm SMA extension: up the left wall behind the C5 perfboard, then down to the connector through the gap in the W5500 rib (2 bridges) |
| LoRa | 868 MHz SMA at the top | — | 10 cm IPEX → SMA pigtail, in front of the module |
| nRF24 | 2.4 GHz SMA on the right side | — | 8 cm SMA extension, up behind the ESP32-C5 |

## The 30-wire ribbon

<table>
<tr><td valign="top">

| Wire | Signal | On the S3 |
|-----:|--------|-----------|
| 1 | GND | |
| 2 | 5V-S3 | display, GPS, IR LED |
| 3 | 3V3-S3 | RTC, PN532, IR receiver |
| 4 | GND | |
| 5 | SCK display + touch | GPIO 12 |
| 6 | GND | guard between the fast wires |
| 7 | MOSI display + touch | GPIO 11 |
| 8 | MISO display + touch | GPIO 13 |
| 9 | GND | |
| 10 | display CS | GPIO 10 |
| 11 | display DC | GPIO 14 |
| 12 | display RESET | GPIO 21 |
| 13 | display LED (backlight) | GPIO 48 |
| 14 | GND | |
| 15 | touch T_CS | GPIO 15 |

</td><td valign="top">

| Wire | Signal | On the S3 |
|-----:|--------|-----------|
| 16 | touch T_IRQ | GPIO 16 |
| 17 | GND | |
| 18 | link TX S3 → RX C5 (IO23) | GPIO 4, 1 kΩ on the S3 perfboard |
| 19 | link RX S3 ← TX C5 (IO24) | GPIO 2, 1 kΩ |
| 20 | EN of the C5 | GPIO 9, 1 kΩ |
| 21 | GND | |
| 22 | SDA (RTC, PN532) | GPIO 41 |
| 23 | SCL (RTC, PN532) | GPIO 42 |
| 24 | PN532 IRQ | GPIO 40 |
| 25 | PN532 RST | GPIO 45 |
| 26 | GPS RX ← S3 | GPIO 8 |
| 27 | GPS TX → S3 | GPIO 18 |
| 28 | IR RX | GPIO 3 |
| 29 | IR TX (2N2222 base) | GPIO 47 |
| 30 | GND | |

</td></tr>
</table>

Wire 1 is on the side of the connector's triangle. The display runs at 40 MHz and now goes through
the ribbon: with the grounds among the wires it should work; if lines or wrong colours appear, type
`lcd clock 27` in the console and restart.

## Assembly: bench first, then inside

1. **On the bench.** Solder each module's lead with its connector, at the lengths in the cable table.
   Finish the two perfboards and crimp the ribbon.
2. **Test everything outside the case.** Plug the display onto the two perfboards: it holds them at
   the right distance, as in the case. Connect ribbon, modules, shield and antennas, power on and
   test every function. No more soldering once inside the case.
3. **Empty shell.** Eyes, the 3 SMA with their nut, KCD11 snapped in, USB-C socket on the bottom, the
   two IR perfboards in their guides.
4. **Front.** Joystick and GPS on their posts, then the display with its 4 screws, SD towards the
   right side.
5. **Head.** The 433 MHz SMA extension on the connector at the top, run down through the gap in the
   rib. Then the W5500 on the ledge with the RJ45 in its window, LoRa on its posts, RTC in its cradle.
6. **S3 perfboard**, with ribbon, joystick, switch wires and cells + already plugged in: push it onto
   J4 and screw it down. Then the **C5 perfboard**: push it onto J2, connect the other end of the
   ribbon, screw it down and plug in the leads from the head.
7. **Back.** Shield on the 4 rests with the M3 screws, and its wires to the KCD11. Then CC1101 and
   nRF24 in the comb seats: leads in front of the module down under the C5 perfboard, SMA extensions
   in the bridges with the ties.
8. **Lid** with the PN532: plug in its lead and close with 4 M3 screws.

Space is tight but every cable has its corridor. The order matters: each layer covers the screws of
the one before, so there is no going back without taking it apart.

## Dimensioned drawings

Dimensions in mm. **X** from left to right with 0 on the axis, seen from the front; **Y** from the
outer bottom; **D** (depth) from the front face towards the back. The lid is drawn seen from the
back.

| | |
|:---:|:---:|
| <img src="../images/case-front.svg" alt="Front of the Mantide case, dimensioned" width="380"> | <img src="../images/case-lid.svg" alt="Lid of the Mantide case, dimensioned, seen from the back" width="380"> |
| **Front.** Window, joystick, logo, eyes and perimeter points. | **Lid**, seen from the back: screws, NFC mark above the PN532, lettering, stops. |
| <img src="../images/case-section.svg" alt="Section of the Mantide case at the centre" width="200"> | <img src="../images/case-sides.svg" alt="Sides of the Mantide case, dimensioned" width="380"> |
| **Section** at the centre: the three layers. | **Sides.** ON/OFF and RJ45 on the left; SD, 2.4 GHz SMA and C5 USB-C on the right. |
| <img src="../images/case-bottom.svg" alt="Bottom of the Mantide case, dimensioned" width="260"> | <img src="../images/case-top.svg" alt="Top of the Mantide case, dimensioned" width="380"> |
| **Bottom.** S3 USB-C and shield charging. | **Top.** 433 and 868 MHz SMA, IR receiver and LED. |

### Perimeter, right half

| Point | X | Y | Fillet |
|-------|--:|--:|--------|
| P1 · bottom of the notch | 0 | 157.2 | R 2 (concave) |
| P2 · top | 21.9 | 165.9 | R 8 |
| P3 · corner of the head | 51.8 | 160.9 | R 8 |
| P4 · shoulder | 51.8 | 137.6 | R 8 |
| P5 · start of the body | 40.7 | 118.7 | R 2 (concave) |
| P6 · end of the body | 40.7 | 40.3 | R 8 |
| P7 · bottom corner | 30.1 | 0 | R 8 |

Mirror it on the axis for the left half.

### Openings and graphics

| What | Where | Size |
|------|-------|------|
| Display window | front, X 0 · Y 76.2 | 46 × 60.3 |
| Joystick | front, X 0 · Y 20.7 | Ø14 (try it with your lever) |
| Mantis logo | front, X 0 · Y 37.5 | 11.2 × 11.1, 0.6 inlay |
| Eyes | front, X ±35.4 · Y 147.1 | Ø12 + 0.6 seat for the printed eyes |
| SD slot | right side, Y 77.3 · D 9.7 | 26 × 3.4 with an R 8 finger recess |
| 2.4 GHz SMA | right side, Y 117 · D 41.5 | Ø6.6 |
| C5 USB-C | right side, Y 111.1 · D 34.9 | 9.6 × 3.8, recess 12.5 × 7, 2 deep |
| ON/OFF KCD11 | left side, Y 62 · D 16.5 | 8.5 × 13 hole, outer seat 11.2 × 15.8, 1 deep |
| RJ45 | left side of the head, Y 147.4 · D 25.8 | 16.6 × 14.1 |
| 433 · 868 MHz SMA | top, X ∓34.4 · D 6.8 | Ø6.6, square to the edge |
| IR RX · IR TX | top, X ∓43 · D 7 | VS1838B 6 × 5 · LED Ø5.1, flush |
| S3 USB-C | bottom, X 10 · D 15.5 | 9.6 × 3.8, recess 12.5 × 7 |
| Shield charging | bottom, X −15 · D 29.3 | 12 × 7, provisional: measure the socket |
| NFC mark | lid, X 0 · Y 135 | Ø32 circle, 0.6 inlay |
| Lid screws | (−36; 127) (36; 127) (−29; 26) (29; 26) | M3 in heat-set inserts |

### Printed seats and fixings

| No. | Seat | X | Y | Footprint | D | From |
|----:|------|--:|--:|-----------|---|------|
| 1 | Display post M3 | −22 | 41 | 6 × 6 | 2.5–6.5 | front |
| 1 | Display post M3 | −22 | 117.1 | 6 × 6 | 2.5–6.5 | front |
| 1 | Display post M3 | 22 | 41 | 6 × 6 | 2.5–6.5 | front |
| 1 | Display post M3 | 22 | 117.1 | 6 × 6 | 2.5–6.5 | front |
| 2 | Joystick post M2 | −17.5 | 11.2 | 4 × 4 | 2.5–8 | front |
| 2 | Joystick post M2 | −17.5 | 30.2 | 4 × 4 | 2.5–8 | front |
| 2 | Joystick post M2 | 17.5 | 11.2 | 4 × 4 | 2.5–8 | front |
| 2 | Joystick post M2 | 17.5 | 30.2 | 4 × 4 | 2.5–8 | front |
| 3 | S3 perfboard post M2.5 | −28.3 | 49.5 | 5 × 5 | 2.5–19.1 | front |
| 3 | S3 perfboard post M2.5 | 28.3 | 49.5 | 5 × 5 | 2.5–19.1 | front |
| 3 | S3 perfboard post M2.5 | −27.8 | 23.5 | 5 × 5 | 2.5–19.1 | front |
| 4 | Shield rest (lower) M3, 8 high | −23.6 | 9 | 13.2 × 8 | 18–26 | wall |
| 4 | Shield rest (upper) M3: screw block | −21 | 98.9 | 8 × 6.7 | 21–26 | wall |
| 4 | Shield rest (upper): arm to the wall | −31.6 | 99.5 | 13.2 × 8 | 23.5–26 | wall |
| 4 | Shield rest (lower) M3, 8 high | 23.6 | 9 | 13.2 × 8 | 18–26 | wall |
| 4 | Shield rest (upper) M3: screw block | 21 | 98.9 | 8 × 6.7 | 21–26 | wall |
| 4 | Shield rest (upper): arm to the wall | 31.6 | 99.5 | 13.2 × 8 | 23.5–26 | wall |
| 5 | C5 perfboard post M2.5 | −31.5 | 108 | 5 × 5 | 2.5–19.1 | front |
| 5 | C5 perfboard post M2.5 | −31.5 | 127 | 5 × 5 | 2.5–19.1 | front |
| 5 | C5 perfboard post M2.5 | 31.5 | 108 | 5 × 5 | 2.5–19.1 | front |
| 5 | C5 perfboard post M2.5 | 31.5 | 127 | 5 × 5 | 2.5–19.1 | front |
| 6 | CC1101 comb seat | −36.2 | 64 | 4 × 28 | 28–43 | wall |
| 7 | nRF24 comb seat | 36.2 | 66.5 | 4 × 41 | 28–43 | wall |
| 15 | CC1101 stop (on the lid) | −30.6 | 64 | 6.2 × 12 | 43.8–47.5 | lid |
| 15 | nRF24 stop (on the lid) | 30.6 | 66.5 | 6.2 × 17 | 43.8–47.5 | lid |
| 8 | W5500 ledge | −44 | 138.3 | 7.5 × 1.4 | 11.8–39.8 | wall |
| 9 | IR perfboard guide | 43.8 | 137.7 | 9 × 1.7 | 3–11 | wall |
| 9 | IR perfboard guide | −43.8 | 137.7 | 9 × 1.7 | 3–11 | wall |
| 10 | GPS post M2 | −15 | 127.3 | 4 × 4 | 2.5–7 | front |
| 10 | GPS post M2 | −15 | 147.3 | 4 × 4 | 2.5–7 | front |
| 10 | GPS post M2 | 15 | 127.3 | 4 × 4 | 2.5–7 | front |
| 10 | GPS post M2 | 15 | 147.3 | 4 × 4 | 2.5–7 | front |
| 8 | W5500 rib (front rest, gap on the left for the 433 coax) | −24.7 | 138.2 | 9.5 × 1.6 | 2.5–14 | front |
| 11 | LoRa post M2 | 21.5 | 134.5 | 4 × 4 | 2.5–11.8 | front |
| 11 | LoRa post M2 | 21.5 | 150.5 | 4 × 4 | 2.5–11.8 | front |
| 12 | RTC cradle (guide on the side of the head) | 46.9 | 146.3 | 2.8 × 17.5 | 25–40.4 | wall |
| 15 | RTC stop (on the lid) | 33 | 144 | 14 × 8 | 40.5–47.5 | lid |
| 13 | Tie bridge: 433 coax (left wall) | −36.9 | 116 | 2.7 × 4 | 28–32 | wall |
| 13 | Tie bridge: 433 coax (left wall, lower) | −36.9 | 91 | 2.7 × 4 | 28–32 | wall |
| 13 | Tie bridge: nRF24 lead (right wall) | 36.9 | 72 | 2.7 × 4 | 20.5–24.5 | wall |
| 13 | Tie bridge: S3 USB-C extension (bottom) | 26.5 | 6.5 | 4 × 4 | 12–16 | wall |
| 14 | Lid screw post M3 | −36.7 | 127 | 8.5 × 7 | 37.5–47.5 | wall |
| 14 | Lid screw post M3 | 36.8 | 127 | 8.5 × 7 | 37.5–47.5 | wall |
| 14 | Lid screw post M3 | −29.7 | 26 | 8.5 × 7 | 37.5–47.5 | wall |
| 14 | Lid screw post M3 | 29.8 | 26 | 8.5 × 7 | 37.5–47.5 | wall |

X and Y at the centre of the seat, seen from the front. Footprint in X × Y. *From* says whether the
seat rises from the front, from the wall or from the lid.

## In Fusion

The Fusion package — 3 DXF (perimeter, front with posts and logo, lid with the NFC mark), the logo and
the NFC mark as SVG at size, and STL test pieces for the switch and the screws plus the two eyes —
comes with the case model; it is not stored in this repository.

1. Sketch the perimeter from P1 to P7 and Mirror it on the axis, or use the DXF `mantide-perimetro`.
2. Extrude 50, Chamfer 3 on the two edges, Shell 2.5 inwards, Split Body at 47.5 from the front face:
   shell and 2.5 lid.
3. On the front: window, joystick hole, eyes and logo box from the DXF `mantide-fronte`. For the real
   logo, Insert SVG of `mantide-logo.svg` into the box and Emboss 0.6 for the inlay.
4. The posts that rise from the front are circles in the same DXF (layer `TORRETTE_INTERNE`): Extrude
   from the inner face up to the D in the table, then the pilot holes.
5. Supports from the walls (rests, combs, ledge, guides, cradle, bridges, lid posts): sketch on the
   plane at their D, draw the rectangle from the table, Extrude until it meets the wall. The
   [shell drawing](#the-475-shell-and-its-supports) shows them all.
6. Holes in the sides, the head, the top and the bottom from the openings table; SMA and IR square to
   the edge, which is tilted 9.5°.
7. Lid: M3 holes, NFC mark (DXF `mantide-coperchio`, drawn seen from the back, or `mantide-nfc.svg`),
   lettering, 2 pins for the PN532 and the stops for CC1101, nRF24 and RTC.

## Measure before printing

- **ESP32-S3 Nano:** the model uses the Arduino Nano format, 45 × 18 mm. Check yours and where its
  USB-C falls.
- **Shield V8:** length, width, height with the cells and position of the 4 holes. Sellers give
  100 × 46.5–50 × 20–21 mm; the model uses 100 × 50 × 21 with the holes at about X ±20.5, Y 9 and
  99.5. Drill the rests where yours fall. Measure the charging socket on the bottom too.
- **Joystick:** height of the lever above the PCB, cap diameter, position of the holes. Posts and the
  Ø14 hole are provisional.
- **SD card:** how far it sticks out with the card inserted. From the drawing and the photo about
  15–17 mm, i.e. flush with the side; if it sticks out 26 mm it stays 11 mm outside, which is fine too.
- **W5500, LoRa, GPS, RTC, PN532:** position of the holes, to transfer them to posts, ledge and pins.
- **Test pieces:** print first the KCD11 one and the screw one (12 posts: for M2, holes Ø1.6 · 1.7 ·
  1.8; for M2.5, Ø2.0 · 2.1 · 2.2; for M3, Ø2.5 · 2.6 · 2.7; for the M3 inserts, Ø3.9 · 4.0 · 4.1, from
  left to right) and pick the holes that hold best.

## Firmware

The display sits in the case as in the prototype: J4 and the SD at the bottom, the SD coming out on
the right. `setRotation(0)` stays as it is and the touch calibration stays valid. The only difference
is the ribbon on the display signals: see [the 30-wire ribbon](#the-30-wire-ribbon).

Module measurements come from the official drawings or from the parts on hand; those marked *to be
measured* must be checked with a caliper before printing.
