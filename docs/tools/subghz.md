# subghz - sub-GHz remotes (CC1101)

> **Transmits.** Replay only remotes that you own: your gate, your garage, your doorbell. Read
> [Responsible use](../responsible-use.md) first.

Listens below 1 GHz with a CC1101, captures the signal of a simple remote and sends it back. Needs a
CC1101 on SPI. On Mantis the radio is on the ESP32-C5, on the SPI backbone it shares with the W5500 and
the nRF24 (see the [wiring map](../hardware/wiring.md#cc1101-433-mhz)). Source:
[`src/tools/subghz/`](../../src/tools/subghz/); the decoding is in
[`lib/MantisCore/src/mantis_subghz`](../../lib/MantisCore/src/), with host tests
([`test/test_subghz`](../../test/test_subghz/)); the radio access is in
[`src/drivers/cc1101_radio`](../../src/drivers/).

> **Status: in development.** The tool works from the console of the C5 and is being validated on the
> bench. The **Sub-GHz** entry in the menu of the S3 is still a placeholder.

## How it works

The CC1101 receives on one frequency, 433.92 MHz at start, and puts the demodulated on/off signal (OOK)
on its GDO0 pin. `learn` records it as a list of pulse and pause times, up to 512, and stops at the
first pause longer than 15 ms. If the list is a fixed code of the EV1527 or PT2262 family, the tool also
shows the code and its number of bits. `send` puts the same list back on the air.

The capture is kept in memory: the next `learn`, or a restart, replaces it.

## Command `subghz`

Run it on the console of the C5.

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
  are made for 433 MHz: far from there it hears and sends little.
- It shares the SPI bus, so it does not run together with the [wired Ethernet](ethernet.md) or the
  [nRF24 tools](nrf24.md).
