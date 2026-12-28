"""Generates the README banners, assets/brand/banner-dark.svg and banner-light.svg.

"MANTIS", the logo and "by SmartiLab", as in the splash screen of the device, on a transparent
background. The text is converted to vector paths, so the brand font (Audiowide, SIL Open Font
License 1.1, assets/fonts/) shows the same everywhere, also where fonts cannot be loaded, as on
GitHub. GitHub picks the dark or light banner from the theme of the reader.

Colours: the green of the Mantis logo, the text and accent colours of smartilab.it.

Needs fontTools:  pip install fonttools      usage:  python tools/assets/make_banner.py

SPDX-License-Identifier: GPL-3.0-only
Copyright (C) 2026 SmartiLab
"""
import re
from pathlib import Path

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[2]
FONT = ROOT / "assets" / "fonts" / "Audiowide-Regular.ttf"
LOGO = ROOT / "assets" / "logo" / "mantis.svg"
OUT = ROOT / "assets" / "brand"

WIDTH, HEIGHT = 420, 326
LETTER_SPACING = 0.02  # of the font size, as on smartilab.it

THEMES = {
    # Text and accent of smartilab.it; the logo body light/dark with the two radio signals in the
    # brand green and cyan - the two radios of the two-board design (dark / light theme).
    # The dark banner can end up on a white page too (browser in dark mode, GitHub in light): its grey
    # reads on both.
    "dark": {"mantis": "#BBFA15", "text": "#9AA8BA", "accent": "#22D3EE",
             "logoBody": "#9AA8BA", "sigL": "#BBFA15", "sigR": "#22D3EE"},
    "light": {"mantis": "#557A00", "text": "#0F1A2A", "accent": "#0891B2",
              "logoBody": "#0F1A2A", "sigL": "#557A00", "sigR": "#0891B2"},
}


def split_logo(d):
    """Split the logo path into (body, left-signal, right-signal): the two radio-wave arcs at the top
    of the mark, left and right, and the mantis body below."""
    body, left, right = [], [], []
    for p in re.findall(r"M[^Z]*Z", d):
        m = re.match(r"M(-?\d+\.?\d*) (-?\d+\.?\d*)", p)
        x0, y0 = float(m.group(1)), float(m.group(2))
        if y0 < 400:  # the radio-wave arcs sit at the top
            (left if x0 < 566 else right).append(p)
        else:
            body.append(p)
    return "".join(body), "".join(left), "".join(right)


class TextPaths:
    def __init__(self, path):
        self.font = TTFont(path)
        self.glyphs = self.font.getGlyphSet()
        self.cmap = self.font.getBestCmap()
        self.upem = self.font["head"].unitsPerEm
        self.hmtx = self.font["hmtx"]

    def width(self, text, size):
        scale = size / self.upem
        adv = sum(self.hmtx[self.cmap[ord(c)]][0] * scale + LETTER_SPACING * size for c in text)
        return adv - LETTER_SPACING * size

    def path(self, text, size, x, baseline):
        """SVG path data of `text`, starting at x, on the baseline."""
        scale = size / self.upem
        pen = SVGPathPen(self.glyphs, ntos=lambda v: f"{v:.1f}".rstrip("0").rstrip("."))
        cursor = x
        for c in text:
            name = self.cmap[ord(c)]
            self.glyphs[name].draw(TransformPen(pen, (scale, 0, 0, -scale, cursor, baseline)))
            cursor += self.hmtx[name][0] * scale + LETTER_SPACING * size
        return pen.getCommands()


def main():
    text = TextPaths(FONT)
    logo_svg = LOGO.read_text(encoding="utf-8")
    logo_box = [float(v) for v in re.search(r'viewBox="([^"]+)"', logo_svg).group(1).split()]
    logo_d = re.search(r'\sd="([^"]+)"', logo_svg).group(1)

    title_size, by_size, logo_size = 66, 27, 176
    title_w = text.width("MANTIS", title_size)
    by_w = text.width("by ", by_size)
    name_w = text.width("SmartiLab", by_size)
    by_x = (WIDTH - (by_w + name_w)) / 2
    logo_scale = logo_size / logo_box[2]
    body_d, left_d, right_d = split_logo(logo_d)

    OUT.mkdir(parents=True, exist_ok=True)
    for theme, colors in THEMES.items():
        svg = "\n".join([
            f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {WIDTH} {HEIGHT}" '
            f'width="{WIDTH}" height="{HEIGHT}" role="img" aria-label="Mantis by SmartiLab">',
            "  <title>Mantis by SmartiLab</title>",
            f'  <path fill="{colors["mantis"]}" d="{text.path("MANTIS", title_size, (WIDTH - title_w) / 2, 66)}"/>',
            f'  <g transform="translate({(WIDTH - logo_size) / 2:.1f} 92) scale({logo_scale:.6f})">',
            f'    <path fill="{colors["logoBody"]}" fill-rule="evenodd" d="{body_d}"/>',
            f'    <path fill="{colors["sigL"]}" fill-rule="evenodd" d="{left_d}"/>',
            f'    <path fill="{colors["sigR"]}" fill-rule="evenodd" d="{right_d}"/>',
            f'  </g>',
            f'  <path fill="{colors["text"]}" d="{text.path("by ", by_size, by_x, 312)}"/>',
            f'  <path fill="{colors["accent"]}" d="{text.path("SmartiLab", by_size, by_x + by_w + LETTER_SPACING * by_size, 312)}"/>',
            "</svg>",
            "",
        ])
        path = OUT / f"banner-{theme}.svg"
        path.write_text(svg, encoding="utf-8", newline="\n")
        print(f"wrote {path.relative_to(ROOT)} ({len(svg)} bytes)")


if __name__ == "__main__":
    main()
