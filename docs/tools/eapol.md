[Home](../../README.md) · [Documentation](../README.md)

# eapol - WPA handshake and PMKID sniffer

Listens for the EAPOL-Key frames of the WPA 4-way handshake and for PMKIDs, and saves them to the
SD card in hashcat's 22000 format, to audit a network's password offline. It never transmits.
Needs Wi-Fi (every board). Source: [`src/tools/eapol/`](../../src/tools/eapol/); the parsing and
the file format are in [`lib/MantisCore/src/mantis_eapol`](../../lib/MantisCore/src/), with host
tests ([`test/test_eapol`](../../test/test_eapol/)).

## How it listens

The sniffer is **passive**: it puts the radio in promiscuous mode (receive only) and reads the
data frames that carry an EAPOL handshake. When a device joins a WPA/WPA2 network, the access
point and the device exchange four EAPOL-Key frames:

- **M1**, from the access point, carries the ANonce, and often an **RSN PMKID**;
- **M2**, from the device, carries the SNonce and a **MIC** over the EAPOL frame.

A PMKID on its own, or an ANonce from M1 together with the MIC and EAPOL frame from M2, is enough
for hashcat to test a password offline. The network name (ESSID) is part of the hash, so the
sniffer takes it from the [Wi-Fi scanner](wifiscan.md) table: run `wifi scan` first so the name is
known.

- The sniffer keeps one record per (access point, device). A record is **ready to save** once it
  has a PMKID, or both M1 and M2.
- `eapol start` hops over the channels; `eapol start <channel>` stays on one, which is more
  reliable for a full handshake, since the four frames pass in about a tenth of a second.
- With an **ESP32-C5** attached the sniffer runs on the C5, so it hears **5 GHz as well as 2.4 GHz**
  and streams the records (and the hc22000 on save) to the S3's SD over the link — grabbing a 5 GHz
  handshake is a headline capability. A standalone S3 hears only its own 2.4 GHz band.

A handshake is only sent when a device joins or re-joins. On a network you own or are authorized
to test, the [deauth tool](deauth.md) can make a device reconnect, so the handshake is sent again.
A network protected by 802.11w (PMF) ignores the deauthentication, and WPA3 (SAE) does not produce
a crackable handshake.

## Command `eapol`

| Command | What it does |
|---------|--------------|
| `eapol` | Shows the state and the records captured |
| `eapol start` | Listens, hopping over the channels |
| `eapol start <channel>` | Listens on one channel |
| `eapol stop` | Stops, and turns the Wi-Fi radio off |
| `eapol save` | Saves the ready records to the SD card, as hashcat 22000 |
| `eapol clear` | Empties the captured records |

```
mantis> eapol
  listening on channel 1
  5 EAPOL frames, 1 records, 1 ready to save
  02:00:5E:...:02   A2:B1:...:46   ch 1   PMKID + handshake  MyNetwork
  'eapol save' writes the handshakes for hashcat (mode 22000). Authorized networks only.
```

The sniffer shares the Wi-Fi radio with the other Wi-Fi tools: starting it stops the scanner or
the monitor, and starting one of them stops the sniffer.

## Saved file

`/mantis/handshakes-<date>-<time>.hc22000` on the SD card, one line per record. The format is
hashcat's **22000** (`WPA*01` for a PMKID, `WPA*02` for a handshake); the fields are the hash, the
access point and device MAC addresses, the ESSID in hex, and, for a handshake, the ANonce and the
EAPOL frame with its MIC field zeroed. Example (values shortened):

```
WPA*01*<pmkid>*<ap-mac>*<device-mac>*4d794e6574776f726b***
WPA*02*<mic>*<ap-mac>*<device-mac>*4d794e6574776f726b*<anonce>*<eapol-frame>*00
```

Test it with hashcat:

```sh
hashcat -m 22000 handshakes-20261206-120000.hc22000 wordlist.txt
```

## Screen

**Handshakes**, in **Wi-Fi → Attack**: each row is one capture with its network name, what has
been caught (PMKID, full handshake, or a partial one), and the channel. Tap a row for the access
point and device addresses, the key type, and what is still missing. **Pause / Scan** stops or
restarts the sniffer; **Save** writes the file when there is something ready.

## Responsible use

Capturing a handshake lets the password be tested offline. Do it only on networks you own, or that
you are authorized in writing to test. See [responsible use](../responsible-use.md).
