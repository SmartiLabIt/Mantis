[Home](../../README.md) · [Documentation](../README.md)

# subghz - sub-GHz remotes (CC1101)

> **Transmits.** Replay only remotes that you own: your gate, your garage, your doorbell. Read
> [Responsible use](../responsible-use.md) first.

Listens below 1 GHz with a CC1101, captures the signal of a simple remote and sends it back. Needs a
CC1101 on SPI. On Mantis the radio is on the ESP32-C5, on the SPI backbone it shares with the W5500 and
the nRF24 (see the [wiring map](../hardware/wiring.md#cc1101-433-mhz)); the screens run on the S3 and
drive the radio over the [board-to-board link](../architecture-dual-radio.md). Source:
[`src/tools/subghz/`](../../src/tools/subghz/) and the three screens in
[`src/ui/screens/`](../../src/ui/screens/) (`subghz_read_screen.cpp`, `subghz_scan_screen.cpp`,
`subghz_saved_screen.cpp`); the decoding is in
[`lib/MantisCore/src/mantis_subghz`](../../lib/MantisCore/src/), with host tests
([`test/test_subghz`](../../test/test_subghz/)); the radio access is in
[`src/drivers/cc1101_radio`](../../src/drivers/).

Validated on the bench: the CC1101 answers (chip version `0x14`) at 433.92 MHz, a real fixed-code gate
remote is captured, decoded as EV1527 and replayed.

## Screens

**Modules → Sub-GHz** holds three tools. The CC1101 shares the C5's SPI bus with the W5500: using it
takes the bus from the wired link, which stays down after (a wired tool brings it up when it needs it,
see [Ethernet](ethernet.md#only-while-a-wired-tool-is-in-use)).

### Read / Replay

Capture a remote and play it back. A header shows the band, which becomes **CAPTURED** with the decoded
code and bit count once a signal is in (for example an EV1527 fixed code); below it the result text
wraps over two or three lines rather than being cut off. Four buttons sit in two rows:

- **Listen** - arm the radio and wait for a key press on the remote; hold it close to the antenna.
- **Replay** - send the captured signal back on the air (enabled once something is captured).
- **Save** - type a **name** on the on-screen keyboard (e.g. "Gate") and store the signal in
  **/mantis/subghz** on the SD card. The capture itself lives on the C5, so Save first pulls the edge
  list over the link, then writes it.
- **Freq** - step through the common sub-GHz bands (433.92 MHz and the others the scan uses) when you
  do not know a remote's frequency; the header updates to the band in use.

### Frequency scan

Sweeps ten common sub-GHz bands and draws a bar per band from its signal strength. Press the remote
during the sweep: its band rises above the rest and is highlighted as the **peak**, with the frequency
and dBm shown. **Use peak** sets that band as the Read / Replay frequency and jumps there to capture.

### Saved signals

Browses the **/mantis/subghz** library written by Save. Pick a row, then **Replay** sends it (the edge
list is pushed back to the C5 first) or **Delete** removes the file. Each signal is a small text file,
`<name>.sub`: the frequency, then the raw on/off timings.

## How it works

The CC1101 receives on one frequency, 433.92 MHz at start, and puts the demodulated on/off signal (OOK)
on its GDO0 pin. A capture is the list of pulse and pause times, up to 2048, ending at the first pause
longer than about 15 ms. Very short glitches from the demodulator are merged out before decoding. To
name the signal the tool builds a histogram of the edge widths, takes the shortest well-populated width
as the base time, finds the two long sync pauses, and decodes the one clean frame between them; if it
matches the EV1527 or PT2262 fixed-code family it shows the code and its bit count. A capture that does
not match is still kept and replayed as raw timings.

The capture lives on the C5. The screens on the S3 read its state and, for Save and for replaying a
saved signal, move the raw edge list across the board-to-board link in chunks. The capture is kept in
memory until the next Listen, or a restart, replaces it.

## Command `subghz`

The same radio is reachable from the C5 console, useful on the bench.

| Command | What it does |
|---------|--------------|
| `subghz` | State of the radio, frequency, size of the last capture, signal now |
| `subghz freq <MHz>` | Sets the frequency, 300 to 928 MHz |
| `subghz rssi` | Signal strength on the current frequency |
| `subghz learn [ms]` | Waits for a remote (5000 ms if not given) and captures it |
| `subghz send` | Replays the last capture, three times |
| `subghz send <hex> <bits>` | Sends a fixed code, five times |
| `subghz dump` | Prints the last capture as times in microseconds |
| `subghz probe [n]` | Reads the chip `n` times (default 8) to confirm that it answers |
| `subghz pins` | Looks for shorts between the pins of the CC1101 and the bus |
| `subghz bus` | Checks the shared MISO line with every radio deselected |

## Limits

- **OOK only**, the modulation of simple remotes. FSK remotes are not read.
- **Fixed codes only.** Remotes with a rolling code, such as car keys and most recent gates, change the
  code at every press: a replay does not open them, and Mantis does not try to get around it.
- **The module is for 433 MHz.** The command accepts 300 to 928 MHz, but the E07-M1101D and its antenna
  are made for 433 MHz: far from there it hears and sends little. Use the 433 MHz antenna, not a 2.4 GHz
  Wi-Fi one - the wrong antenna barely receives.
- It shares the SPI bus, so it does not run together with the [wired Ethernet](ethernet.md) or the
  [nRF24 tools](nrf24.md).
