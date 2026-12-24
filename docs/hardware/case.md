# Case 3D: the Mantide

The 3D-printed enclosure of Mantis, in the **Mantide "Shield"** shape: a faceted graphite body with a
narrow waist, 45° shoulders, lime flanks with diagonal slits that frame a recessed grey channel with the ports, two
faceted mantis eyes and a small handle on top. Every module sits on its real mounting holes, or in a
cradle where the board has none; the lid carries the battery and comes off with six screws. The
wiring it holds is in the [wiring map](wiring.md), the complete list of the parts in
[Build your own](../build-your-own.md).

| | |
|---|---|
| Size | 91.6 × 167 × 38 mm without antennas (body 88 mm wide, lime flanks 1.8 mm proud); the handle adds 8.5 mm on top |
| Battery | shield with 2 × 18650 cells on the lid, cells towards the inside; momentary 8 × 8 mm power button on the left side, wired to K1 of the shield |
| Print | Bambu Lab A1 mini (180 mm); every part prints flat, without supports |
| Materials | graphite body, lime flanks as separate glued parts, lime 0.6 mm inlays for frames, logo and names |

<img src="../images/case-outside.png" alt="Mantide case: front three-quarter view, back, left side with RJ45, power button and USB-C, right side with SD slot and USB-C" width="760">

*Front, back, left side and right side, captured from the Fusion model with the modules inside.*

