[Home](../../README.md) · [Documentation](../README.md)

# Case 3D

The 3D-printed case of Mantis: a front shell, a back cover closed by six screws, an inner chassis
behind the display, two coloured side panels and a small handle on top. Everything to print is in one
file, **`Mantis.3mf`**, to download from
[MakerWorld](https://makerworld.com/en/models/3942326-mantis-esp32-security-multitool) or
[Printables](https://www.printables.com/model/1983664-mantis-esp32-security-multitool-dual-band-wi-fi-lo).
The wiring is in the [wiring map](wiring.md), the complete list of the parts in
[Build your own](../build-your-own.md).

<img src="../images/case-front.jpg" alt="Mantis seen from the front, with every module and port named" width="760">

<img src="../images/case-sides.jpg" alt="The two sides: Ethernet, ON/OFF button, USB-C of the ESP32-S3 and charging port on the left; USB-C of the ESP32-C5 and microSD slot on the right" width="376"> <img src="../images/case-back.jpg" alt="The back: NFC reader, antennas and the six cover screws" width="376">

| | |
|---|---|
| Size | 91.6 × 170.5 × 44 mm without antennas; 177 mm tall with the handle |
| Printer | bed of at least 180 × 180 mm (reference print: Bambu Lab A1 mini) |
| Material | PLA in two colours: at most 120 g for the body, 32 g for the accents and 3 g for the eyes, plus the purge at the colour changes; glue for plastic |

[Printing](#printing) · [Screws](#screws) · [Assembly](#assembly) · [License](#license)

## Printing

`Mantis.3mf` is a Bambu Studio project: every part is already oriented, on its plate, with its
filament.

| | |
|---|---|
| Settings | 0.4 mm nozzle, 0.2 mm layers, 3 walls, 20 % gyroid infill, automatic brim |
| Supports | tree (auto), slim style, on build plate only, critical regions only; needed mostly by the side panels |
| Body colour | `FrontShell`, `BackCover`, `Chassis`, `S3Clamp`, `RadioClip` (two pieces) |
| Accent colour | `LeftSide`, `RightSide`, `CorkRj45`, and the inlays `FrontInserts` and `BackInserts` |
| Any colour | `Handle`, `Eye-L`, `Eye-R` |
| Orientation | shell with the front face down, cover with the back face down, side panels with the back edge down, the other parts flat |

- The inlays (frames, logos, marks) are 0.6 mm thick and are loaded as parts of the shell and of the
  cover: the colour changes stay in the first three layers.
- Print `Chassis` first. It is small and has both kinds of pilot holes, Ø1.7 for M2 and Ø2.2 for
  M2.5: it tells you whether they suit your printer and your screws.
- Clearances are 0.2–0.3 mm: on a printer that runs wide, some seats may need a light sanding.

## Screws

Self-tapping screws in printed pilot holes, forty-three in all.

| Where | Screws |
|-------|--------|
| Display · joystick · chassis | 4 + 4 + 4 × M2.5 × 5 |
| GPS · battery shield | 4 + 4 × M2.5 × 6 |
| W5500 · Sub-GHz · nRF24 clips · S3 clamp | 2 + 1 + 2 + 1 × M2.5 × 6 |
| PN532 | 2 × M2.5 × 4 |
| ESP32-C5 | 4 × M2 × 4, head no wider than 3.6 mm |
| RTC | 3 × M2 × 6 |
| Handle | 2 × M2.5 × 8 |
| Cover | 4 × M2.5 × 10 countersunk, 2 × M2 × 8 at the bottom |

Three lengths are upper limits, because their holes are short: 5 mm for the chassis, 4 mm for the
PN532, 6 mm for the RTC.

## Assembly

<img src="../images/case-inside.png" alt="Inside of the case: shell with its modules and the chassis, cover with its modules" width="760">

*Left: the shell with display, joystick, GPS, the two radio boards and the chassis that carries the
ESP32-C5 and the LoRa board. Right: the cover with battery shield, PN532, RTC, W5500 and ESP32-S3.*

Mount the two ESP32 boards without pin headers and solder the wires directly on the boards and on the
pins of the modules: the case has room for soldered wires, not for Dupont connectors.

1. **Shell.** Glue the two side panels into their seats, before the chassis: its four posts open into
   those seats, so keep the glue out of the holes. Push the eyes in from the inside and glue them.
2. **Front.** Display on its four posts, joystick on its four posts, GPS antenna between its guides
   and GPS board on its four posts.
3. **Chassis.** Screw the ESP32-C5 on the chassis and glue the LoRa board in its seat, then screw the
   chassis on the four shell posts. Drop the power button, with its two wires soldered, into its guide.
4. **Radios.** Both boards go in tilted, the lower end raised about 10°: push the SMA through its
   hole in the top wall, then lay the board down. Fix the nRF24 with the two clips, one screw each,
   and the Sub-GHz with one screw in its bracket. Fit the two pigtail sockets, LoRa in front and Wi-Fi
   behind, and glue the IR LED and the IR receiver in their holes on the shoulders.
5. **Cover.** Battery shield, PN532, RTC and W5500 on their posts. Lay the ESP32-S3 in its cradle,
   hook the clamp into the slot beside the board and fix it with its screw.
6. **Check before closing.** With the antennas on and the cover laid aside, turn the device on and open
   **System → Diagnostics**: every module you fitted must read UP, on the S3 tab and on the C5 tab
   ([what each row checks](../tools/sysinfo.md#diagnostics-screen)).
7. **Close.** Six screws. Push the cap onto the power button from outside, glue the cork on the cover
   tab above the RJ45 (on the cover only, not on the side panel) and fix the handle with its two
   screws.

Leave enough wire between the cover and the shell to lay the cover aside.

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
