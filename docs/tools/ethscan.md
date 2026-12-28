[Home](../../README.md) · [Documentation](../README.md)

# ethscan - wired port scan (W5500)

Port-scans one host over the wired Ethernet link: it opens a TCP connection to each of a short list
of common service ports and reports the ones that answer, with the service name. The gateway is
scanned by default. The wired counterpart of [netscan](netscan.md). Needs the W5500 (capability
`Ethernet`). Source: [`src/tools/ethscan/`](../../src/tools/ethscan/).

For a network you own or are authorized to test.

## How it works

Once the Ethernet link is up (DHCP gave an address), the wired interface is a real lwIP network
interface, so ordinary TCP sockets work over the wire. This tool connects to each port in the common
list and reports the open ones. It uses a non-blocking connect with a short timeout, so a filtered
or closed port does not hold the scan up.

It scans **one host, not the whole subnet**: a subnet sweep is slow and unreliable on a small device
and finds little the gateway scan does not. The probe and the port list are shared with the Wi-Fi
scanner: [`src/net/portscan`](../../src/net/portscan.h) and lib/MantisCore (`mantis_ports`), with
host tests (`test/test_ports`).

The W5500 is on the C5; this tool runs there, driven from the S3 over the link. Bring the wired link
up first with the [ethernet](ethernet.md) tool (`eth up`).

## Command `ethscan`

| Command | What it does |
|---------|--------------|
| `ethscan` | Shows the last scan's open ports |
| `ethscan scan` | Brings the link up if needed and port-scans the gateway |
| `ethscan scan <ip>` | Port-scans that host (the link must already be up) |

```
mantis> eth up
  bringing the C5's wired link up... (run 'eth' for the result)
mantis> ethscan scan
  scanning 192.168.1.1 on the C5... (run 'ethscan' for the result)
mantis> ethscan
  192.168.1.1: 7 open ports
     21  FTP
     53  DNS
     80  HTTP
    139  NetBIOS
    443  HTTPS
    445  SMB
    631  IPP print
```

## Screen

**Port scan**, in the **Ethernet** interface. Tap **Scan** to bring the wired link up and scan the
gateway; the gateway address and the open ports (number and service name) then show, with **Rescan**
to run it again. Ports past the ones that fit are shown on the console.

## Notes

The scan connects only to check which ports answer: it does not log in or send data. It scans one
host - the gateway by default, or an address you give on the console. Only a network you own or are
authorized to test. More wired tools (host and service discovery, LLDP, packet capture) build on
this one. See [responsible use](../responsible-use.md).