[Parts](#parts-to-print) · [Where things are](#where-everything-goes) · [Fixings](#how-each-module-is-held) ·
[Screws](#screws) · [Openings](#openings-and-labels) · [Assembly](#assembly) · [Printing](#printing) ·
[Fusion](#in-fusion) · [Checks](#checks-done-on-the-model) · [Limits](#known-limits) · [License](#license)

## Parts to print

| Part (component in Fusion) | File | Volume | What it is |
|----------------------------|------|-------:|------------|
| `Guscio` | `FrontShell` | 46.0 cm³ | front shell: 2.5 mm front panel, 2 mm walls, posts, every opening |
| `Coperchio` | `BackCover` | 32.8 cm³ | lid: 2 mm floor and the whole back bevel, posts for the boards it carries |
| `Telaio` | `Chassis` | 6.0 cm³ | carrier plate behind the display, 1.5 mm, on four shell posts |
| `Fianco_lime_sinistro`, `Fianco_lime_destro` | `LeftSide`, `RightSide` | 10.5 · 10.7 cm³ | lime flanks (left and right, looking at the screen), 2.6 mm thick, glued into 0.8 mm deep seats of the shell |
| `Tappo_lime_RJ45` | `CorkRj45` | 0.2 cm³ | lime cap, 16.3 × 4.05 × 2.45 mm, glued in its seat on the lid tab above the RJ45. Glue it to the lid only: it sits 0.15 mm from the two ends of the left flank, which belongs to the shell |
| `Maniglia` | `Handle` | 1.5 cm³ | handle, an accessory fixed with two screws on the top wall |
| `Mantide-occhio-L`, `-R` | `Eye-L`, `Eye-R` | 1.2 · 1.1 cm³ | the two eyes, pushed in from the inside and glued |
| `Inserti_fronte`, `Inserti_retro` | `FrontInserts`, `BackInserts` | 0.5 · 0.8 cm³ | 0.6 mm inlays (screen frame, joystick ring with four arrows, eyebrow arcs, GPS circle and name between the eyes, logo, MANTIS, NFC mark): in the slicer load them as parts of the shell and of the lid and give them the lime filament |

## Where everything goes

<img src="../images/case-inside.png" alt="Inside of the Mantide case: empty shell, shell with its modules, empty lid, lid with its modules" width="760">

*Empty shell and shell with its modules; empty lid and lid with its modules.*

| Area | What |
|------|------|
| Front | display flush with the front face, logo and joystick below it, GPS with its patch antenna between the eyes |
| Behind the display | carrier plate with the ESP32-C5 and the LoRa board; nRF24 and Sub-GHz radios side by side in the head |
| Lid | battery shield, PN532 above it under the NFC mark, RTC on the right, W5500 across the head, ESP32-S3 Nano in a cradle, power-switch cage |
| Left side (looking at the screen) | RJ45, power button, S3 USB-C; charging USB-C lower down |
| Right side | C5 USB-C and the SD slot of the display |
| Top | two SMA of the radio boards, two pigtail sockets for LoRa and Wi-Fi one behind the other, handle in front of them |
| Shoulders | IR LED on the left one, IR receiver on the right one |

With the lid off you reach the two 18650 cells and the coin cell of the RTC: both face the inside of
the lid.

## How each module is held

| Module | Fixing | On |
|--------|--------|----|
| **Display 2.8"** | 4 posts on its 4 holes; the panel sits in the window, flush with the front | shell |
| **Joystick** | 4 posts on its 4 holes; a channel in the wall takes its right-angle pins | shell |
| **GPS** | 4 posts on its 4 holes; the patch antenna is boxed in by two bars and two stops | shell |
| **Sub-GHz (E07-M1101D)** | one screw in a bracket on the top wall, a peg of the lid in the second hole, a cradle with a lip at the lower end, SMA through the wall | shell · plate · lid |
| **nRF24** (no holes) | rest and side fence under its upper end, cradle with a lip at the lower end, SMA through the wall, a finger of the lid holds it down | shell · plate · lid |
| **ESP32-C5** | 4 posts on its 4 holes (50 × 21.8) | plate |
| **LoRa Core126X** (no holes) | flat on the plate between three fences, glued | plate |
| **Battery shield** | 4 posts on its 4 corner holes | lid |
| **PN532** | 2 posts on its 2 holes and 2 rests on the opposite corners | lid |
| **RTC DS3231** | 3 posts on its 3 holes | lid |
| **W5500** | 2 posts on the 2 free holes beside the RJ45 (22.6 apart); a 5 × 3 mm pin of the plate, braced by the nRF24 cradle wall, supports the far end | lid · plate |
| **ESP32-S3 Nano** (no holes) | cradle with side fences, lips over the edges and two end stops; it slides in from the battery side and is glued on the frame | lid |
| **Power button** | cage 8.8 × 8.8 open at the back, 2 mm plate and Ø8.6 / Ø6 guide; the body front is 10 mm behind the outer surface, so the button stays flush | lid |
| **IR LED · IR receiver** | glued in a Ø5.2 hole with a Ø7.2 collar and in a 7.0 × 7.8 hole with a frame | shell |

Every post that takes a screw has a reinforced base: two wings about two thirds of its height, or a
tie to the wall it stands next to.

## Screws

Self-tapping screws in pilot holes: Ø2.2 for M2.5, Ø1.7 for M2. Lengths are taken from the depth of
the holes in the model; check them on a test piece.

| Where | Screws |
|-------|--------|
| Display · joystick · carrier plate | 4 + 4 + 4 × M2.5 × 5 |
| GPS · Sub-GHz bracket | 4 + 1 × M2.5 × 6 |
| Battery shield · W5500 | 4 + 2 × M2.5 × 6 |
| PN532 | 2 × M2.5 × 4 |
| ESP32-C5 | 4 × M2 × 4, head no wider than 3.6 mm (two holes are next to the shield can) |
| RTC | 3 × M2 × 6 |
| Handle | 2 × M2.5 × 8, from the top |
| Lid | 4 × M2.5 × 10 countersunk at the shoulders and above the waist, 2 × M2 × 8 at the bottom |

Three lengths are upper limits, not suggestions:

- **Carrier plate, 5 mm.** The plate is held by four screws through its Ø2.8 holes at X ±38.5
  (Y 25.5 and 38.0 on the right, Y 0 and 38.5 on the left) into Ø5.5 shell posts tied to the side
  walls. The posts stand on the front bevel, so the lower end of their pilot holes opens into the seat
  of the lime flank, which fills it up to Z 4.6. A 5 mm screw ends at Z 5.4 with 3.5 mm of thread in
  the full post; a 6 mm one reaches the flank.
- **PN532, 4 mm.** Its pilot holes are 2.4 mm deep, the lid floor is right behind them.
- **RTC, 6 mm.** The two holes next to the lid edge stop at Z 34.9, under the back bevel.

## Openings and labels

Positions are in the frame of the Fusion model: origin at the centre of the display, **X** across the
width (positive towards the left side, looking at the screen), **Y** upwards, **Z** from the front
(outer front face at −0.9) to the back (37.1).

| What | Where | Size | Label |
|------|-------|------|-------|
| Display window | front | 50.5 × 70.8 | frame inlay |
| Joystick | front, Y −70.5 | Ø11.4 with a countersink | ring with four arrows |
| Eyes | front, X ±19.25 · Y 57.25 | 18 × 14.5, flange 3 wide and 1.4 thick | — |
| S3 USB-C | left side, Y 7.75 · Z 16.45 | 9.4 × 3.6 slot in a 13.2 × 7.8 recess | `S3` |
| Power button | left side, Y 25.7 · Z 19.0 | Ø6 | `PWR` |
| RJ45 | left side, Y 34.0–50.6, from Z 13.5 to the lid | 16.6 wide, closed by a tab of the lid | `LAN` |
| Charging USB-C | lower left side, Y −73.3 · Z 30.75 | 9.4 × 3.6 slot at the bottom of a 13.2 × 7.8 pocket | `USB 5V` |
| C5 USB-C | right side, Y 16.4 · Z 14.3 | 9.4 × 3.6 slot in a 13.2 × 7.8 recess | `C5` |
| SD card | right side, Y −16.9 to 9.7 · Z 5.5–8.5 | 26.6 × 3 slot with a recess for the nail | `SD` |
| nRF24 SMA · Sub-GHz SMA | top, X −14.8 and +14.8 · Z 23.1 | Ø7.2 | `NRF` · `SUB` |
| LoRa · Wi-Fi sockets | top centre, Z 17.9 and 28.4 | Ø6.6 with an 8.2 hexagonal pocket inside | `LORA` · `WIFI` |
| IR LED · IR receiver | left and right shoulder, Z 26.5 | Ø5.2 · 7.0 × 7.8 | `IR TX` · `IR RX` |
| Lid screws | X ±29 · Y 61, X ±31.5 · Y −22.5, X ±20 · Y −88.6 | M2.5, M2.5, M2 | — |
| Handle screws | top, X ±21 · Z 13.8 | M2.5 | — |

The C5's opening is for its left USB-C (looking at the two ports from the front), "USB", the chip's
own: with the case closed the firmware installs there from the browser with a cable
([install](../install.md)). The right one, "UART" (CH343), carries the console for development and
stays closed. Labels are engraved 0.6 mm.

<img src="../images/case-head.png" alt="Head of the Mantide case: handle, antenna sockets, eyes, IR hole on the shoulder" width="560">

*The head: handle with its two feet, antenna sockets behind it, eyes with their eyebrow arcs, the GPS circle and the IR hole on the shoulder.*

## Assembly

1. **Shell.** Glue the two lime flanks into their seats. Push the eyes in from the inside (L and R
   are marked) and glue the flanges.
2. **Front.** Display on its 4 posts, joystick on its 4 posts, then the GPS antenna between its
   guides and the GPS board on its 4 posts.
3. **Plate.** Screw the C5 on the plate and glue the LoRa board in its seat, then screw the plate on
   the four shell posts.
4. **Radios.** nRF24: SMA through the top hole, lower end pressed into the cradle. Sub-GHz: SMA
   through its hole, screw on the bracket, lower end into the cradle. Fit the two pigtail sockets and
   glue the IR LED and the IR receiver in their holes.
5. **Lid.** Battery shield on its 4 posts, PN532, RTC, W5500. Slide the S3 into its cradle from the
   battery side until it meets the stops and glue it. Push the power button, with its two
   wires for K1 already soldered, into its cage from the back.
6. **Close.** Six screws. Push the cap onto the button from outside, glue the lime cap on the
   tab above the RJ45, fix the handle with its two screws.

Cable routing is not modelled: leave enough slack between the boards on the lid and those in the
shell to lay the lid aside.

## Printing

- **Settings of the reference print:** PLA, 0.4 mm nozzle, 0.2 mm layers, 3 walls, 20 % gyroid infill,
  automatic brim, no supports.
- **Shell:** front face down. **Lid:** back face down. **Plate:** flat. **Handle:** front face down.
- **Lime flanks:** front edge down, like the shell. The rail behind the channel bridges about 43 mm:
  it prints without supports but may sag slightly on its inner edge.
- **Inlays:** 0.6 mm is three layers at 0.2: the colour changes stay in the first layers of shell and
  lid.
- Print the plate and the handle first: they are small. The plate tells you whether the Ø1.7 pilot
  holes (M2, with the C5 on its four posts) and the Ø2.8 clearance holes suit your printer and screws.
- The first Ø2.2 pilot holes (M2.5) are in the shell. To try them before the full print, load the
  shell alone in one colour, cut it 11 mm above the bed and print the lower part: it holds the
  display window and its posts, the joystick, GPS and plate posts, the eye seats and the SD slot.

## In Fusion

The model is the component `Mantide` of the Fusion document `Mantis_V1.0`; it is not stored in this
repository. Every printable part is a component of its own inside `Mantide`, with the names of the
[parts table](#parts-to-print): export them one by one. It is built in the timeline from named sketches and user parameters, so a detail is
changed by editing its sketch, not by redrawing the body.

| To change | Sketches | Parameters |
|-----------|----------|------------|
| Body outline, thicknesses | `Profilo_fronte`, `Profilo_max`, `Profilo_retro`, `Cavita_*` | `z_fronte`, `sp_frontale`, `z_unione`, `z_retro`, `sp_coperchio` |
| Posts of a module | `Schermo_colonnine`, `Joystick_colonnine`, `GPS_colonnine` (right pair and antenna stops), `GPS_colonnine_sinistre` (left pair), `Telaio_colonnine`, `Batteria_colonnine`, `NFC_colonnine`, `RTC_colonnine`, `RTC_fori_tappi` (end of the two edge holes), `W5500_colonnine`, `C5_colonnine` and their `*_rinforzi` | `d_guida_M25`, `d_guida_M2`, `lcd_appoggio` |
| Radios | `NRF24_appoggio`, `NRF24_culla`, `SubGHz_mensola`, `SubGHz_culla`, `Antenne_fori` | `d_sma`, `d_pigtail` |
| Ports | `USB_S3`, `USB_C5`, `USB_carica`, `RJ45`, `SD`, `Tasto_power`, `Tasto_gabbia` | `usb_l`, `usb_h`, `usb_inc_l`, `usb_inc_h`, `tasto_d`, `tasto_guida`, `tasto_sede`, `tasto_filo` |
| IR | `IR_TX`, `IR_RX` | `ir_tx_d`, `ir_tx_collare`, `ir_rx_l`, `ir_rx_h` |
| Lime flanks and channel | `Fianco_profilo`, `Fianco_sede`, `Fianco_solco`, `Canale_rilievo` | `sp_lime`, `sede_lime`, `gioco_lime`, `rilievo_canale` |
| Lid joint and screws | `Linguetta`, `Viti_coperchio_fori`, `Viti_coperchio_passanti` | `linguetta_h`, `d_pass_M25`, `d_pass_M2` |
| Plate, handle | `Telaio_piastra`, `W5500_appoggio`, `Maniglia_profilo`, `Maniglia_piedi`, `Maniglia_fori`, `Maniglia_fori_guscio`, `Maniglia_vite_sx_rinforzo` | `telaio_z`, `telaio_sp`, `w5500_perno_x`, `w5500_perno_y`, `w5500_perno_l`, `w5500_perno_p`, `maniglia_h`, `maniglia_sp`, `maniglia_prof`, `maniglia_vite_x` |
| Inlays and labels | `Fronte_*`, `Retro_*`, `Sigle_*` | `inc_scritte` |

The eyes are the only imported solids (a faceted dome is not practical to sketch).

## Checks done on the model

All of them were run in Fusion on the finished bodies, with the modules in place.

| Check | Result |
|-------|--------|
| Exact intersection of every module solid with every case part (1890 boolean tests) | 0 |
| Interference between the case parts (119 boolean tests) | 0 |
| Pilot holes of the case against the real holes of the boards, positions read from the modules | 28 of 28 coaxial, largest offset 0.001 mm |
| Each of the 40 pilot holes: a screw as long as the hole against every other part and module, and the 0.6 mm of wall around the hole | 36 clear with a full wall; the 4 plate holes end in the lime flank seat (see [Screws](#screws)) |
| Lid moved back from 1 to 30 mm with the boards it carries, against shell, plate, flanks and their boards | 0 collisions in 1431 boolean tests |

The pilot-hole check was added last and found two faults, both corrected in the model: the two left
GPS posts were half profiles without a usable hole, and two RTC pilot holes broke through the back
bevel of the lid. The lid-path check dates from before these corrections, which only add material
under the GPS board and inside those two holes.

## Known limits

- Clearances are 0.2–0.3 mm on the model: on a printer that runs wide, some seats may need a light
  sanding.
- The two centre antenna sockets are 10.5 mm apart: antenna bases wider than 10 mm touch.
- The SD card stays about 6 mm below the surface: it comes out with a nail in the recess.
- The NFC board is 0.3 mm off the centre line, to give the RTC room from the wall.
- The three lowest joystick pins end 0.8–1.5 mm under the lime flank: they are covered, not reachable.
- The four pilot holes of the plate posts are open at the bottom until the lime flanks are glued in:
  glue the flanks before screwing the plate, and keep glue out of those four openings.
- The button is flush with a cap that covers the 10 mm from its body to the surface: for a different
  one change `tasto_filo`.

## Firmware

The display sits with the SD slot on the right side: `setRotation(0)`, as in the firmware.

## License

The 3D files of the case (STL, 3MF and the Fusion model) are released under the
[Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International](https://creativecommons.org/licenses/by-nc-sa/4.0/)
license (**CC BY-NC-SA 4.0**), separate from the GPL-3.0 of the firmware:

- **you may** print the case, change it and share it, also changed;
- **you must** name SmartiLab as the author, link the license, say what you changed, and share your
  version under the same license;
- **you may not** use it commercially: no sale of the files, of the prints, or of devices in this case.

Copyright © 2026 [SmartiLab](https://smartilab.it). For a commercial license, write to SmartiLab
through [smartilab.it](https://smartilab.it/contacts/).
