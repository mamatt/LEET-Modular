#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
usbaudio_loopback.py — LEET-Modular: cycle complet de mesure en LOOPBACK seul.

Pas de carte son : la carte génère (G/V/S) sur OUT0/OUT1, un câble relie la
sortie à IN1, et la carte stream les échantillons ADC sur USB.

Le cycle est découpé en ÉTAPES (chaque étape = un câblage différent).
Entre deux étapes, l'opérateur recâble, puis relance l'étape suivante.
Les résultats s'accumulent dans un dossier de travail (--workdir,
mesure_<step>.json), la dernière étape (finalize) agrège, verdicts,
compensation, gravure W + vérif R, PDF, JSON, CSV flotte.

Étapes :
  lb_out0    OUT0 -> IN1 : offset + gain round-trip (V 0 / +500 / -500 mV)
  lb_out1    OUT1 -> IN1 : idem
  tones      OUT0 -> IN1 : tons 100 Hz / 1 kHz / 10 kHz + carré 1 kHz
                   (planéité, THD, SNR, bruit de silence = métrique headline)
  in1_short  IN1 short tip<->ring : offset IN1 (sain ~ 0 mV ; un écart de
                   plusieurs centaines de mV = état dégradé contact/thermique)
  finalize   agrège + verdicts + compensation + W + R + PDF + JSON + CSV

Hypothèses / limites (identiques à usbaudio_test.py) :
  - 2048 LSB = 0 V, 192 LSB/V.
  - La boucle donne le PRODUIT gain_OUT x gain_IN : sans référence absolue,
    la part OUT vs IN reste indissociable. Le gain round-trip relatif est
    stocké dans la compensation (source notée) et sert au classement flotte.
  - IN0 non mesurable en mode USB (PA0 = D+) : compensation copiée d'IN1.
  - Offset IN1 au short tip<->ring : ~ 0 mV sur une carte saine (le
    front-end est centré sur 0 V). Les -353 mV initialement mesurés
    provenaient d'un état dégradé (contact/thermique). Le check est fait
    autour de 0.

Usage :
  python3 usbaudio_loopback.py --port /dev/ttyACM0 --card-id C1 --step lb_out0
  options : --quick, --no-write, --dbfs (def -20), --workdir
