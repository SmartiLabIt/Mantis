[Home](../../README.md) · [Documentation](../README.md)

# probes - Probe-request logger

Lists the networks that the devices around are **looking for**. When a phone or laptop searches
for a network it remembers, it broadcasts a *probe request* with the network name; listening to
them (passive, no transmission) shows which networks nearby devices have joined before. Needs
Wi-Fi (every board). With an **ESP32-C5** attached the probe-request logging runs on the C5 and
streams to the S3 over the link. Source: [`src/tools/probes/`](../../src/tools/probes/).

## What it shows

- **Named probe requests**: a device is looking for a specific network it remembers (for example
  "Starbucks", "Home-5G"). Each name is listed with how many devices asked for it, how many
  requests, and the signal. This reveals where a device's owner has been.
- **Broadcast probe requests** (no name): a device is scanning without naming a network. Modern
  phones mostly do this, for privacy. They are counted together as *(no name - scanning)*, so you
  can see how many devices are actively scanning.

A network is kept (up to 192 names) while it is heard; not heard for a minute, it is shown as old.

> Named probe requests have become rarer: recent phones hide the names and send mostly broadcast
> probes. You see named ones from older devices, and from a phone while its Wi-Fi settings screen
> is open and actively scanning.

## Command `probes`

| Command | What it does |
|---------|--------------|
| `probes` | The table: signal, devices, requests, network name |
| `probes scan` | Listens for fifteen seconds, then the table |
| `probes start` | Listens continuously, in the background |
| `probes stop` | Stops |
| `probes save` | Saves the table as CSV on the SD card |
| `probes clear` | Empties the table |

```
mantis> probes
  listening, 48 requests, 5 networks asked for
   #  dBm  devices  requests  network
   1   -62     2     31   (no name - scanning)
   2   -58     1      9   Home-WiFi
   3   -71     1      4   Office-Guest
```

## Screen

**Probes**, in the **Wi-Fi** category: each row is a network name, the number of devices asking
for it, the requests and the signal. Tap one for its details. The buttons **Pause / Scan** and
**Save** work as in the other list screens.

The names a device searches for are personal data (they can place where someone has been). Keep
what you capture to yourself and delete it when done. See [Responsible use](../responsible-use.md).
