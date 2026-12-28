[Home](../../README.md) · [Documentation](../README.md)

# nfc - 13.56 MHz contactless tags (PN532)

Reads, dumps, edits, clones, writes, formats and emulates 13.56 MHz contactless tags with a PN532
reader, and recovers MIFARE Classic keys with a dictionary: MIFARE Classic, MIFARE Ultralight / NTAG,
and the UID of ISO 14443-4 smartcards (DESFire, contactless bank cards). It does **not** read 125 kHz
tags or barcode/magnetic-stripe cards - those are other technologies. Source: [`src/tools/nfc/`](../../src/tools/nfc/) and the PN532 driver
[`src/drivers/pn532`](../../src/drivers/); the tag-type, NDEF and UID logic is in
[`lib/MantisCore/src/mantis_nfc`](../../lib/MantisCore/src/), with host tests
([`test/test_nfc`](../../test/test_nfc/)).

## Wiring

The PN532 is on the ESP32-S3's I2C bus (set the module's DIP switches to I2C: 1 = ON, 2 = OFF), found
at run time at address 0x24, so the capability turns on when it answers - the same way the DS3231 RTC
is found. SDA, SCL, VCC and GND come from the 4-pin I²C header; IRQ and RSTO from the 8-pin header,
whose other pins stay free. Full wiring: [wiring map](../hardware/wiring.md#nfc-pn532-v3).

| PN532 | S3 | Note |
|-------|----|------|
| VCC | 3V3-S3 | |
| GND | GND | |
| SDA | GPIO 41 | the shared I2C bus (with the RTC and its EEPROM) |
| SCL | GPIO 42 | shared |
| IRQ | GPIO 40 | the reader pulls it low when a result is ready, so the scan does not poll |
| RST (RSTPDN) | GPIO 45 | pulsed at boot and before each begin() to hard-reset the chip, so emulation never leaves it stuck (the PN532 has no reset of its own over I2C). Optional but recommended |

## What it reads

A card answers an anticollision with its UID, ATQA (SENS_RES) and SAK (SEL_RES); the SAK names the
family: MIFARE Classic 1K/4K, Ultralight / NTAG, or an ISO 14443-4 smartcard. For MIFARE Classic the
dump authenticates each sector with a short dictionary of the well-known keys (factory default, MAD,
NDEF public and a few common ones), as key A then key B; a sector whose key is not in the dictionary is
left as zeros. Ultralight / NTAG pages have no keys. An ISO 14443-4 card (a contactless bank card) has
its file data protected, so only the UID is read.

## MIFARE Classic keys

A MIFARE Classic sector is read only if its key is known. The reader tries a built-in dictionary of
well-known keys (factory default, MAD, NDEF and many common ones); a sector whose key is not found is
left as zeros. For a card with custom keys, add more without a nested attack:

- Drop a **`/mantis/nfc/keys.txt`** on the SD card, one key per line as 12 hex digits (e.g.
  `A0A1A2A3A4A5`); it is loaded automatically before each dump. A public MIFARE key list works as is.
- On the device, open **View** on a Classic dump and tap **+Key** to type a key and re-read the card.
- From the console, `nfc key <12 hex>` adds one, `nfc keys` reloads the file and shows the count.

Added keys last until reboot; `keys.txt` is permanent.

## Command `nfc`

| Command | What it does |
|---------|--------------|
| `nfc` | Read one tag: UID, type, SAK/ATQA (and "known" if it was dumped before) |
| `nfc dump` | Read the tag's data and save it to the SD card (loads keys.txt first) |
| `nfc clone` | Write the last dump onto a presented blank/magic MIFARE Classic |
| `nfc write` / `nfc format` | Write the dump back onto a tag / erase an NTAG to an empty NDEF |
| `nfc key <hex>` / `nfc keys` | Add a MIFARE key / reload keys.txt and show the dictionary size |
| `nfc setpwd <hex>` / `nfc rmpwd <hex>` | Set / remove an NTAG password (8 hex digits = 4 bytes) |
| `nfc ndef` | Read and decode an NTAG's NDEF content (a URL or text) |
| `nfc url <u>` / `nfc text <t>` | Write a URL or text NDEF message to a presented NTAG |
| `nfc emulate` | Present the last read UID to an external reader (best-effort) |
| `nfc list` | The tags seen this session |

```
mantis> nfc
  UID   69:86:F2:E6  (4 bytes)
  type  MIFARE Classic 1K
  SAK 0x08  ATQA 0x0004
  known: dumped before (6986F2E6-20261212-003711.bin)
```

## Screen

**NFC**, in **Modules → NFC**: present a tag to see its UID, type and (for NTAG) its NDEF content, with
four actions - **Dump** (save to SD), **View** (the dump in hex and ASCII on the device), **Write** and
**Emul**. A line notes if the tag was dumped before. Everything works from the touch screen alone - no
console is needed on the device.

**Emul** makes the device act as a tag until you tap **Stop**, so a phone or reader has time to come
close; a live counter shows how many times it was read. Two modes, chosen automatically:

- If the current dump is an **NTAG/Ultralight**, it emulates the **whole tag** - it answers the
  reader's READ commands from the dump, so a phone reads the real content (dump an NTAG, then Emul).
- Otherwise (a MIFARE Classic, or no dump) it presents **only the UID** (best-effort; a Classic cannot
  be emulated live - see the notes).

**Write** opens a menu:

| Option | What it does |
|--------|--------------|
| Clone to blank Classic | Write the last dump onto a presented blank/magic MIFARE Classic |
| Write dump to tag | Restore the current dump onto a presented tag (NTAG pages, or Classic data blocks with the dictionary) |
| Write NDEF URL | Type a URL on the [on-screen keyboard](../ui.md#on-screen-keyboard), then write it to a presented NTAG |
| Write NDEF text | Type free text and write it as an NDEF text record |
| Format / erase tag | Erase an NTAG to an empty NDEF (confirmation; the lock/config pages are left alone) |
| Password (NTAG) | Set or remove an NTAG213/215/216 password; removing one asks for the current password |
| Load saved dump (SD) | Pick a `.bin` from /mantis/nfc back into memory, to View or re-Write it after a reboot |

The hex **View** also edits: tap a byte to change it with a hex keypad (then Write dump to tag
persists it), and on a Classic dump tap **+Key** to add a key and re-read.

## Files

Dumps go in **/mantis/nfc**, named by the tag's UID: a raw `.bin` and a readable `.txt` (the identity,
how many sectors read, any NDEF, and a hex + ASCII table).

## Notes

- 13.56 MHz only. 125 kHz tags (many thick keyfobs, pet chips) and barcode / magnetic-stripe cards have
  no 13.56 MHz chip and cannot be read.
- Contactless bank cards and other ISO 14443-4 smartcards: the UID is read, but the payment data is
  cryptographically protected and cannot be copied - by design. No reader can clone them.
- A MIFARE Classic with custom keys reads only the sectors whose keys are in the dictionary.
- Clone writes the data blocks to a card that still has the default key (a blank or magic card); it
  does not write the UID or the sector keys, and leaves a used card untouched (its auth fails).
- The PN532 has no reset line of its own over I2C, so emulation (target mode) can leave it stuck after
  a reboot, and it then stops answering (CapNfc off, the NFC tool and screen disappear). Wiring
  **RSTPDN to GPIO 45** fixes this: the firmware hard-resets the chip at boot. Without that wire,
  recover a stuck reader by power-cycling the board (unplug and replug USB).
- Emulation: an **NTAG/Ultralight** dump is emulated in full (the reader reads the stored pages). A
  **MIFARE Classic cannot be emulated live** - the PN532 in target mode cannot do its Crypto1
  authentication - so for a Classic the device presents only the UID (clone it to a magic card instead).
  UID-only emulation suits readers that check just the UID; a phone may not treat it as a normal tag.
- NTAG password protection applies to NTAG213/215/216; removing a password needs the current one. Erase
  (format) and the lock/config pages are handled carefully, but writing to a tag is still irreversible -
  test on a spare tag first.

Use only on tags you own or are authorized to test. See [responsible use](../responsible-use.md).
