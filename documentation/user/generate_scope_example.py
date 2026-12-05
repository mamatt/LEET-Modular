#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LEET-Modular - render a mock 240x240 TFT screen for the user guide
("screen & navigation" section, oscilloscope example).

Reproduces the firmware layout (lib/menu.cpp + the generic pot / I/O
readout in main.cpp): mode logo on top, sub-mode line, scope frame with
the two traces (cyan = IN 1, purple = output x2), pot / input readout
lines at the bottom, in the firmware's colors (src/res/colors.h).

Usage (from this directory):
    .venv/bin/python generate_scope_example.py

Output:
    waveforms/screen-example.png   (240x240)

Dependencies: Pillow (see .venv)
"""

import math
import os

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "waveforms", "screen-example.png")

# firmware colors (src/res/colors.h, RGB565 values shown as 8-bit)
BLACK = (16, 16, 18)
WHITE = (240, 240, 240)
CYAN = (0, 255, 255)       # main1Color / chan0
PURPLE = (255, 0, 255)     # main2Color / chan1
PINK = (255, 51, 153)      # potUpperRightColor
YELLOW = (255, 204, 51)    # potLowerLeftColor
BLUE = (0, 153, 255)       # potLowerRightColor
GREEN = (0, 255, 0)        # in1Color / in2Color
VCO_BLUE = (46, 58, 220)   # vcoColor, lightened a bit for the mock logo

W, H = 240, 240
CHAR = 8                   # font width in px (firmware 8px font)


def text(draw, s, x, y, col):
    draw.text((x, y), s, fill=col, font=FONT)


def main():
    global FONT
    try:
        FONT = ImageFont.load_default(size=8)
    except TypeError:                      # old Pillow
        FONT = ImageFont.load_default()

    img = Image.new("RGB", (W, H), BLACK)
    d = ImageDraw.Draw(img)

    # ---- logo line (y 0..59): mode name in the mode color ---------------
    d.rectangle([0, 0, 239, 59], outline=(40, 40, 46))
    name = "VCO"
    nw = len(name) * CHAR
    text(d, name, (W - nw) // 2, 22, VCO_BLUE)

    # ---- sub-mode line (y 60..79) ----------------------------------------
    text(d, "Sub", 2, 66, CYAN)
    sub = "square fm"
    text(d, sub, 80 + (16 - len(sub)) * CHAR - 2, 66, VCO_BLUE)

    # ---- scope (frame y 86..165, traces y 96..159, center 128) -----------
    d.rectangle([0, 86, 239, 165], outline=WHITE)
    mid = (96 + 159) // 2

    def plot(fn, col, amp):
        pts = []
        for x in range(0, 240, 2):
            y = int(mid - fn(x / 240.0 * 4.0) * amp)
            pts.append((x, max(97, min(164, y))))
        d.line(pts, fill=col, width=2)

    # cyan trace: IN 1 = a gate-like square CV (real time)
    def gate(t):
        p = t % 1.0
        return 0.75 if p < 0.55 else -0.25
    plot(gate, CYAN, 28)

    # purple trace: module output (square, amplified 2x on the scope)
    def sq(t):
        p = t % 1.0
        return 0.9 if p < 0.5 else -0.9
    plot(sq, PURPLE, 28)

    # ---- readout lines (y 180 / 200 / 220) -------------------------------
    text(d, "Freq : 440Hz", 0, 184, WHITE)
    text(d, "Note :", 130, 184, PINK)
    text(d, "2048", 194, 184, PINK)

    text(d, "Octv :", 0, 204, YELLOW)
    text(d, "2048", 64, 204, YELLOW)
    text(d, "Levl :", 130, 204, BLUE)
    text(d, "2048", 194, 204, BLUE)

    text(d, "In 0 : 2048", 0, 224, GREEN)
    text(d, "In 1 : 3000", 130, 224, GREEN)

    img.save(OUT)
    print("wrote %s" % os.path.relpath(OUT, HERE))


if __name__ == "__main__":
    main()
