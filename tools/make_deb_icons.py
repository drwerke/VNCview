#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
# Sizes and method from OpenTerminal's tools/make_icon.py.
"""Icons of the Cydia package, into res/deb/ (needs Pillow).

iOS 6 does not round the icons of apps in /Applications: corners and shadow go into the files, with the sizes of the
system apps. The .ipa keeps the square icons of res/ (iOS rounds those of user apps).
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
from make_assets import DARK, OUT, icon  # noqa: E402  (same artwork as the .ipa)

#        name                canvas      body  position radius shadow
ICONS = (("Icon", (59, 60), 57, (1, 0), 10, 1), ("Icon@2x", (118, 120), 114, (2, 1), 20, 2),
         ("Icon-72", (74, 76), 72, (1, 1), 12.6, 1), ("Icon-72@2x", (148, 152), 144, (2, 2), 25.2, 2),
         ("Icon-Small", (29, 29), 29, (0, 0), 5, 0), ("Icon-Small@2x", (58, 58), 58, (0, 0), 10, 0),
         ("Icon-Small-50", (50, 50), 48, (1, 1), 8.4, 0), ("Icon-Small-50@2x", (100, 100), 96, (2, 2), 16.8, 0))


def rounded(canvas, body, at, radius, shadow):
    k = 8                                   # edges computed at 8 times the size
    mask = Image.new("L", (canvas[0] * k, canvas[1] * k), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        [at[0] * k, at[1] * k, (at[0] + body) * k - 1, (at[1] + body) * k - 1], radius=radius * k, fill=255)
    result = Image.new("RGBA", canvas, (0, 0, 0, 0))
    if shadow:
        dark = Image.new("L", mask.size, 0)
        dark.paste(mask, (0, int(1.2 * shadow * k)))
        dark = dark.filter(ImageFilter.GaussianBlur(0.8 * shadow * k)).point(lambda v: v * 55 // 100)
        result.putalpha(dark.resize(canvas, Image.BOX))
    face = Image.new("RGBA", canvas, DARK + (0,))
    face.paste(icon(body), at)
    face.putalpha(mask.resize(canvas, Image.BOX))
    return Image.alpha_composite(result, face)


def main():
    out = os.path.join(OUT, "deb")
    os.makedirs(out, exist_ok=True)
    for name, *geometry in ICONS:
        rounded(*geometry).save(os.path.join(out, name + ".png"), optimize=True)


if __name__ == "__main__":
    main()
