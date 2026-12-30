[Home](../../README.md) · [Documentation](../README.md)

# stations - Wi-Fi device tracker

Lists the Wi-Fi **client devices** around (phones, laptops, smart devices), not the access points:
their signal, the network each is joined to, and the networks each is looking for. Passive — it
only listens. Needs Wi-Fi (every board). With an **ESP32-C5** attached it runs on the C5 (5 GHz
included) and streams the devices to the S3 over the link. Source:
[`src/tools/stations/`](../../src/tools/stations/).

## How it listens

Every Wi-Fi device sends frames that carry its MAC address. Listening on each channel in turn
(promiscuous mode, no transmission), Mantis builds a table of the devices it hears:

- **the network it is joined to** (the BSSID in its data frames), or
- **the networks it is looking for** (the names in its *probe requests* — the networks a phone has
  joined before and searches for).

Many phones use a **random MAC** for privacy, changed every so often; Mantis marks those, and
cannot name their maker. A device with a real (fixed) MAC is shown with its maker, from the first
three bytes of the address.

A device is kept in the table (up to 256) while it is heard; not heard for 30 seconds, it is shown as gone.

## What it is for

- See which devices are present, and how strong each is (walk around: the signal rises as you near
  the device — a way to locate one).
- See which devices are on your network.
- See which networks a device remembers and probes for.

## Command `stations`

| Command | What it does |
|---------|--------------|
| `stations` | The table: signal, MAC, maker, and the network each is joined to or looking for |
| `stations scan` | Listens for twelve seconds, then the table |
| `stations start` | Listens continuously, in the background |
| `stations stop` | Stops |
| `stations save` | Saves the table as CSV on the SD card |
| `stations clear` | Empties the table |

```
mantis> stations
  listening, 111 frames, 2 devices
   #  dBm  device             maker     joined / looking for
   1   -75  02:00:5E:20:00:01  ?         AP 02:00:5E:10:00:02
   2   -89  18:FE:34:00:00:01  Espressif  AP 02:00:5E:10:00:02
```

## Screen

**Devices**, in the **Wi-Fi** category: each row is a device with its MAC, its maker (or
*random MAC*), the network it is on or wants, and the signal. Tap a device for its details: real
or private address, maker, signal now and best, channel, the network it is joined to, the network
it looks for, frames, first and last heard. The buttons **Pause / Scan** and **Save** work as in
the other list screens.

Only you are responsible for how you use what you see: a device's presence and the networks it
remembers are personal data. See [Responsible use](../responsible-use.md).
