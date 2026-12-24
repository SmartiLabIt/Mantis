# Install from the browser

The Web Flasher at [smartilab.it/firmware/#mantis](https://smartilab.it/firmware/#mantis) installs the
released version of Mantis on the two boards from a computer, over USB, with nothing to set up. A device
built at home gets its first firmware this way. After that it updates itself over the air, from
System → Updates ([update](tools/update.md)). The Web Flasher stays there for every later version: when the
device has no internet, or when an update says "Install it from the PC".

<img src="images/web-flasher.png" alt="The Web Flasher page of Mantis: version 0.1.2, the Board panel with ESP32-S3 and ESP32-C5 (C5 selected), the Install panel with the button Install on ESP32-C5" width="760">

## What you need

- A computer with **Chrome or Edge**. The page talks to the board through the browser (Web Serial): other
  browsers, and phones, cannot reach the USB port.
- A **USB-C cable that carries data** (some only carry power). One is enough; two save moving it.
- **No other program on the port**: close Arduino IDE, a serial monitor, `pio device monitor`.
- **Drivers.** The S3 uses the chip's own USB and needs none (on Windows it shows as "USB Serial
  Device"). The C5 goes through a CH343 chip ("USB-Enhanced-SERIAL CH343"): if its port does not show up,
  install the WCH CH343 driver.

## Where to plug the cable

| Board | Bare board | In the case |
|-------|------------|-------------|
| ESP32-C5 | the right USB-C, marked **UART** (a CH343 chip) | right side of the case, marked `C5` (the same port) |
| ESP32-S3 | its only USB-C, in the middle | left side of the case, marked `S3` |

The C5 has two USB-C. Looking at them from the front: the **right** one, marked **UART**, goes through a
CH343 chip and carries the serial console as well. It is the one for installing and for development,
and the one the case reaches, so the console is there with the device closed. The **left** one, marked
**USB** (the chip's own), installs too and needs no driver, but it hangs on Windows during long sessions;
the case keeps it closed. The USB-C lower on the left side of the case (`USB 5V`) only charges the
battery: no board answers there.

- **First build**: install each board before wiring it, alone on its cable (see
  [Build your own](build-your-own.md#3-flash-the-two-boards)).
- **Assembled device**: cells fitted and the device **on**. With the S3 off the C5 can stay in reset
  through the EN wire and does not answer (see [USB plugged in](hardware/wiring.md#usb-plugged-in-what-happens)).

## The order: the C5 first, then the S3

Install the C5 first and the S3 last: when the S3 starts on its new firmware, the C5 is already ready and
the device comes up complete.

- **One cable**: install the C5, then move the cable to the S3.
- **Two cables**: plug in both. When the browser asks for the port, choose the one of the board selected
  on the page. If unsure which is which, unplug one cable: its port disappears from the list.

## On the page

1. Open [smartilab.it/firmware/#mantis](https://smartilab.it/firmware/#mantis). It opens on Mantis, with
   the version released.
2. Under **2 Board**, choose **ESP32-C5** (the page starts on ESP32-S3).
3. Connect the C5's cable.
4. Under **3 Install**, press **Install on ESP32-C5**. The browser lists the serial ports: choose the C5's
   and press **Connect**.
5. The page checks that the chip is the one of the board chosen (an ESP32-S3 does not receive the C5's
   firmware), downloads the files and checks each one. If the board already holds a firmware, Mantis
   included, it asks before erasing it: confirm. An empty board is installed without the question.
6. The page shows each step with its progress. At the end the board restarts by itself.
7. Choose **ESP32-S3**, move the cable (or choose the other port) and press **Install on ESP32-S3**: the
   same steps.

If something goes wrong, the page says what to do: port in use, board not answering, another chip, a
damaged file.

## What the installation erases

The page always writes the whole firmware of a board (bootloader, partition table, app). On a board that
holds data it erases the flash first, so everything saved on the board starts over: on the S3 the touch
calibration, the saved Wi-Fi network and the settings; on the C5 its own settings. The SD card is not
touched.

After the S3's installation the first start asks for the **touch calibration**: touch the four corners as
shown, then the splash and the menu come up.

An update over the air writes the app only and keeps all of that ([update](tools/update.md)): when the
device has internet, later versions are better installed from System → Updates.

## Afterwards

System → Updates shows the version the device runs; the console command `update` shows each board's.

## With your own tools

**Download the program (firmware.bin)** on the page gives the app of the selected board alone, for those
who write it with their own tools (esptool, at 0x10000; the settings stay; after an update over the air
see [Building and flashing](building.md#after-an-update-over-the-air)). Building from the source:
[Building and flashing](building.md).
