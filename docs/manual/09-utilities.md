[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 9 · Utilities

Four everyday helpers: the **web file browser** that serves the SD card over Wi-Fi, the **SD card
browser** on the device, and the **QR** and **TOTP** screens.

## SD card over Wi-Fi

The easiest way to get the recorded files onto a phone or computer, with **nothing plugged in**. It
shares the SD card from the S3 over its own Wi-Fi: a local access point and a small web server that
lists the card, so you can browse, **download**, delete and format from a browser a metre away.

<p align="center"><img src="../images/web-file-browser.png" alt="The web file browser: space used, the folder open, files with Get and delete, and Format" width="680"></p>

**Connect:**

1. On the device, **Utilities → Web Browser** (or **Share** on the SD card screen).
2. On the phone or PC, join the Wi-Fi network shown on screen (for example `Mantis-22CC`) with the
   **password** shown.
3. Open `http://192.168.4.1/` in a browser.

The page shows the space used, the folder open (with **Up**), and what it holds — tap a folder to open
it, **Get** to download, the bin to delete, **Format** for the whole card (Delete and Format ask first).

**Access & safety:**

- The access point is **password-protected** — a random six-digit number, one per device, shown on
  screen, so every Mantis has its own and it cannot be guessed from the name.
- It runs on Wi-Fi channel 1, up to four devices at a time.
- It **turns itself off after five minutes** if nobody connects (and five minutes after the last device
  leaves), so it is never left broadcasting by accident.
- Anyone with the password has full access to the card, including delete and format — **stop the server
  when you are done**.

The share uses the S3's own radio (one job at a time: starting it stops a tool using that radio; the
C5's scans and monitor are unaffected). It works with the C5 unplugged.

- **Console `webshare`:** `webshare start`, `webshare stop`, `webshare status`.

## SD card (the storage browser)

Browse the card **on the device**. The screen lists the folder open and the space used, then its folders
and files with their size; tap a folder to open it, `..` to go back. The tools save under **`/mantis`**
(see [3.2](03-device-to-pc.md#32-what-is-on-the-card) for the file map).

- **Mount** — Mantis cannot sense a card being inserted or removed, so after inserting one tap **Mount**;
  before removing one, **unmount** (or power off) so no file is left half-written.
- **Erase** — formats the whole card after a confirmation (a real format: a new, empty FAT file system,
  which also frees space that deleting files cannot).
- **Share** — opens the [web file browser](#sd-card-over-wi-fi) above.
- **Hex view** — reads a file in hexadecimal and ASCII on the device.

- **Console `sd`:** `sd`, `sd mount`/`unmount`, `sd ls [folder]`, `sd cat <file>`, `sd get <file>`
  (to the PC with `tools/sdget.py`), `sd format yes`, `sd probe` (checks the wiring).
- Format: **FAT32** (up to 32 GB) or **exFAT** (larger).

## QR codes

Shows a **QR code** on the display for any text — a URL to share, a Wi-Fi join string, a short handoff
note. Scan it with a phone. The text is set from the console; the screen draws it (it starts on the
SmartiLab link until a text is set).

- **Screen:** **QR code** (Utilities).
- **Console `qr`:** `qr <text>`. For a Wi-Fi network you own, use the standard join string:
  `qr WIFI:T:WPA;S:MyNetwork;P:mypassword;;`.

## TOTP codes

Shows the six-digit **two-factor codes** of your accounts, like Google Authenticator, on the device. Each
account is a name and a base32 secret (the string behind a service's 2FA QR code), saved on the device;
every 30 seconds the code is computed with HMAC-SHA1 over the current time (RFC 6238). The **clock must
be set** ([10.5](10-system.md#105-clock)), since the codes depend on the time.

- **Screen:** **TOTP** (Utilities) — a countdown bar and each account's current code.
- **Console `totp`:** `totp`, `totp add <name> <secret>`, `totp del <name>`, `totp clear`.

> The secret is the key to your second factor — keep it to accounts you own. The device only holds it and
> shows the codes.

---

◀ Previous: [8 · LoRa](08-lora.md) · [Manual index](README.md) · Next: [10 · System](10-system.md) ▶
