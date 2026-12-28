[Home](../../README.md) · [Documentation](../README.md)

# blescan - Bluetooth LE scanner and trackers

Lists the Bluetooth Low Energy devices around from their advertisements, and recognises the
trackers among them. Needs Bluetooth LE (every board). Source:
[`src/tools/blescan/`](../../src/tools/blescan/).

## How it listens

The scan is **passive**: the radio only receives the advertisements that devices broadcast, and
never sends a scan request. So:

- a device's name appears only if it puts it in its advertisements (many do not: they are listed
  by maker, kind, services or address);
- nothing is sent to the devices: they cannot tell they were seen.

The name of a phone shown in the Bluetooth settings of other phones ("HONOR", "Galaxy S23") is
sent with **classic Bluetooth**, which the ESP32-S3 and the ESP32-C5 do not have: they only
speak Bluetooth LE. A phone with its Bluetooth screen open is listed by the address of its
Bluetooth LE advertisements, usually random and without a name.

The scanner keeps a table of up to 128 devices with the last and best signal, when each was first
and last heard, and how many advertisements it sent. A device not heard for 30 seconds is shown as
gone. Many devices, phones in particular, change their address every few minutes for privacy:
each new address is a new row.

## What it recognises

| Shown as | How it is recognised |
|----------|----------------------|
| **Apple Find My** (tracker) | Apple manufacturer data, "offline finding" message: AirTags and Find My accessories. *Away from owner* when the message is the long one, sent by a tracker separated from its owner's devices |
| **Samsung SmartTag** (tracker) | Service data with the SmartTag UUID (0xFD5A) |
| **Tile** (tracker) | Tile service UUID (0xFEED, 0xFEEC) |
| **Chipolo** (tracker) | Chipolo service UUID (0xFE33) |
| **Google Find My** (tracker) | Find My Device network frames (0xFEAA, frame 0x40/0x41); *away from owner* for frame 0x41 |
| AirPods / Beats, iBeacon, AirPlay, Handoff, Apple device | Type of the Apple message |
| Eddystone beacon, Google Fast Pair | Service UUIDs of Google |
| Maker: Apple, Microsoft, Samsung, Google, Garmin, Sony, Bose, Xiaomi... | Company identifier of the manufacturer data, or a service UUID of the maker |

For every device the details and the saved file also list the 16-bit service UUIDs it
advertises (up to four), such as `FEF3`: they tell what a nameless device offers, and can be
looked up in the list of assigned numbers of the Bluetooth SIG.

Trackers are listed first and in orange; *away from owner* in red. A tracker away from its owner
that stays near you for a long time, in different places, deserves attention: Apple and Google
phones also warn about unknown trackers travelling with you.

## Command `ble`

| Command | What it does |
|---------|--------------|
| `ble` | The table, trackers first |
| `ble scan [seconds]` | Listens for some seconds (5 by default), then the table |
| `ble start` | Scans continuously, in the background |
| `ble stop` | Stops |
| `ble save` | Saves the table as CSV on the SD card |
| `ble clear` | Empties the table |

The last line of `ble` counts the advertisements received from the Bluetooth stack and the scan
windows: the scanner restarts every 10 seconds.

## Screen

**Bluetooth** in the menu starts the scanner; going back to the menu stops it. The header counts
the devices and the trackers heard in the last 30 seconds, in orange when there is a tracker.
Buttons and details work as in the [Wi-Fi scanner](wifiscan.md#screen): tap a row for address and
its type, signal, tracker, maker, kind, services, advertised transmit power, first and last
heard.

## Saved file

`/mantis/ble-<date>-<time>.csv`:

```
address,address_type,name,rssi_last,rssi_best,tx_power,company,vendor,kind,tracker,separated,services,first_seen,last_seen,heard
```
