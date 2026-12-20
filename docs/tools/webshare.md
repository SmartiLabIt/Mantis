# webshare — SD card over Wi-Fi

Shares the SD card from the ESP32-S3 over Wi-Fi: a local access point and a small web server that
serves a file browser for the card. List folders, download files, delete files and folders, and
format the card from a phone or PC a metre away, without taking the card out.

The S3's own Wi-Fi is otherwise unused — the ESP32-C5 is the recon/attack radio — so it hosts this
local service. Wi-Fi is the internal radio and does not touch the SD card's SPI bus, so the two
coexist, and the feature works with the C5 unplugged.

## Open it

- On the device: **Utilities → Web Browser**, or the **Share** button on the **SD card** screen.
- From the console: `webshare start`, `webshare stop`, `webshare status`.

The screen shows the network name, the password, the address and the number of connected clients,
with one button to start or stop.

## Connect

1. Start sharing (the screen button or `webshare start`).
2. On the phone or PC, join the Wi-Fi network shown on screen (for example `Mantis-22CC`) with the
   password shown on screen.
3. Open the address in a browser: `http://192.168.4.1/`.

The page lists the card. Tap a folder to open it, **Get** to download a file, **×** to delete a file
or folder (with a confirmation), and **Format** to erase the whole card (with two confirmations).

## Access

- The access point is **password-protected**. The password is a random six-digit number generated
  once for each device and kept on it, shown on screen, in the form `mantis-xxxxxx` — so every Mantis
  has its own and it cannot be guessed from the network name.
- If nobody connects, the access point **turns itself off after five minutes** (and five minutes
  after the last client leaves), so it is never left broadcasting by accident.
- Delete and format are powerful: anyone with the Wi-Fi password has full access to the card. Stop
  the server when you are done.

## How it works

- The server runs on its own task, so a download never blocks the interface.
- While sharing is active, the server owns the card: the SD card screen on the device steps aside
  ("Shared over Wi-Fi") until you stop sharing, so the card is never read from two places at once.
- Endpoints: `GET /` (the page), `GET /api/list?path=`, `GET /api/download?path=`,
  `POST /api/delete?path=`, `POST /api/format`.

Code: [`src/tools/webshare/`](../../src/tools/webshare/); screen
[`src/ui/screens/webshare_screen.cpp`](../../src/ui/screens/webshare_screen.cpp).
