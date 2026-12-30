#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
"""Icons, launch images and README artwork, drawn from scratch with Pillow: a monitor with a "V" and a remote pointer.

Output in res/. Original artwork, no third-party images or fonts.
"""
import os
from PIL import Image, ImageDraw

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "res")
TOP, BOTTOM = (16, 38, 92), (14, 138, 140)     # deep blue -> teal
DARK = (14, 18, 28)
SS = 4                                          # supersampling


def gradient(size, top, bottom):
    col = Image.new("RGB", (1, size))
    for y in range(size):
        t = y / max(1, size - 1)
        col.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return col.resize((size, size))


def emblem(size):
    """Monitor, "V" and pointer on a transparent square."""
    S = size * SS
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    u = lambda *v: [round(x * S / 100.0) for x in v]
    d.rounded_rectangle(u(4, 12, 96, 76), radius=u(8)[0], fill=(232, 240, 246, 255))
    d.rounded_rectangle(u(10, 18, 90, 70), radius=u(3)[0], fill=DARK + (255,))
    d.polygon([tuple(u(42, 76)), tuple(u(58, 76)), tuple(u(62, 87)), tuple(u(38, 87))], fill=(190, 204, 216, 255))
    d.rounded_rectangle(u(28, 85, 72, 91), radius=u(3)[0], fill=(232, 240, 246, 255))
    v = [(24, 27), (35, 27), (44, 50), (53, 27), (64, 27), (49, 62), (39, 62)]
    d.polygon([tuple(u(*p)) for p in v], fill=(64, 224, 208, 255))
    arrow = [(62, 40), (62, 69), (69, 62), (74, 73), (80, 70), (75, 60), (84, 60)]
    pts = [tuple(u(*p)) for p in arrow]
    d.line(pts + pts[:2], fill=DARK + (255,), width=u(4)[0], joint="curve")
    d.polygon(pts, fill=(255, 255, 255, 255))
    return im.resize((size, size), Image.LANCZOS)


def icon(size):
    im = gradient(size, TOP, BOTTOM)
    e = emblem(round(size * 0.84))
    o = (size - e.width) // 2
    im.paste(e, (o, o), e)
    return im


def launch(w, h, scale):
    im = Image.new("RGB", (w, h), DARK)
    e = emblem(112 * scale)
    e.putalpha(e.getchannel("A").point(lambda a: a * 30 // 100))
    im.paste(e, ((w - e.width) // 2, (h - e.height) // 2), e)
    return im


def save(im, name):
    im.save(os.path.join(OUT, name + ".png"), optimize=True)


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, size in (("Icon", 57), ("Icon@2x", 114), ("Icon-72", 72), ("Icon-72@2x", 144), ("Icon-Small", 29),
                       ("Icon-Small@2x", 58), ("Icon-Small-50", 50), ("Icon-Small-50@2x", 100), ("artwork", 512)):
        save(icon(size), name)
    # iPhone images include the status bar area, iPad (~ipad) images do not
    for name, w, h, scale in (("Default", 320, 480, 1), ("Default@2x", 640, 960, 2), ("Default-568h@2x", 640, 1136, 2),
                              ("Default-Portrait~ipad", 768, 1004, 1), ("Default-Portrait@2x~ipad", 1536, 2008, 2),
                              ("Default-Landscape~ipad", 1024, 748, 1), ("Default-Landscape@2x~ipad", 2048, 1496, 2)):
        save(launch(w, h, scale), name)


if __name__ == "__main__":
    main()
