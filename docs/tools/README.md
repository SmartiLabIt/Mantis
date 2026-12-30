[Home](../../README.md) · [Documentation](../README.md)

# Tools

Each function of Mantis is a tool. The console command `tools` lists them on the running board,
with their state: *ready*, or *not on this board* when a part they need is missing.

| Tool | Group | Needs | Commands | Page |
|------|-------|-------|----------|------|
| `wifiscan` | Wi-Fi | Wi-Fi | `wifi` | [wifiscan.md](wifiscan.md) |
| `stations` | Wi-Fi | Wi-Fi | `stations` | [stations.md](stations.md) |
| `locate` | Wi-Fi | Wi-Fi | `locate` | [locate.md](locate.md) |
| `signal` | Wi-Fi | Wi-Fi | `signal` | [signal.md](signal.md) |
| `probes` | Wi-Fi | Wi-Fi | `probes` | [probes.md](probes.md) |
| `loopmax` | Wi-Fi | Wi-Fi (LAN search joins a network) | `loopmax` | [loopmax.md](loopmax.md) |
| `wps` | Wi-Fi | Wi-Fi | `wps` | [wps.md](wps.md) |
| `channels` | Wi-Fi | Wi-Fi | `channels` | [channels.md](channels.md) |
| `hidden` | Wi-Fi | Wi-Fi | `hidden` | [hidden.md](hidden.md) |
| `netscan` | Wi-Fi | Wi-Fi (joins a network) | `netscan` | [netscan.md](netscan.md) |
| `wardrive` | Wi-Fi | Wi-Fi + GPS + SD card | `wardrive` | [wardrive.md](wardrive.md) |
| `ethernet` | Wired | W5500 Ethernet (SPI) | `eth` | [ethernet.md](ethernet.md) |
| `ethhosts` | Wired | W5500 Ethernet (SPI) | `ethhosts` | [ethhosts.md](ethhosts.md) |
| `lldp` | Wired | W5500 Ethernet (SPI) | `lldp` | [lldp.md](lldp.md) |
| `services` | Wired | W5500 Ethernet (SPI) | `services` | [services.md](services.md) |
| `ethscan` | Wired | W5500 Ethernet (SPI) | `ethscan` | [ethscan.md](ethscan.md) |
| `arpmitm` | Wired | W5500 Ethernet (**transmits**) | `mitm` | [arpmitm.md](arpmitm.md) |
| `arpwatch` | Wired | W5500 Ethernet (SPI) | `arpwatch` | [arpwatch.md](arpwatch.md) |
| `blescan` | Bluetooth | Bluetooth LE | `ble` | [blescan.md](blescan.md) |
| `beacon` | Bluetooth | Bluetooth LE | `beacon` | [beacon.md](beacon.md) |
| `gatt` | Bluetooth | Bluetooth LE (**connects**) | `gatt` | [gatt.md](gatt.md) |
| `tracker` | Defense | Bluetooth LE | `tracker` | [tracker.md](tracker.md) |
| `btlocate` | Defense | Bluetooth LE | `btlocate` | [btlocate.md](btlocate.md) |
| `flipper` | Defense | Bluetooth LE | `flipper` | [flipper.md](flipper.md) |
| `blespam` | Defense | Bluetooth LE | `blespam` | [blespam.md](blespam.md) |
| `monitor` | Wi-Fi | Wi-Fi (capture: SD card) | `monitor`, `capture` | [monitor.md](monitor.md) |
| `honeypot` | Defense | Wi-Fi | `honeypot` | [honeypot.md](honeypot.md) |
| `eviltwin` | Defense | Wi-Fi | `eviltwin` | [eviltwin.md](eviltwin.md) |
| `pwnagotchi` | Defense | Wi-Fi | `pwnagotchi` | [pwnagotchi.md](pwnagotchi.md) |
| `deauth` | Attacks | Wi-Fi (**transmits**) | `deauth`, `handshake` | [deauth.md](deauth.md) |
| `eapol` | Attacks | Wi-Fi (save: SD card) | `eapol` | [eapol.md](eapol.md) |
| `gps` | Modules → GPS | GPS module (UART) | `gps` | [gps.md](gps.md) |
| `nrf24` | Modules → nRF24 | nRF24L01+ (SPI) | `nrf24` | [nrf24.md](nrf24.md) |
| `mousejack` | Modules → nRF24 | nRF24L01+ (**transmits**: inject) | `mousejack` | [mousejack.md](mousejack.md) |
| `nfc` | Modules → NFC | PN532 NFC (I2C) | `nfc` | [nfc.md](nfc.md) |
| `ir` | Modules → Infrared | IR receiver + 940 nm LED (**transmits**) | `ir` | [ir.md](ir.md) |
| Sub-GHz · Read / Replay | Modules → Sub-GHz | CC1101 (SPI, **transmits**) | `subghz` | [subghz.md](subghz.md#read--replay) |
| Sub-GHz · Frequency scan | Modules → Sub-GHz | CC1101 (SPI) | `subghz` | [subghz.md](subghz.md#frequency-scan) |
| Sub-GHz · Saved signals | Modules → Sub-GHz | CC1101 (SPI) + SD card | `subghz` | [subghz.md](subghz.md#saved-signals) |
| `lora` · Monitor | Modules → LoRa | SX1262 LoRa (SPI) | `lora` | [lora.md](lora.md#monitor) |
| `lora` · Sniffer | Modules → LoRa | SX1262 LoRa (SPI); SD card optional (recording) | `lora` | [lora.md](lora.md#sniffer) |
| `lorascan` · Scanner | Modules → LoRa | SX1262 LoRa (SPI) | `lorascan` | [lora.md](lora.md#scanner) |
| `loraband` · Waterfall | Modules → LoRa | SX1262 LoRa (SPI); SD card optional (recording) | `loraband` | [lora.md](lora.md#waterfall) |
| `loralog` · Logger | Modules → LoRa | SX1262 LoRa (SPI) + SD card, GPS optional | — | [lora.md](lora.md#logger) |
| `loramsg` · Messaging | Modules → LoRa | SX1262 LoRa (SPI, **transmits**); SD card optional (chat log) | `msg` | [lora.md](lora.md#messaging) |
| `lorarange` · Range test | Modules → LoRa | SX1262 LoRa (SPI, **transmits**); GPS and SD card optional | `range` | [lora.md](lora.md#range-test) |
| `lorabeacon` · Beacon | Modules → LoRa | SX1262 LoRa (SPI, **transmits**); GPS and SD card optional | `lorabeacon` | [lora.md](lora.md#beacon) |
| `meshtastic` · Meshtastic | Modules → LoRa | SX1262 LoRa (SPI, **transmits**); GPS optional (distance) | `mesh` | [lora.md](lora.md#meshtastic) |
| `meshcore` · MeshCore | Modules → LoRa | SX1262 LoRa (SPI, **transmits**); GPS optional (distance) | `meshcore` | [lora.md](lora.md#meshcore) |
| `reticulum` · Reticulum | Modules → LoRa | SX1262 LoRa (SPI; **transmits** as an RNode) | `reticulum` | [lora.md](lora.md#reticulum) |
| `storage` | Modules → Storage | SD card slot | `sd` | [storage.md](storage.md) |
| `webshare` | Utilities | SD card + Wi-Fi | `webshare` | [webshare.md](webshare.md) |
| `sysinfo` · System info, Diagnostics | System | Nothing | `info`, `board` | [sysinfo.md](sysinfo.md) |
| `update` · Updates | System | The C5 on the link, and a network with internet: the C5's Wi-Fi (2.4 or 5 GHz) or the cable on its Ethernet | `update` | [update.md](update.md) |
| `clock` | Modules → Clock | Nothing (a real-time clock keeps the time across restarts) | `time` | [clock.md](clock.md) |
| `power` | Modules → Battery | Battery input | `battery` | [power.md](power.md) |
| `i2c` | System | I2C bus | `i2c` | [i2c.md](i2c.md) |
| `qr` | Utilities | Nothing (needs a display to show) | `qr` | [qr.md](qr.md) |
| `totp` | Utilities | Nothing (uses the real-time clock) | `totp` | [totp.md](totp.md) |

On boards with a display, each tool can also have a screen in the menu: see [ui.md](../ui.md).

Most tools only **listen**. These **transmit**, for targeted, authorized testing of your own
equipment: `deauth` (Wi-Fi), `arpmitm` (wired), `mousejack` (nRF24 keystroke injection), the `nfc`
tool when it writes, clones or emulates a tag, `ir` when it replays a remote or runs the TV power-off
sweep, and `subghz` when it replays a remote. See [responsible use](../responsible-use.md).

The sub-GHz tool runs on the C5 and is driven from the S3's screen (Modules → Sub-GHz: Read / Replay,
Frequency scan, Saved signals); the C5 console commands remain for the bench.
