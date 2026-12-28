[Home](../../README.md) · [Documentation](../README.md)

# webshare — SD card over Wi-Fi

Shares the SD card from the ESP32-S3 over Wi-Fi: a local access point and a small web server that
serves a file browser for the card. List folders, download files, delete files and folders, and
format the card from a phone or PC a metre away, without taking the card out - the way to get the
files the tools record (the LoRa CSVs, the Wi-Fi captures, the wardriving logs: see
[what is on the card](storage.md#what-is-on-the-card)) onto a computer with nothing plugged in.

The access point is the S3's own Wi-Fi radio. On the S3 that radio does one job at a time: starting the
share stops a tool that was using it, and a tool that takes it stops the share. The scans, the monitor
and the attacks run on the C5's radio and are not affected. Wi-Fi does not touch the SD card's SPI bus,
so the two coexist, and the feature works with the C5 unplugged.

## Open it

- On the device: **Utilities → Web Browser**, or the **Share** button on the **SD card** screen.
- From the console: `webshare start`, `webshare stop`, `webshare status`.

The screen shows the network name, the password, the address and the number of connected devices,
with one button to start or stop.

## Connect

1. Start sharing (the screen button or `webshare start`).
2. On the phone or PC, join the Wi-Fi network shown on screen (for example `Mantis-22CC`) with the
   password shown on screen.
3. Open the address in a browser: `http://192.168.4.1/`.

<img src="../images/web-file-browser.png" alt="The web file browser of Mantis: the space used on the card, the folder open, two files with their Get and delete buttons, and Format" width="760">

The page shows the space used on the card, the folder open (with **Up** to go back) and what it holds,
folders first: tap a folder to open it, **Get** to download a file, the bin to delete a file or a
folder with everything in it, and **Format** for the whole card - a real format: a new, empty FAT file system, which also frees the space that deleting files cannot (clusters
left taken by writes cut short, such as a restart in the middle of a recording). Delete and Format ask
first, in the page.

## Access

- The access point is **password-protected**. The password is a random six-digit number generated
  once for each device and kept on it, shown on screen, in the form `mantis-xxxxxx` — so every Mantis
  has its own and it cannot be guessed from the network name.
- It runs on Wi-Fi channel 1 and takes up to four devices at a time.
- If nobody connects, the access point **turns itself off after five minutes** (and five minutes
  after the last device leaves), so it is never left broadcasting by accident.
- Delete and format are powerful: anyone with the Wi-Fi password has full access to the card. Stop
  the server when you are done.

## How it works

- The server runs on its own task, so a download never blocks the interface.
- The server's task keeps its 10 KB stack in PSRAM: with the access point up the Wi-Fi driver takes much
  of the S3's internal RAM, and the page needs what is left to load.
- While sharing is active, the server owns the card: the SD card screen on the device steps aside
  ("Shared over Wi-Fi") until you stop sharing, so the card is never read from two places at once.
- A path must start with `/` and cannot hold `..`; the root of the card cannot be deleted (Format erases
  the card instead).
- Endpoints: `GET /` (the page), `GET /api/list?path=`, `GET /api/download?path=`,
  `POST /api/delete?path=`, `POST /api/format`.

Code: [`src/tools/webshare/`](../../src/tools/webshare/); screen
[`src/ui/screens/webshare_screen.cpp`](../../src/ui/screens/webshare_screen.cpp).
