[Home](../../README.md) · [Documentation](../README.md)

# update - Update over the air

Installs the version of Mantis released on [smartilab.it](https://smartilab.it/firmware/#mantis) on
both boards, without a cable to the PC: the C5 first, then the S3, which restarts last. It needs a
network with internet: the S3's Wi-Fi (the network saved on the device) or a cable on the C5's
Ethernet (W5500), as the user chooses. Without either there is no check and no update over the air -
but a version can always be installed from a PC instead, with the Web Flasher in the browser at
[smartilab.it/firmware](https://smartilab.it/firmware/#mantis), with the boards on the PC's USB:
[Install from the browser](../install.md). The first firmware of a device built at home is installed
that way; the later versions over the air.

Screen: System → Updates. Console: `update` (S3). Source:
[`src/tools/fwupdate/`](../../src/tools/fwupdate/), the link frames in
[`mantis_otalink.h`](../../lib/MantisCore/src/mantis_otalink.h), the ticket in
[`mantis_fwticket.h`](../../lib/MantisCore/src/mantis_fwticket.h), HTTPS in
[`src/net/https.cpp`](../../src/net/https.cpp).

## Before updating

- **Both boards, on the link.** The S3 and the C5 always run the same version, so they update together:
  the C5 must answer on the [link](../hardware/wiring.md#link-between-the-boards). If it does not,
  smartilab.it is not even asked and the page says "The C5 does not answer: the two boards update
  together". So nothing is offered or installed while a device is being built and the C5 is not wired
  yet. An S3 with this firmware and no C5 is updated from the PC.
- **A network with internet.** Wi-Fi: on the Updates screen, **Change** lists the networks the S3 can
  join (it has 2.4 GHz only); tap one and type its password. The device connects at once and checks the
  internet (it reaches smartilab.it): a green tick when both work, a red cross with the reason when not
  ("Wrong password", "Network not found", "No internet"). The network is saved only if the password is
  accepted, and the Network tool uses the same one. Cable: plug it into the C5's Ethernet, nothing to set:
  the update brings the wired link up and takes an address by DHCP.
- **The charger.** The device runs on its battery: connect the charging USB to the LiPo module before
  installing, so it does not switch off halfway. The screen asks for it before it starts. A power cut
  in the middle does not break a board (see [Keeping a new version](#keeping-a-new-version)), but the
  update has to be done again.
- **A two-slot partition table on both boards**, installed once from the PC: `esp32s3_nano` and
  `esp32c5` have it (see [Partition tables](../building.md#partition-tables)). A C5 that ran the older
  single-app table, and the 4 MB "mini" boards (`esp32c5_mini`), are updated from the PC only.

## What it checks

The device asks the SmartiLab console for the released version of each board
(`GET /sc/api/firmware/update/mantis/<board>`, boards `mantis-s3` and `mantis-c5`) and gets a signed
ticket: `SLFW1.<data>.<signature>`, the JSON data and an Ed25519 signature over its bytes. Before
anything is written it checks:

| Check | Fails with |
|-------|------------|
| The C5 answers on the link, before any network is used | "The C5 does not answer: the two boards update together" |
| The signature, with the console's public key in the firmware | "the ticket's signature does not check out" |
| Product `mantis`, the board's code, its chip (`ESP32-S3`, `ESP32-C5`) | "the ticket is for another board" |
| A newer version than the one the board runs (numbers compared one by one; never an older one) | "Up to date" |
| The same partition table: the SHA-256 of the 3072 bytes at 0x8000 | "install from the PC" |
| An app file in the version (not one whole image) that fits the free slot | "install from the PC" |

Nothing is installed unless the check goes through for both boards: if the answer for one of them cannot
be had, or does not check out, the other is not updated either.

The page shows the current version and, after a check, the released one with its news; the console
(`update`) shows each board. When a version changes the partition table, or is one whole image, the
update says so and gives the address to install it from the PC:
[smartilab.it/firmware/#/mantis](https://smartilab.it/firmware/#/mantis).

Only the app is ever written over the air, into the board's free slot. The bootloader, the partition
table and the settings (NVS: the touch calibration, the saved networks) are not touched.

## How it installs

First the C5 is asked again whether it is there; if it is not, the install stops before any download.

1. **The C5.** The S3 downloads the C5's app whole into its PSRAM and checks its size and SHA-256
   against the ticket before it sends a byte. Then it sends it over the link a piece at a time, each
   acknowledged before the next. The C5 writes it into its free slot, checks the size and the SHA-256
   again, has its bootloader check the image, sets it to start and restarts. The S3 waits until the C5
   answers with the new version and has kept it.
2. **The S3.** It downloads its own app straight into its free slot, with the same checks, and sets it
   to start.
3. Each board's installation is reported to the console (statistics only), then the S3 restarts.

If one of the two boards already runs the released version, only the other is updated, and the two are the
same again: if the S3's part fails after the C5's, the next attempt finds the C5 up to date and installs
only the S3's. When the C5 is the one behind, the version shown as current is the C5's.

**Over the cable** the C5 is the S3's way to the internet: the C5 runs without PSRAM (see the
[C5 board](../boards/esp32c5.md)) and its RAM cannot hold the TLS buffers (16 KB each way), so it only
opens a TCP connection on its Ethernet and carries the bytes over the link; the S3 runs TLS. The C5's app therefore crosses the link twice (in, encrypted; out, to
the C5's slot) and the S3's once.

**Times.** The link carries about 8.7 KB/s. A 2.2 MB app takes about four and a half minutes over it.

| Network | C5 | S3 | Together |
|---------|----|----|----------|
| Wi-Fi | download + ~4.5 min over the link | download and write, under a minute | about 6 minutes (measured) |
| Cable | ~4.5 min in + ~4.5 min out | ~4.5 min in | about 14 minutes (estimated) |

While it installs the screen cannot be left (another tool could take the radio the download runs on)
and the device does not stand by.

Tested on the hardware with real releases on smartilab.it: 0.1.0 -> 0.1.1 -> 0.1.2 over Wi-Fi, both
boards, the start-up question included; over the cable the check is tested, an install not yet.

## Keeping a new version

Both bootloaders can go back to the previous app. A new app is kept only once it has proved itself:

- the S3 when its main loop has run for ten seconds;
- the C5 when the link to the S3 is up.

If the new app crashes or restarts before that, the bootloader starts the previous one again. The S3
also checks that the C5 came back with the new version; if it went back to the old one, the update stops
and says so.

## Check at start

Off at first. When it is on, the device checks once as the menu comes up after the splash, with the
chosen network (only while the menu is shown, so it does not take a radio from a tool in use). It waits
until the C5 answers on the link - a few seconds after a power-off, when the C5 wakes after the S3. With
no C5 there is no check. When it finds a new version it asks, in a box over the menu:

    New version available
    New release: 0.1.1
    Current: 0.1.0
    Update now?        [Yes] [No]

**Yes** opens the Updates page; **No** closes the box and does nothing. Nothing is installed without the
user, and the Updates entry in the menu still says "New version online: 0.1.1".

## Screen

One page, little text:

- **Internet connection**: Wi-Fi or Cable (saved). Under it the network and its state, with a green tick
  ("Internet OK") or a red cross and the reason; **Change** opens the list of networks (see above).
- **Current version**: the version the device runs (both boards run the same one).
- **Check for updates**: the answer in one line - "New version online: 0.1.1", "Up to date", "No version
  online yet", "Check failed" with the reason, or "Install it from the PC".
- **Install 0.1.1** and **News**: when there is a new version. Install asks first, with the reminder to
  connect the charger. News shows what the version brings; if it takes more than a page, **More** goes on.
- **Check at start**: On or Off.

While it works: the step, a progress bar and "Keep the charger in and do not switch off".

## Commands

| Command | What it does |
|---------|--------------|
| `update` | The network, the check at start, the state, each board's version and the last result |
| `update check [wifi \| lan]` | Check now, with the saved network or the one given |
| `update install` | Install what the last check found (both boards, the C5 first) |
| `update net wifi \| lan` | The network for the update (saved) |
| `update auto on \| off` | The check at start (saved) |
| `update slots` | This board's running slot, its free slot and the hash of its partition table |
| `update linktest [KB]` | Sends a test pattern of that many KB (default 256) to the C5's free slot like an app: the C5 writes and hashes all of it, then refuses it as not an app, so nothing changes. Measures the link |

On the C5, `update` (or `c5 update` from the S3) shows the C5's slots, version and table hash.

## Publishing a version

**One version for the whole device - no exceptions.** The S3 and the C5 always carry the same version,
and so does every file of a release (bootloader, partition table, app, boot_app0 of both boards); there
is one `VERSION` file for both builds. Any change, even one that touches one board only, raises the
version, and **both** boards are rebuilt and published together, in one release with both boards' files
of that version. A release never mixes versions and never carries one board only. The SmartiLab console
enforces it: it reads the version from both `firmware.bin` files (offset 0x30) and refuses a release
whose two boards differ.

For the device to update itself, a version is loaded on the console (Admin → Firmware) with the
**separate files** of each board from `.pio/build/<environment>/`: `bootloader.bin`, `partitions.bin`,
`firmware.bin`, plus `boot_app0.bin` (from the Arduino core's `tools/partitions/`). A version loaded as
one `firmware.factory.bin` can only be installed from the PC. The console takes the version from the
files themselves (offset 0x30 of each `firmware.bin`, the text of [`VERSION`](../../VERSION)), checks
that the two boards match, and it must be newer than the one the boards run. The boards' codes are
`mantis-s3` and `mantis-c5`.

The news of a version goes with it in one `.json` file, `release-notes.json`, for both boards, and cannot be
changed afterwards:

```json
{
  "product": "mantis",
  "version": "0.1.6",
  "notes": {
    "en": ["First change.", "Second change."],
    "it": ["Prima novità.", "Seconda novità."],
    "de": ["Erste Neuerung.", "Zweite Neuerung."],
    "fr": ["Première nouveauté.", "Deuxième nouveauté."],
    "es": ["Primera novedad.", "Segunda novedad."]
  }
}
```

The version is the one of the `firmware.bin` files. All five languages are there, with the same items in the
same order, or the console refuses the file. An item is one plain sentence for who uses the device: no dash in
front, no line break, no markup; the names of screens and buttons stay as on the device. The device shows the
English text and keeps 479 characters of it in all. Up to 0.1.4 it also cuts an item at 159 characters and has
room for 12 lines of about 30 characters, so keep the text within that while devices with those versions are
around.

A developer who flashes a board from the PC after it was updated over the air: the board may be running
its second slot, so writing only the app at 0x10000 does not take effect - see
[Building and flashing](../building.md#after-an-update-over-the-air).
