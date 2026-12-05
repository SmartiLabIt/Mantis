# Tools

Each function of Mantis is a tool. The console command `tools` lists them on the running board,
with their state: *ready*, or *not on this board* when a part they need is missing.

| Tool | Group | Needs | Commands | Page |
|------|-------|-------|----------|------|
| `sysinfo` | System | Nothing | `info`, `board` | [sysinfo.md](sysinfo.md) |
| `storage` | Storage | SD card slot | `sd` | [storage.md](storage.md) |

On boards with a display, each tool can also have a screen in the menu: see [ui.md](../ui.md).

Tools planned for the next steps: Wi-Fi scanner (2.4 and 5 GHz), Bluetooth LE scanner, packet
capture to SD card, detection of disconnection attacks, rogue access points and BLE trackers,
2.4 GHz spectrum view with the nRF24L01+. Each one gets its page here when it is published.
