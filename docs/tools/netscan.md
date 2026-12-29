[Home](../../README.md) · [Documentation](../README.md)

# netscan - network link info and host port scan

Joins a Wi-Fi network you own or are authorized to test, reads what the network handed it, and
port-scans one host for common services. Needs Wi-Fi. Source:
[`src/tools/netscan/`](../../src/tools/netscan/); the port list and the service names are in
[`lib/MantisCore/src/mantis_ports`](../../lib/MantisCore/src/), with host tests
([`test/test_ports`](../../test/test_ports/)).

## How it works

- **Link info.** Mantis joins the network in station mode (an ordinary client). Once joined it
  reads the address it was given, the gateway, the subnet mask and the DNS server.
- **Port scan of one host.** Mantis opens a TCP connection to each of a short list of common
  service ports on one host — the gateway by default — and reports the ports that answer, with the
  service name (SSH, HTTP, HTTPS, SMB, printer, and so on). A port that answers is open; one that
  refuses or stays silent is not reported.

It scans **one host**, not the whole subnet. A full `/24` sweep is slow and unreliable on a small
device, and finds little that the gateway scan and the mDNS search in the [loopmax](loopmax.md) tool
do not. One host, scanned well, is the honest scope.

Joining takes a few seconds and the scan a few more; both block the device while they run. On the
screen a **"working"** indicator shows first, so a tap that does nothing is understood. The network
name and password are saved on the device (once, from the console).

## Command `netscan`

| Command | What it does |
|---------|--------------|
| `netscan` | Shows the current link info and the last scan |
| `netscan net <ssid> <pass>` | Saves the network and joins it |
| `netscan set <ssid> <pass>` | Saves the network without joining |
| `netscan join` | Joins the saved network |
| `netscan scan [ip]` | Scans the gateway, or the given host, for common ports |
| `netscan leave` | Disconnects from the network |
| `netscan forget` | Clears the saved network |

```
mantis> netscan net HomeNet secret123
  network saved (HomeNet); joining...
  joined
  IP      192.168.1.57
  gateway 192.168.1.1
  subnet  255.255.255.0
  DNS     192.168.1.1
mantis> netscan scan
  scanning gateway 192.168.1.1...
  3 open ports on 192.168.1.1
  192.168.1.1: 3 open ports
     53  DNS
     80  HTTP
    443  HTTPS
```

## Screen

**Network**, in **Wi-Fi → Scan**. Tap **Scan** to join the saved network and port-scan the gateway;
the link info (address, gateway, subnet, DNS) then shows at the top and the open ports below, each
with its service name; if they take more than a page, **More** goes on. **Rescan** scans the gateway
again; **Leave** disconnects. The network is set on the touch screen in System → Updates (the network
button: the name, then the password, on the on-screen keyboard), or from the console (`netscan net`);
both save the same network.

## Notes

This tool joins a network and connects to a host: use it only on a network you own or are
authorized to test. It reads link information and checks which common ports are open; it does not
log in, send data to the host, or change anything. The ports it probes are a fixed short list of
common services — enough to see what a host exposes, not an exhaustive scan. See
[responsible use](../responsible-use.md).
