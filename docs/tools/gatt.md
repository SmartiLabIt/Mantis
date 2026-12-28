[Home](../../README.md) · [Documentation](../README.md)

# gatt - GATT explorer

Connects to one Bluetooth LE device and lists its **GATT** services and characteristics. GATT is how
a BLE device exposes what it can do: a tree of services (battery, device information, a vendor's own
service), each with characteristics (values you can read, write or be notified of). Needs Bluetooth
LE. Unlike the other Bluetooth tools it **connects**, so it transmits: use it on a device you own or
are authorized to test. Source: [`src/tools/gatt/`](../../src/tools/gatt/); the UUID names and the
property formatting are in [`lib/MantisCore/src/mantis_gatt`](../../lib/MantisCore/src/), with host
tests ([`test/test_gatt`](../../test/test_gatt/)).

## How it works

Pick a device in range. Mantis stops scanning, connects as a central, walks the GATT tree and
disconnects. For each service it shows the UUID and, for the standard ones, the adopted name
(Battery, Device Information, …). For each characteristic it shows the UUID, the name if standard,
and the properties:

| Mark | Property |
|------|----------|
| `R` | read |
| `W` | write |
| `Wnr` | write without response |
| `N` | notify |
| `I` | indicate |
| `B` | broadcast |

A 16-bit Bluetooth SIG UUID is named where known; a vendor's 128-bit UUID is shown in full.

## Command `gatt`

| Command | What it does |
|---------|--------------|
| `gatt <address>` | Connects to that address, lists the GATT, disconnects |
| `gatt` | Shows the last result |

```
mantis> gatt C3:00:11:22:33:44
  connecting...
  3 services
  service 0000180a-0000-1000-8000-00805f9b34fb Device Information
    char  00002a29-0000-1000-8000-00805f9b34fb Manufacturer       R
    char  00002a26-0000-1000-8000-00805f9b34fb Firmware Revision  R
  service 0000180f-0000-1000-8000-00805f9b34fb Battery
    char  00002a19-0000-1000-8000-00805f9b34fb Battery Level      R N
```

## Screen

**GATT**, in **Bluetooth → Scan**: first a list of the devices in range; tap one to connect (it takes
a few seconds). The result lists the services (in accent, with their name and UUID) and the
characteristics under them (with their name, UUID and properties). **Back** returns to the list.

## Notes

Connecting is a normal client action, but it is still a connection: use it on your own devices, or
with authorization. It only reads the structure (the services and characteristics and their
properties); it does not read or change the values. See [responsible use](../responsible-use.md).
