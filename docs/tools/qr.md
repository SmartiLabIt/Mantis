[Home](../../README.md) · [Documentation](../README.md)

# qr - show a QR code on the screen

Shows a QR code on the display for any text: a URL to share, a Wi-Fi join string, a short handoff
note. Set the text on the console; the **QR code** screen draws it. Source:
[`src/tools/qrcode/`](../../src/tools/qrcode/).

## How it works

The tool holds the text; the screen draws it with the display library's built-in QR renderer
(LovyanGFX), which picks the smallest QR version that fits the text and draws the quiet-zone margin.
Nothing but the display is needed.

## Command `qr`

| Command | What it does |
|---------|--------------|
| `qr <text>` | Sets the text to show (arguments are joined, so spaces work) |
| `qr` | Shows the current text |

```
mantis> qr https://github.com/SmartiLabIt/Mantis
  QR set - open the QR screen (System -> Utilities) to show "https://github.com/SmartiLabIt/Mantis"
```

To share a Wi-Fi network you own, use the standard join string:

```
mantis> qr WIFI:T:WPA;S:MyNetwork;P:mypassword;;
```

## Screen

**QR code**, in the **Utilities** interface. It shows the current QR with the text as a caption; scan
it with a phone. It starts on a default (the SmartiLab link) until a text is set.

## Notes

Only share a Wi-Fi password for a network you own. See [responsible use](../responsible-use.md).
