[Home](../../README.md) · [Documentation](../README.md)

# honeypot - Decoy access point

Puts up an open access point with **Mantis's own name** and logs the devices that connect to it.
It does **not** copy another network's name, and it serves no page: it never collects anything a
device types, only which device joined. A way to see who connects to open networks on your own
turf (a known attack is a device that auto-joins any open network). Needs Wi-Fi (every board). With
an **ESP32-C5** attached the decoy runs on the C5 and the devices that connect stream to the S3 over
the link.
Source: [`src/tools/honeypot/`](../../src/tools/honeypot/).

## What it is, and what it is not

- The decoy's name is **Mantis-XXXX** (from the board's own address). It is **not** a copy of a
  real network, so it lures nobody by pretending to be their Wi-Fi.
- It is **open** so a device can join and be logged, but it shows **no captive portal** and asks
  for **no password**. It only records the address of a device that connects.

This is a defensive decoy (a small honeypot / intrusion sensor), not an evil twin. The difference
matters: an evil twin copies a real network and phishes the people who join it — Mantis does not
do that, and [detects](../tools/monitor.md) it instead.

## Command `honeypot`

| Command | What it does |
|---------|--------------|
| `honeypot start` | Puts up the decoy |
| `honeypot` | Shows the decoy name and the devices logged |
| `honeypot stop` | Takes it down |
| `honeypot clear` | Clears the log |

```
mantis> honeypot start
  decoy "Mantis-22CC" is up. It logs who connects; it serves no page and asks nothing.
mantis> honeypot
  running, decoy "Mantis-22CC" (open, its own name), 1 device(s) logged
  3C:5A:B4:11:22:33  1 connect  online
```

## Screen

**Honeypot**, in the **Defense** category: the decoy name, the state, and the list of devices that
connected (address, how many times, online now or left). **Start decoy / Stop** at the bottom.
Leaving the screen takes the decoy down.

The addresses you log are personal data; keep them to yourself. See
[Responsible use](../responsible-use.md).