"""

import argparse
import datetime
import json
import os
import sys

import numpy as np

from usbaudio_test import (
    Card, CardError, FS, MID, LSB_PER_V, NOM_GAIN_IN, GAIN_SCALE,
    safe_capture, measure_loopback, measure_loopback_tones, measure_in1_offset,
    pack_cal_page, parse_cal_reply,
    _plot_tone, _plot_psd, _fmt,
)

# offset IN1 attendu au short tip<->ring.
# -353 mV était la valeur mesurée sur C1 en état DÉGRADÉ (contact/thermique).
# Une carte saine (C1 après MT.1.2.0, C2 stabilisée) lit ~0 mV au short :
# le front-end est centré sur 0 V. Un écart de plusieurs centaines de mV
# est le symptôme d'un état dégradé, pas une référence.
IN1_SHORT_OFFSET_mV = 0.0

# seuils bruit de silence (mesures 2026-12-13 : sain 4-15 mV BLK off,
# état dégradé contact ~35 mV)
NOISE_WARN_mV = 20.0
NOISE_FAIL_mV = 30.0

TH = {
    "lb_offset_mV": (50.0, 200.0),
    "lb_gain_pct":  (5.0, 15.0),
    "thd_pct":      (1.0, 5.0),
    # SNR loopback (sans référence) : structurellement plus bas que en
    # référence carte-son (bruit carte + câble patch)
    "snr_db":       (40.0, 30.0),
    "resp_db":      (3.0, 8.0),
    "sq_thd_pct":   (3.0, 10.0),
    "sq_overshoot": (10.0, 25.0),
    "in1_offset_mV": (50.0, 150.0),   # écart à IN1_SHORT_OFFSET_mV
}

HINTS = {
    "lb_offset": "référence DAC / polarisation op-amp de sortie (TL072)",
    "lb_gain":   "résistances 100k/100k (tolérance) ou op-amp de sortie",
    "thd":       "op-amp de sortie (saturation, alimentation)",
    "snr":       "alimentation (MP1584) / découplage / masse",
    "resp":      "bande passante op-amp / filtre de sortie",
    "sq_thd":    "op-amp de sortie (linéarité)",
    "sq_overshoot": "op-amp de sortie (stabilité, compensation de phase)",
    "in1_offset": "polarisation entrée (10k, diodes) / op-amp d'entrée / ADC",
    "noise":     "contact connecteur PCB / rails rack (débrancher-rebrancher), "
                 "backlight (B 0), blindage entrée",
}

STEPS = ("lb_out0", "lb_out1", "tones", "in1_short", "finalize")


def _verdict(val, warn, fail, lower_is_bad=False):
    if lower_is_bad:
        return "PASS" if val >= warn else ("WARN" if val >= fail else "FAIL")
    a = abs(val)   # les offsets sont des écarts signés : le verdict porte sur |écart|
    return "PASS" if a <= warn else ("WARN" if a <= fail else "FAIL")


def wd_path(workdir, name):
    return os.path.join(workdir, name)


def _json_default(o):
    if isinstance(o, np.ndarray):
        return o.tolist()
    if isinstance(o, np.floating):
        return float(o)
    if isinstance(o, np.integer):
        return int(o)
    raise TypeError(f"non sérialisable : {type(o)}")


def save_step(workdir, step, data, meta):
    with open(wd_path(workdir, f"measure_{step}.json"), "w") as f:
        json.dump({"step": step, "meta": meta, "data": data}, f, indent=2,
                  default=_json_default)
    print(f"  (étape {step} sauvegardée : {wd_path(workdir, f'measure_{step}.json')})")


def load_step(workdir, step):
    p = wd_path(workdir, f"measure_{step}.json")
    if not os.path.exists(p):
        sys.exit(f"étape manquante : {p} — lancez d'abord --step {step}")
    with open(p) as f:
        return json.load(f)


def strip_arrays(d):
    """Retire les grands tableaux (formes d'onde, spectres) pour le JSON."""
    if isinstance(d, dict):
        return {k: strip_arrays(v) for k, v in d.items()
                if k not in ("wave", "freqs", "amp_spec", "psd")}
    if isinstance(d, list):
        return [strip_arrays(v) for v in d]
    return d


def run_step(card, step, args, workdir, meta):
    if step == "lb_out0":
        card.cmd("S")
        print(">> OUT0 -> IN1 : offset + gain round-trip")
        data = measure_loopback(card)
        save_step(workdir, step, data, meta)
        print(f"  offset {data['offset_mV']:+.1f} mV, "
              f"gain round-trip {data['gain_rel']:.4f} (1.0 = nominal)")

    elif step == "lb_out1":
        card.cmd("S")
        print(">> OUT1 -> IN1 : offset + gain round-trip")
        data = measure_loopback(card)
        save_step(workdir, step, data, meta)
        print(f"  offset {data['offset_mV']:+.1f} mV, "
              f"gain round-trip {data['gain_rel']:.4f} (1.0 = nominal)")

    elif step == "tones":
        card.cmd("S")
        print(">> OUT0 -> IN1 : tons + bruit de silence")
        data = measure_loopback_tones(card, args.dbfs, args.quick)
        # garder le PSD du silence (plotté dans le PDF) ; jeter les formes
        # d'onde (grands tableaux, non utilisés ensuite)
        for key, val in list(data.items()):
            if key == "silence":
                val.pop("wave", None)
            elif isinstance(val, dict):
                for k in ("wave", "freqs", "amp_spec"):
                    val.pop(k, None)
        save_step(workdir, step, data, meta)
        t1k = data["tone_1000"]
        print(f"  1 kHz : THD {t1k['thd_pct']:.3f} %, SNR {t1k['snr_db']:.1f} dB")
        print(f"  bruit silence : rms {data['silence']['rms']*1000:.2f} mV "
              f"(seuils {NOISE_WARN_mV:g} / {NOISE_FAIL_mV:g})")

    elif step == "in1_short":
        card.cmd("S")
        print(">> IN1 short tip<->ring : offset IN1")
        data = measure_in1_offset(card)
        save_step(workdir, step, data, meta)
        print(f"  offset {data['offset_mV']:+.1f} mV "
              f"(attendu ~ {IN1_SHORT_OFFSET_mV:g} mV)")

    elif step == "finalize":
        finalize(args, workdir, meta)
    else:
        sys.exit(f"étape inconnue : {step}")


def evaluate_loopback(results):
    checks = []

    def add(ch, metric, value, unit, warn, fail, nominal="0",
            lower_is_bad=False, hint_key=None):
        v = _verdict(value, warn, fail, lower_is_bad)
        limit = (f">= {warn:g} / {fail:g}" if lower_is_bad
                 else f"±{warn:g} / ±{fail:g}")
        checks.append({"channel": ch, "metric": metric, "value": value,
                       "unit": unit, "nominal": nominal, "limit": limit,
                       "verdict": v, "hint": HINTS.get(hint_key or "", "")})

    for ch in ("out0", "out1"):
        lb = results[ch]["loopback"]
        add(ch, "offset boucle", lb["offset_mV"], "mV",
            *TH["lb_offset_mV"], hint_key="lb_offset")
        add(ch, "gain boucle (round-trip)", (lb["gain_rel"] - 1) * 100, "%",
            *TH["lb_gain_pct"], nominal="1.0", hint_key="lb_gain")
    tn = results["out0"]["tones"]
    t1k = tn["tone_1000"]
    if t1k["no_signal"]:
        checks.append({"channel": "out0", "metric": "signal 1 kHz (boucle)",
                       "value": t1k["amp"], "unit": "V",
                       "nominal": f"{t1k['nominal_amp']:g}",
                       "limit": ">= 1 %", "verdict": "FAIL",
                       "hint": "voie morte : DAC ou op-amp de sortie"})
    else:
        add("out0", "THD 1 kHz", t1k["thd_pct"], "%", *TH["thd_pct"],
            nominal="< 1", hint_key="thd")
        add("out0", "SNR 1 kHz", t1k["snr_db"], "dB", *TH["snr_db"],
            nominal=">= 50", lower_is_bad=True, hint_key="snr")
        for f, key in ((100, "tone_100"), (10000, "tone_10000")):
            t = tn[key]
            if not t["no_signal"]:
                dev = 20 * np.log10(t["amp"] / t1k["amp"])
                add("out0", f"planéité {f} Hz", abs(dev), "dB", *TH["resp_db"],
                    nominal="0", hint_key="resp")
        sq = tn["square_1k"]
        if not sq["no_signal"]:
            add("out0", "THD carré (H paires)", sq["thd_even_pct"], "%",
                *TH["sq_thd_pct"], nominal="< 3", hint_key="sq_thd")
            add("out0", "overshoot carré", sq["sq_overshoot_pct"], "%",
                *TH["sq_overshoot"], nominal="< 10", hint_key="sq_overshoot")

    ref = results["in1"]["offset_ref"]
    dev = ref["offset_mV"] - IN1_SHORT_OFFSET_mV
    add("in1", "offset (short, écart attendu)", dev, "mV",
        *TH["in1_offset_mV"], nominal=f"{IN1_SHORT_OFFSET_mV:g}",
        hint_key="in1_offset")
    sil = results["in1"]["silence"]
    rms_mV = sil["rms"] * 1000
    v = _verdict(rms_mV, NOISE_WARN_mV, NOISE_FAIL_mV)
    checks.append({"channel": "in1", "metric": "bruit silence (rms)",
                   "value": rms_mV, "unit": "mV",
                   "nominal": f"< {NOISE_WARN_mV:g}",
                   "limit": f"±{NOISE_WARN_mV:g} / ±{NOISE_FAIL_mV:g}",
                   "verdict": v, "hint": HINTS["noise"]})
    return checks


def overall_verdict(checks):
    if any(c["verdict"] == "FAIL" for c in checks):
        return "FAIL"
    if any(c["verdict"] == "WARN" for c in checks):
        return "WARN"
    return "PASS"


def compute_compensation(results):
    """offset LSB (convention usbaudio_test : -mesuré) + gain Q14 signé.
    Loopback seul : le gain round-trip (OUT x IN indissociable) est stocké
    sur la voie OUT ; IN1 gain = 1.0 (non séparable sans référence)."""
    comp = {}
    for ch in ("out0", "out1"):
        lb = results[ch]["loopback"]
        comp[ch] = {
            "offset_lsb": int(round(-lb["offset_mV"] * LSB_PER_V / 1000)),
            "gain_q15": int(round(GAIN_SCALE / lb["gain_rel"])),
            "source": "loopback round-trip (OUT x IN indissociable)",
        }
    ref = results["in1"]["offset_ref"]
    comp["in1"] = {
        "offset_lsb": int(round(-ref["offset_mV"] * LSB_PER_V / 1000)),
        "gain_q15": GAIN_SCALE,
        "source": "offset : short tip<->ring (exact) ; gain : non séparable",
    }
    comp["in0"] = dict(comp["in1"])
    comp["in0"]["source"] = "copie d'IN1 (symétrie PCB supposée)"
    return comp


def make_pdf(results, checks, comp, meta, workdir):
    from matplotlib.backends.backend_pdf import PdfPages
    import matplotlib.pyplot as plt

    pdf_path = os.path.join(workdir, "rapport.pdf")
    verdict = overall_verdict(checks)
    colors = {"PASS": "#c8e6c9", "WARN": "#fff9c4", "FAIL": "#ffcdd2"}

    with PdfPages(pdf_path) as pdf:
        # ---- page 1 : résumé ------------------------------------------------
        fig = plt.figure(figsize=(11.7, 8.3))
        fig.text(0.05, 0.95, "LEET-Modular — Rapport de mesure I/O (loopback seul)",
                 fontsize=16, weight="bold")
        sil = results["in1"].get("silence")
        sil_txt = (f"  |  bruit silence IN1 : {sil['rms']*1000:.2f} mV rms"
                   if sil else "")
        fig.text(0.05, 0.90,
                 f"Carte : {meta['card_id']}    Date : {meta['date']}    "
                 f"Firmware : {meta.get('firmware', '?')}\n"
                 f"Verdict global : {verdict}{sil_txt}", fontsize=11)
        ax = fig.add_axes([0.05, 0.10, 0.9, 0.72])
        ax.axis("off")
        cols = ["Voie", "Métrique", "Valeur", "Nominal", "Seuils", "Verdict",
                "Composant suspect"]
        rows = [[c["channel"], c["metric"], _fmt(c["value"], c["unit"]),
                 c["nominal"], c["limit"], c["verdict"], c["hint"][:60]]
                for c in checks]
        tbl = ax.table(cellText=rows, colLabels=cols, loc="center", cellLoc="left")
        tbl.auto_set_font_size(False)
        tbl.set_fontsize(8)
        tbl.scale(1, 1.4)
        for i, c in enumerate(checks):
            tbl[i + 1, 5].set_facecolor(colors[c["verdict"]])
        pdf.savefig(fig)
        plt.close(fig)

        # ---- page 2 : bruit + planéité --------------------------------------
        fig, axes = plt.subplots(1, 2, figsize=(11.7, 4.5))
        fig.suptitle("Détails (loopback OUT0->IN1)", fontsize=14, weight="bold")
        sil = results["in1"].get("silence")
        if sil:
            _plot_psd(axes[0], sil,
                      f"bruit silence (rms {sil['rms']*1000:.2f} mV)")
        tn = results["out0"]["tones"]
        amps = {f: tn[f"tone_{f}"]["amp"] for f in (100, 1000, 10000)}
        axes[1].plot(list(amps),
                     [20 * np.log10(a / amps[1000]) for a in amps.values()], "o-")
        axes[1].axhline(0, color="k", ls="--", alpha=0.4)
        axes[1].set_title("planéité (rel. 1 kHz)")
        axes[1].set_xlabel("Hz")
        axes[1].set_ylabel("dB")
        axes[1].grid(alpha=0.3)
        pdf.savefig(fig)
        plt.close(fig)

        # ---- page 3 : compensation -------------------------------------------
        fig = plt.figure(figsize=(11.7, 8.3))
        fig.text(0.05, 0.95, "Compensation par carte", fontsize=14, weight="bold")
        ax = fig.add_axes([0.05, 0.55, 0.9, 0.3])
        ax.axis("off")
        rows = [[ch, comp[ch]["offset_lsb"], comp[ch]["gain_q15"],
                 f"{comp[ch]['gain_q15']/GAIN_SCALE:.4f}", comp[ch]["source"]]
                for ch in ("out0", "out1", "in1", "in0")]
        tbl = ax.table(cellText=rows,
                       colLabels=["Voie", "offset (LSB)", "gain (Q14)",
                                  "gain (×)", "Source"],
                       loc="center", cellLoc="left")
        tbl.auto_set_font_size(False)
        tbl.set_fontsize(10)
        tbl.scale(1, 1.6)
        fig.text(0.05, 0.45,
                 "Loopback seul : le gain round-trip (OUT x IN) est indissociable sans référence\n"
                 "absolue — il est stocké sur la voie OUT (source notée). IN0 = copie d'IN1.\n"
                 "Page flash : 0x0801F800 (7 mots, magic LEET, version 1).\n"
                 "Le firmware de production lit cette page au boot (à implémenter).",
                 fontsize=10, verticalalignment="top")
        pdf.savefig(fig)
        plt.close(fig)

    return pdf_path


def finalize(args, workdir, meta):
    # agrège les étapes
    results = {
        "out0": {"loopback": load_step(workdir, "lb_out0")["data"]},
        "out1": {"loopback": load_step(workdir, "lb_out1")["data"]},
    }
    results["out0"]["tones"] = load_step(workdir, "tones")["data"]
    results["in1"] = {
        "offset_ref": load_step(workdir, "in1_short")["data"],
        "silence": results["out0"]["tones"]["silence"],
        "tone_1k": results["out0"]["tones"]["tone_1000"],
    }

    checks = evaluate_loopback(results)
    comp = compute_compensation(results)
    print("\n== Verdicts ==")
    for c in checks:
        print(f"  [{c['verdict']:4s}] {c['channel']:5s} {c['metric']:28s} "
              f"{_fmt(c['value'], c['unit']):>12s}  (seuil {c['limit']})")
    print(f"\nVerdict global : {overall_verdict(checks)}")

    hexstr = pack_cal_page({k: v["offset_lsb"] for k, v in comp.items()},
                           {k: v["gain_q15"] for k, v in comp.items()})
    if args.no_write:
        print("\nCompensation (non gravée, --no-write) :", hexstr)
    else:
        card = Card(args.port)
        try:
            card.cmd(f"W {hexstr}", timeout=10, flash_write=True)
            back = parse_cal_reply(card.cmd("R"))
            if back and all(back[ch]["offset_lsb"] == comp[ch]["offset_lsb"]
                            and back[ch]["gain_q15"] == comp[ch]["gain_q15"]
                            for ch in ("out0", "out1", "in1", "in0")):
                print("Compensation gravée et vérifiée (R).")
            else:
                print("!! Lecture de contrôle divergente :", back)
        finally:
            card.close()

    with open(os.path.join(workdir, "mesure.json"), "w") as f:
        json.dump({"meta": meta, "results": strip_arrays(results),
                   "checks": checks, "compensation": comp,
                   "verdict": overall_verdict(checks), "hex_page": hexstr},
                  f, indent=2, default=_json_default)

    # ligne CSV flotte (append)
    sil = results["in1"]["silence"]
    csv_path = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                            "reports", "fleet.csv")
    header = ("card_id,date,firmware,verdict,noise_rms_mV,in1_offset_mV,"
              "out0_gain_rel,out1_gain_rel,thd_1k_pct,snr_1k_db\n")
    new = not os.path.exists(csv_path)
    with open(csv_path, "a") as f:
        if new:
            f.write(header)
        f.write(f"{meta['card_id']},{meta['date']},{meta['firmware']},"
                f"{overall_verdict(checks)},{sil['rms']*1000:.2f},"
                f"{results['in1']['offset_ref']['offset_mV']:.1f},"
                f"{results['out0']['loopback']['gain_rel']:.4f},"
                f"{results['out1']['loopback']['gain_rel']:.4f},"
                f"{results['out0']['tones']['tone_1000']['thd_pct']:.3f},"
                f"{results['out0']['tones']['tone_1000']['snr_db']:.1f}\n")

    pdf_path = make_pdf(results, checks, comp, meta, workdir)
    print(f"\nRapport PDF : {pdf_path}\nJSON        : {os.path.join(workdir, 'mesure.json')}"
          f"\nCSV flotte  : {csv_path}")


