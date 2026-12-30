[Home](../../README.md) · [Documentation](../README.md)

# update - Update over the air

Installs the version of Mantis released on [smartilab.it](https://smartilab.it/firmware/#mantis) on
both boards, without a cable to the PC. The S3 runs it, with its screen and buttons; the C5 is the
device's way to the internet, for both boards: its Wi-Fi (the network saved on the device, 2.4 or
5 GHz) or a cable on its Ethernet (W5500), as the user chooses. Without either there is no check and no
update over the air - but a version can always be installed from a PC instead, with the Web Flasher in
the browser at [smartilab.it/firmware](https://smartilab.it/firmware/#mantis), with the boards on the
PC's USB: [Install from the browser](../install.md). The first firmware of a device built at home is
installed that way; the later versions over the air.

Screen: System → Updates. Console: `update` (S3). Source:
[`src/tools/fwupdate/`](../../src/tools/fwupdate/), the link frames in
[`mantis_otalink.h`](../../lib/MantisCore/src/mantis_otalink.h), keeping the new apps in
[`mantis_otatrial.h`](../../lib/MantisCore/src/mantis_otatrial.h), the ticket in
[`mantis_fwticket.h`](../../lib/MantisCore/src/mantis_fwticket.h), HTTPS (on the C5) in
[`src/net/https.cpp`](../../src/net/https.cpp).

## Before updating

- **Both boards, on the link.** The S3 and the C5 always run the same version, so they update together;
  and the C5 is the way to the internet. It must answer on the
  [link](../hardware/wiring.md#link-between-the-boards) with a version of 0.1.7 or later. If it does
  not answer, smartilab.it is not even asked and the page says "The C5 does not answer: the two boards
  update together". So nothing is offered or installed while a device is being built and the C5 is not
  wired yet. An S3 with this firmware and no C5, or a C5 older than 0.1.7 next to it (boards flashed
  one by one), is updated from the PC.
- **A network with internet.** Wi-Fi: on the Updates screen, **Change** lists the networks the C5
  hears, on both bands ("5 GHz" beside a network heard on 5 GHz only); tap one and type its password.
  The C5 connects at once and checks the internet (it reaches smartilab.it): a green tick when both
  work, a red cross with the reason when not ("Wrong password", "Network not found", "No internet").
  The network is saved only if the C5 could join it, and the Network tool uses the same one (the S3's
  own radio has 2.4 GHz only). Cable: plug it into the C5's Ethernet, nothing to set: the update brings
  the wired link up, takes an address by DHCP, and takes the link down again when it ends.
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
| The C5 runs 0.1.7 or later: it is the one that reaches smartilab.it | "The C5 runs ..., too old for this update: install it on both boards from the PC" |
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
The C5 reaches smartilab.it for both boards, over its Wi-Fi or its cable; the S3 tells it what to fetch,
from the tickets it checked, and shows each step with its progress. The install goes in three steps.

**1. Both new apps written and checked, neither set to start.**

- The C5 downloads the S3's app into its PSRAM (8 MB) and checks its size and the SHA-256 of the ticket.
- The S3 takes it over the link. For that the two boards raise the link from 115200 to 2 Mbaud together
  (921600 if a first exchange at 2 Mbaud does not come back whole), and come back to 115200 after - each
  one on its own after 3 seconds with no frame, should the other one not answer or restart. The app comes
  in bursts of 14 pieces of up to 232 bytes; each piece carries its CRC-32, and a piece lost or damaged on
  the way is asked again with what follows it (the link's own 8-bit check lets one damaged frame in 256
  through). Should the fast speed stop holding, the transfer goes on at 115200 from where it was. The S3
  checks the whole app against its ticket (the SHA-256).
- Then the C5 downloads its own app straight into its free slot, while the S3 writes its app into its own
  free slot. Each checks what it wrote: the size and the SHA-256, then its bootloader's own check of the
  image. The two can run side by side because the S3 already has its app: while a board writes its flash,
  the bytes arriving on its link are lost, so the S3 asks the C5 for the outcome of its download again
  when it has finished writing (the C5 keeps it).

A failure in this step changes nothing: each board still starts the app it runs. Each board's
installation is then reported to the console (statistics only) and the C5 lets go of the network.

**2. The new apps set to start, the C5's first.** The C5 restarts into its new app; the S3 waits until it
answers with the new version. If it does not answer in a minute, the S3 restarts it from its EN line and
goes by the version it comes back with: a new app that had started and was not kept gives way to the
previous one at that restart, and then the S3's new app is not set to start and the page says so; one
that had not started yet starts now, and the install goes on. When the C5 is back with the new version,
the S3 sets its own new app to start and restarts.

**3. The new apps kept, both together**: see [Keeping a new version](#keeping-a-new-version).

If one of the two boards already runs the released version, only the other is updated, and the two are the
same again. When the C5 is the one behind, the version shown as current is the C5's.

**Times**, measured on the device with the Updates page open (an install of both boards, 2.2 and
2.4 MB):

| Network | Check | C5 downloads the S3's app | Over the link | S3 writes its app / C5 downloads its own | Restarts | Install |
|---------|-------|---------------------------|---------------|-------------------------------------------|----------|---------|
| Wi-Fi 2.4 GHz | 8 s | 19 s | 18 s | 25 s / 27 s, side by side | 7 s | 74 s |
| Wi-Fi 5 GHz | 10 s | 24 s | 18 s | 26 s / 29 s | 6 s | 79 s |
| Cable | 13 s | 42 s | 19 s | 26 s / 49 s (the W5500 is slower) | 6 s | 118 s |

The link at 2 Mbaud carries about 130 KB/s with the Updates page open (`update linktest`): the S3's
app (2.4 MB) takes about 18 seconds; at 115200 it took four and a half minutes. While a job runs the page
is redrawn four times a second: redrawn at each 4 KB of progress, it held up the link's receive interrupt
and pieces were lost. Before 0.1.7 the S3 downloaded the apps itself, over
its own Wi-Fi or through a TCP connection the C5 carried for it over the cable, and the C5's app went over
the link at 115200: about 6 minutes over Wi-Fi.

While it installs the screen cannot be left (another tool could take the radio the download runs on)
and the device does not stand by.

## Keeping a new version

Both bootloaders can go back to the previous app: a new app starts "on trial", and the bootloader goes
back to the previous one at the next start unless the app is kept first. The two boards keep their new
apps together, so that they never stay on two versions:

- The C5 keeps its new app when the S3 tells it to (Keep), not before.
- The S3 keeps its own once its main loop has run for ten seconds and the C5 answers with the same
  version; then it tells the C5 to keep its own.
- If the S3's new app crashes or restarts before that, its bootloader starts its previous app; that one
  finds the C5 on trial with another version and takes it back (Revert): the C5 restarts into its
  previous app too.
- If the C5's new app crashes at its start, its bootloader starts its previous app; the S3's new app
  finds the C5 on another version, not on trial, and goes back too.
- If the S3's new app does not hear from the C5 for two minutes, it goes back, and the C5 with it (told
  over the link, or restarted from its EN line: a new app on trial does not survive a restart).

A C5 updated by an S3 older than 0.1.7 (which sends it the app piece by piece) keeps its new app as soon
as the link is up, as that S3 expects. The rules are in
[`mantis_otatrial.h`](../../lib/MantisCore/src/mantis_otatrial.h), tested on the PC
(`pio test -e native -f test_otatrial`) and on the device.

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
| `update` | The network, the check at start, the state, each board's version, the last result, and while a new app is watched, whether the S3's is still on trial |
| `update check [wifi \| lan]` | Check now, with the saved network or the one given |
| `update install` | Install what the last check found (both boards, the C5 first) |
| `update net wifi \| lan` | The network for the update (saved) |
| `update auto on \| off` | The check at start (saved) |
| `update slots` | This board's running slot, its free slot and the hash of its partition table |
| `update linktest [KB] [baud]` | The link test: the C5 holds a test pattern of that many KB (default 256, up to 4096; the S3 must hold it twice in its PSRAM), the S3 takes it as it takes its app, at that speed (default the board's own, 115200) and compares it byte by byte. It reports the KB/s, whether the data came right, and the bursts: asked again / pieces failing the CRC-32 / pieces after a lost one / frames the link dropped, then the average wait for a burst's first piece and the time to its last, in ms. Nothing is written |

On the C5, `update` (or `c5 update` from the S3) shows the C5's slots, version and table hash, and when
its new app is on trial, how it is to be kept. `link` (on either board) shows the frames that did not
check out and how often the link is read.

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
  "version": "0.1.7",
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
