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

The W5500 is on the C5; this tool runs there, driven from the S3 over the link. The C5 brings the
wired link up by itself first, and probes one port at a time so the link between the boards stays live;
when it cannot scan, the result says why (no cable, no DHCP address).

## Command `ethscan`

| Command | What it does |
|---------|--------------|
| `ethscan` | Shows the last scan's open ports |
| `ethscan scan` | Port-scans the gateway (the link must be up, to know it: `eth up`) |
| `ethscan scan <ip>` | Port-scans that host |

```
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

**Port scan**, in the **Ethernet** interface. Tap **Find** to list the hosts on the wire (each with
its IP and the MAC below it), then tap one to scan it: its open ports (number and service name) show,
with **Back** to the hosts. The arrows page through long lists.

## Notes

The scan connects only to check which ports answer: it does not log in or send data. It scans one
host - the gateway by default, or an address you give on the console. Only a network you own or are
authorized to test. More wired tools (host and service discovery, LLDP, packet capture) build on
this one. See [responsible use](../responsible-use.md).