def main():
    ap = argparse.ArgumentParser(
        description="LEET-Modular — cycle complet loopback seul (par étapes)")
    ap.add_argument("--port", help="port série (ex /dev/ttyACM0)")
    ap.add_argument("--card-id", help="identifiant de la carte (ex C1)")
    ap.add_argument("--step", required=True, choices=STEPS,
                    help="étape à exécuter")
    ap.add_argument("--quick", action="store_true", help="sous-ensemble rapide")
    ap.add_argument("--no-write", action="store_true",
                    help="finalize : ne pas graver la compensation")
    ap.add_argument("--dbfs", type=int, default=-20, help="niveau du ton (défaut -20)")
    ap.add_argument("--workdir", help="dossier de travail (défaut auto dans reports/)")
    args = ap.parse_args()

    if args.step == "finalize":
        # pas de carte nécessaire, mais on garde --port optionnel
        if args.no_write and not args.port:
            pass  # OK
    if not args.port and args.step != "finalize":
        cands = [f"/dev/ttyACM{i}" for i in range(8) if os.path.exists(f"/dev/ttyACM{i}")]
        if len(cands) == 1:
            args.port = cands[0]
            print(f"Port auto-détecté : {args.port}")
        elif not cands:
            sys.exit("Aucun /dev/ttyACM* trouvé — branchez la carte (firmware usbaudio)")
        else:
            sys.exit(f"Plusieurs ports : {cands} — passez --port")

    if args.step != "finalize" and not args.port:
        sys.exit("passez --port")

    workdir = args.workdir or os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "reports",
        f"loopback_{args.card_id or 'card'}_{datetime.datetime.now():%Y%m%d_%H%M%S}")
    os.makedirs(workdir, exist_ok=True)
    meta = {"card_id": args.card_id or os.path.basename(args.port),
            "date": datetime.datetime.now().isoformat(timespec="seconds"),
            "firmware": "", "simulated": False}

    if args.step == "finalize":
        # meta depuis les étapes déjà sauvegardées (firmware inclus)
        for st in ("lb_out0", "lb_out1", "tones", "in1_short"):
            p = wd_path(workdir, f"measure_{st}.json")
            if os.path.exists(p):
                with open(p) as f:
                    saved = json.load(f)
                meta = saved["meta"]
                break
        finalize(args, workdir, meta)
        return

    card = Card(args.port)
    try:
        if not meta["firmware"]:
            meta["firmware"] = card.cmd("ID")
            print("Firmware :", meta["firmware"])
        run_step(card, args.step, args, workdir, meta)
    finally:
        card.close()


if __name__ == "__main__":
    main()
