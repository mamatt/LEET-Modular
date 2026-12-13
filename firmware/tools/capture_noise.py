#!/usr/bin/env python3
"""Capture dédiée du bruit de silence (IN1 court-circuité à 0 V).

Méthode : rack + USB, short sur IN1, pas de loopback, pas de carte son.
Calcul le rms (métrique headline du sifflement) + le spectre PSD (raies de
commutation ?) et sauvegarde les données brutes + métriques en JSON.

Usage:
    python3 capture_noise.py --port /dev/ttyACM0 --tag avant
    python3 capture_noise.py --port /dev/ttyACM0 --tag apres_12v --seconds 6
"""
import argparse
import json
import os
import sys
from datetime import datetime

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from usbaudio_test import (Card, CardError, MID, LSB_PER_V, FS,
                           safe_capture, noise_metrics)


def main():
    ap = argparse.ArgumentParser(description="Capture du bruit de silence IN1")
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--tag", default="noise",
                    help="étiquette de la capture (ex: avant, apres_12v)")
    ap.add_argument("--seconds", type=float, default=4.0)
    ap.add_argument("--fs", type=int, default=FS,
                    help="taux d'échantillonnage du firmware (défaut 48000 ; "
                         "22222 pour UA.1.0.12)")
    ap.add_argument("--out-dir", default=None)
    args = ap.parse_args()

    outdir = args.out_dir or os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                          "reports")
    os.makedirs(outdir, exist_ok=True)

    card = Card(args.port)
    try:
        fw = card.cmd("ID")
        print(f"Firmware : {fw}")
        print(f"\n>>> IN1 court-circuité (0 V) ? Capture de {args.seconds:.1f} s de silence...")
        raw = safe_capture(card, "S", seconds=args.seconds, fs=args.fs)
        x_v = (raw - MID) / LSB_PER_V            # volts
        m = noise_metrics(x_v, args.fs)

        rms_mv = m["rms"] * 1000
        off_mv = m["offset"] * 1000
        pp_mv = m["pp"] * 1000

        # Top raies du spectre (hors DC)
        f, psd = m["freqs"], m["psd"]
        mask = f > 20
        order = np.argsort(psd[mask])[::-1]
        idx = np.where(mask)[0]
        peaks = [(float(f[idx[k]]), float(psd[idx[k]])) for k in order[:8]]

        print(f"\n== Bruit de silence IN1 ({args.tag}) ==")
        print(f"  offset : {off_mv:+.2f} mV")
        print(f"  rms    : {rms_mv:.3f} mV   <-- métrique headline")
        print(f"  p-p    : {pp_mv:.2f} mV")
        print(f"  échantillons : {len(raw)}")
        print("  Top raies PSD (Hz, densité V²/Hz) :")
        for (freq, dens) in peaks:
            print(f"    {freq:9.1f} Hz   {dens:.3e}")

        # sauvegarde
        ts = datetime.now().strftime("%Y%m%d_%H%M%S")
        base = os.path.join(outdir, f"noise_{args.tag}_{ts}")
        np.savez(base + ".npz", raw=raw, freqs=f, psd=psd)
        meta = {
            "tag": args.tag,
            "date": datetime.now().isoformat(timespec="seconds"),
            "firmware": fw,
            "port": args.port,
            "seconds": args.seconds,
            "fs": FS,
            "offset_mV": off_mv,
            "rms_mV": rms_mv,
            "pp_mV": pp_mv,
            "peaks": peaks,
            "npz": base + ".npz",
        }
        with open(base + ".json", "w") as fh:
            json.dump(meta, fh, indent=2)
        print(f"\nSauvegardé : {base}.json / .npz")
    finally:
        card.close()


if __name__ == "__main__":
    main()
