#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LEET-Modular - render a mock 240x240 TFT screen for the user guide
("screen & navigation" section, oscilloscope example).

Reproduces the firmware layout (lib/menu.cpp + the generic pot / I/O
readout in main.cpp): mode logo on top (real logo bitmap from
firmware/tools/in-vco.png, tinted with the mode color), sub-mode line,
scope frame with the two traces (green = IN 1, purple = output x2),
pot / input readout lines at the bottom as small value bars (the
firmware drawValueBar), in the firmware's colors (src/res/colors.h).

Rendered at 2x (480x480) with a 16 px font so the labels stay legible
when the image is printed large in the PDF.

Usage (from this directory):
    .venv/bin/python generate_scope_example.py

Output:
    waveforms/screen-example.png   (480x480)

Dependencies: Pillow, numpy (see .venv)
"""

import os

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "waveforms", "screen-example.png")
VCO_LOGO = os.path.join(HERE, "..", "..", "firmware", "tools", "in-vco.png")

# firmware colors (src/res/colors.h, RGB565 values shown as 8-bit)
BLACK = (16, 16, 18)
WHITE = (240, 240, 240)
CYAN = (0, 255, 255)       # main1Color (Sub indicator)
PURPLE = (255, 0, 255)     # main2Color / chan1
PINK = (255, 51, 153)      # potUpperRightColor
YELLOW = (255, 204, 51)    # potLowerLeftColor
BLUE = (0, 153, 255)       # potLowerRightColor
GREEN = (0, 255, 0)        # in1Color / in2Color
VCO_BLUE = (46, 58, 220)   # vcoColor, lightened a bit for the mock logo

S = 3                       # supersampling factor (3x: big labels in the PDF)
W, H = 240 * S, 240 * S
CHAR = 8 * S                # font width in px (firmware 8px font)


def text(draw, s, x, y, col):
    draw.text((x, y), s, fill=col, font=FONT)


def bar(draw, x, y, val, col):
    """Small value bar, mirrors the firmware drawValueBar() (main.cpp):
    40x16 cell, 36x10 dark track, colored fill, 2px white marker."""
    w, h = 36 * S, 10 * S
    track = (64, 64, 64)
    draw.rectangle([x, y + 3 * S, x + w, y + 3 * S + h], fill=track)
    fw = val * w // 4095
    if fw:
        draw.rectangle([x, y + 3 * S, x + fw - 1, y + 3 * S + h], fill=col)
    xm = x + val * w // 4095
    draw.rectangle([xm, y + 1 * S, xm + 2 * S - 1, y + 1 * S + h + 4 * S - 1],
                   fill=WHITE)


def main():
    global FONT
    try:
        FONT = ImageFont.load_default(size=11 * S)
    except TypeError:                      # old Pillow
        FONT = ImageFont.load_default()

    img = Image.new("RGB", (W, H), BLACK)
    d = ImageDraw.Draw(img)

    # ---- logo line (y 0..59): the real VCO logo, tinted with vcoColor ---
    logo = Image.open(VCO_LOGO).convert("RGB")
    la = np.array(logo)
    mask = la.sum(axis=2) > 60             # non-black pixels
    la[mask] = VCO_BLUE
    img.paste(Image.fromarray(la).resize((W, 60 * S)), (0, 0))

    # ---- sub-mode line (y 60..79) ----------------------------------------
    text(d, "Sub", 2 * S, 66 * S, CYAN)
    sub = "square fm"
    text(d, sub, 80 * S + (16 - len(sub)) * CHAR - 2 * S, 66 * S, VCO_BLUE)

    # ---- scope (frame y 86..165, traces y 96..159, center 128) -----------
    d.rectangle([0, 86 * S, 239 * S, 165 * S], outline=WHITE, width=2)
    mid = (96 + 159) // 2 * S

    def plot(fn, col, amp):
        pts = []
        for x in range(0, W, 2 * S):
            y = int(mid - fn(x / W * 4.0) * amp * S)
            pts.append((x, max(97 * S, min(164 * S, y))))
        d.line(pts, fill=col, width=2 * S)

    # green trace: IN 1 = a gate-like square CV (real time)
    def gate(t):
        p = t % 1.0
        return 0.75 if p < 0.55 else -0.25
    plot(gate, GREEN, 28)

    # purple trace: module output (square, amplified 2x on the scope)
    def sq(t):
        p = t % 1.0
        return 0.9 if p < 0.5 else -0.9
    plot(sq, PURPLE, 28)

    # ---- readout lines (y 180 / 200 / 220) -------------------------------
    # pots / inputs are shown as small value bars (firmware drawValueBar)
    text(d, "Freq : 440Hz", 0, 184 * S, WHITE)
    text(d, "Note :", 130 * S, 184 * S, PINK)
    bar(d, 194 * S, 180 * S, 2048, PINK)

    text(d, "Octv :", 0, 204 * S, YELLOW)
    bar(d, 64 * S, 200 * S, 1024, YELLOW)
    text(d, "Levl :", 130 * S, 204 * S, BLUE)
    bar(d, 194 * S, 200 * S, 3000, BLUE)

    text(d, "In 0 :", 0, 224 * S, GREEN)
    bar(d, 64 * S, 220 * S, 2048, GREEN)
    text(d, "In 1 :", 130 * S, 224 * S, GREEN)
    bar(d, 194 * S, 220 * S, 3000, GREEN)

    img.save(OUT)
    print("wrote %s" % os.path.relpath(OUT, HERE))


if __name__ == "__main__":
    main()
