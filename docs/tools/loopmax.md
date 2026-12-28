[Home](../../README.md) · [Documentation](../README.md)

# loopmax - LoopMaxPro device finder

Finds the SmartiLab [LoopMaxPro](https://smartilab.it) devices around, by the two signatures of the
LoopMaxPro firmware. Needs Wi-Fi. It only lists; it never attacks. With an **ESP32-C5** attached the
AP-mode scan runs on the C5; the LAN search uses the S3's joined network. Source:
[`src/tools/loopmax/`](../../src/tools/loopmax/); the recognition and the device store are in
[`lib/MantisCore/src/mantis_loopmax`](../../lib/MantisCore/src/), with host tests
([`test/test_loopmax`](../../test/test_loopmax/)).

## How it works

- **Access-point mode (passive).** A LoopMaxPro board that is not on a network yet runs as an access
  point named `LoopMax-XXXX` (XXXX is the last two bytes of its MAC, in hex). The
  [Wi-Fi scanner](wifiscan.md) sees it, and this tool flags it: no connection, receive only. This
  name can be changed by the owner, so the match finds the boards that still use the default name
  (usually the ones not set up yet); a renamed access point is not recognised by its SSID. The
  reliable signature is the mDNS service below, which does not depend on the name.
- **On the network (mDNS).** A LoopMaxPro device on a Wi-Fi network announces the DNS-SD service
  `_loopmaxpro._tcp` with its name, product and version. To read that, Mantis **joins one of your
  Wi-Fi networks** (station mode) and asks mDNS, then lists every device that answered, with its
  name, product, version and IP address. Joining a network is an ordinary client query of a network
  you own, not an attack.

The network name and password are saved on the device (once, from the console) so the screen can
repeat the search. The two kinds of result share one list, de-duplicated.

## Command `loopmax`

| Command | What it does |
|---------|--------------|
| `loopmax` | Lists the devices found (refreshing the access-point scan if it is running) |
| `loopmax ap` | Scans for devices in access-point mode (passive) |
| `loopmax net <ssid> <pass>` | Saves the network, joins it and searches it with mDNS |
| `loopmax browse` | Joins the saved network and searches again |
| `loopmax forget` | Clears the saved network |
| `loopmax clear` | Empties the list |

```
mantis> loopmax net HomeNet secret123
  network saved (HomeNet); joining and searching...
  3 devices on the network
  3 LoopMaxPro devices
  Office plugs             MeteoWifi  1.3.0    LAN 192.168.1.42
  Garden                   Zappy2     1.3.0    LAN 192.168.1.47
  LoopMax-1A2B                                 AP ch 6 -58 dBm
```

## Screen

**LoopMax**, in **Wi-Fi → Scan**: each row is a device, with its product and version and where it
was found (an IP on the network, or an access-point channel and signal). Tap a row for the detail.
**Pause / Scan** controls the passive access-point scan; **LAN** joins the saved network and runs
the mDNS search. The network is set once from the console (`loopmax net`), because a password is
hard to type on the touch screen.

## Notes

This tool is for your own devices. The mDNS search needs Mantis to join a network, which it does
only with the name and password you give it, and only to read the `_loopmaxpro._tcp` announcements;
it does not touch the LoopMaxPro devices themselves. A device answers on the network only once it is
connected and its board supports mDNS. See [responsible use](../responsible-use.md).
