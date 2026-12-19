#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LEET-Modular - generate small waveform illustration images for the user guide.

Renders one period (or a few) of each VCO shape as a small PNG, in the
firmware's scope trace colors, on a black background (like the TFT screen).

Usage (from this directory):
    .venv/bin/python generate_waveforms.py

Outputs (in ./waveforms/):
    vco-sine.png      vco-square.png    vco-saw.png       vco-triangle.png
    vco-reverse-saw.png   vco-morph.png
    lfo-sine.png      lfo-square.png    lfo-saw.png       lfo-triangle.png
    lfo-morph.png     lfo-random.png

Dependencies: numpy, Pillow (see .venv)
"""

import math
import os

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(HERE, "waveforms")

# firmware scope theme (src/res/colors.h)
PURPLE = (255, 0, 255)    # chan1Color / main2Color (module output)
BLACK = (10, 10, 12)
GRID = (40, 40, 46)       # faint reference lines

W, H = 220, 110          # pixels, ~2:1 like a scope window
CYCLES = 2.0             # periods drawn
AMP = 0.42               # amplitude as fraction of half-height (headroom)


def wave_saw(x):
    """x in [0,1) -> 0..1 rising saw (firmware morph shape = 65535)."""
    return x


def wave_reverse_saw(x):
    return 1.0 - x


def wave_triangle(x):
    """x in [0,1) -> triangle 0..1 (firmware morph shape = 32768)."""
    return 2.0 * x if x < 0.5 else 2.0 - 2.0 * x


def wave_sine(x):
    return 0.5 - 0.5 * math.cos(2.0 * math.pi * x)  # starts at 0, like the osc


def wave_random(x):
    """Sample & hold: one fixed level per period (firmware random sub-mode)."""
    import random as _r
    rng = _r.Random(1337)  # deterministic, same picture every run
    period = int(x)
    # per-period levels, precomputed lazily
    if not hasattr(wave_random, "levels"):
        wave_random.levels = [0.5 + 0.42 * (rng.random() * 2 - 1) for _ in range(8)]
    return wave_random.levels[period % 8]


def wave_square(x):
    return 0.0 if x < 0.5 else 1.0


def render(wave, out, cycles=CYCLES, wave2=None):
    """wave(x) and optionally wave2(x) in [0,1); draws two overlaid traces
    (used for the morph illustration)."""
    n = W
    xs = np.arange(n)
    img = Image.new("RGB", (W, H), BLACK)
    d = ImageDraw.Draw(img)
    # faint grid: center line + top/bottom
    for y in (H // 2, 6, H - 7):
        d.line([(2, y), (W - 3, y)], fill=GRID)

    def plot(f, color):
        pts = []
        for i, x in enumerate(xs):
            v = f((i / n * cycles) % 1.0)
            y = int(H / 2 - (v - 0.5) * 2 * AMP * (H / 2))
            pts.append((i, y))
        d.line(pts, fill=color, width=2)

    plot(wave, PURPLE)
    if wave2 is not None:
        plot(wave2, PURPLE)
    img.save(out)
    print("wrote %s" % os.path.basename(out))


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    render(wave_sine, os.path.join(OUT_DIR, "vco-sine.png"))
    render(wave_square, os.path.join(OUT_DIR, "vco-square.png"))
    render(wave_saw, os.path.join(OUT_DIR, "vco-saw.png"))
    render(wave_reverse_saw, os.path.join(OUT_DIR, "vco-reverse-saw.png"))
    render(wave_triangle, os.path.join(OUT_DIR, "vco-triangle.png"))
    # morph: reverse saw + saw superimposed (the tri-morph endpoints)
    render(wave_reverse_saw, os.path.join(OUT_DIR, "vco-morph.png"), wave2=wave_saw)
    # LFO: same shapes (its own integer core) + random (sample & hold)
    render(wave_sine, os.path.join(OUT_DIR, "lfo-sine.png"))
    render(wave_square, os.path.join(OUT_DIR, "lfo-square.png"))
    render(wave_saw, os.path.join(OUT_DIR, "lfo-saw.png"))
    render(wave_triangle, os.path.join(OUT_DIR, "lfo-triangle.png"))
    render(wave_reverse_saw, os.path.join(OUT_DIR, "lfo-morph.png"), wave2=wave_saw)
    render(wave_random, os.path.join(OUT_DIR, "lfo-random.png"), cycles=4.0)


if __name__ == "__main__":
    main()
