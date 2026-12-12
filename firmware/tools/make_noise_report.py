#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
make_noise_report.py — LEET-Modular : rapport de diagnostic « bruit + patch » (carte C1).

Génère un PDF (dans documentation/) montrant :
  1. Synthèse / verdict
  2. Mesures loopback OUT0 -> IN1 (offset, gain, tons, THD, planéité)
  3. Étape d'entrée IN1 sous référence 0 V (offset exact, bruit)
  4. Analyse du bruit (spectre, densité, test d'activité DAC)
  5. Cause racine sur le schéma (DC/DC MP1584 -> +3V3, pas de découplage)
     + patch recommandé (100 nF + 10 uF de +3V3 à GND, proche de l'analogique)
     et sa localisation annotée sur le schéma.
  6. Compensation courante + points en attente (OUT1, IN0, flotte, timer.cpp).

Données : data/noise_in1_C1.json (mesure bruit IN1, session 2026-12-12)
          + valeurs de la session loopback intégrées ci-dessous (mesurées le
          2026-12-12 sur la même carte, firmware UA.1.0.8, rack + USB).

Usage :
    ./.venv-audio/bin/python make_noise_report.py [--out <chemin.pdf>]

Dépendances : numpy matplotlib (venv .venv-audio).
"""

import argparse
import datetime
import json
import os

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.backends.backend_pdf import PdfPages
from matplotlib.patches import Circle, FancyArrowPatch, Rectangle

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
SCHEMATIC = os.path.join(REPO, "schematic.png")

# ---------------------------------------------------------------------------
# Constantes produit (documentation/README.md)
FS = 48000
LSB_PER_V = 192.0
MID = 2048
NOM_GAIN_IN = 0.192          # LSB / mV nominal (192 LSB/V)

# ---------------------------------------------------------------------------
# Données de la session 2026-12-12 (carte C1, firmware UA.1.0.8)
# ---------------------------------------------------------------------------
SESSION = {
    "card_id": "C1",
    "date": "2026-12-12",
    "firmware": "UA.1.0.8",
    "power": "rack ±12 V + USB (PC)",
    # Loopback OUT0 -> IN1, ton -20 dBFS (0 dBFS = 10 V crete => nominal 1 V)
    "loopback": {
        "offset_mV": -300.3,                 # V 0 -> (moyenne - 2048)
        "gain_lsb_per_mV": 0.1696,           # (V+500 - V-500)/1000
        "nominal_gain_lsb_per_mV": NOM_GAIN_IN,
        "tones_mV": {100: 884.8, 1000: 885.5, 10000: 864.0},   # crete mesuree
        "thd_pct": {100: 0.800, 1000: 0.742, 10000: 0.167},
        "nominal_tone_mV": 1000.0,
    },
    # Test : bruit IN1 (short 0 V) avec generateur en silence vs ton 1 kHz
    "dac_test": {"silence_mV": 31.11, "tone_mV": 36.56},
}


def load_noise_json():
    with open(os.path.join(HERE, "data", "noise_in1_C1.json")) as f:
        return json.load(f)


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
def _table(ax, rows, colLabels, title=None, fontsize=10):
    ax.axis("off")
    if title:
        ax.set_title(title, fontsize=12, weight="bold", loc="left")
    tbl = ax.table(cellText=rows, colLabels=colLabels, loc="center", cellLoc="left")
    tbl.auto_set_font_size(False)
    tbl.set_fontsize(fontsize)
    tbl.scale(1, 1.7)
    return tbl


def _page_header(fig, num, total, title):
    fig.text(0.5, 0.97, "LEET-Modular — diagnostic bruit & patch — carte %s" % SESSION["card_id"],
             fontsize=9, ha="center", color="gray")
    fig.text(0.05, 0.955, title, fontsize=15, weight="bold")
    fig.text(0.95, 0.015, "p. %d/%d" % (num, total), fontsize=8, ha="right", color="gray")


# ---------------------------------------------------------------------------
# Pages
# ---------------------------------------------------------------------------
def page_synthesis(pdf, noise):
    fig = plt.figure(figsize=(11.7, 8.3))
    _page_header(fig, 1, 6, "1. Synthèse")

    ax = fig.add_axes([0.05, 0.62, 0.9, 0.28])
    lb = SESSION["loopback"]
    gain_rel = lb["gain_lsb_per_mV"] / lb["nominal_gain_lsb_per_mV"]
    rows = [
        ["Carte", SESSION["card_id"], "Firmware", SESSION["firmware"]],
        ["Date", SESSION["date"], "Alimentation", SESSION["power"]],
        ["Offset IN1 (réf. 0 V, exact)", f"{noise['offset_in1_mV']:+.1f} mV",
         "Bruit IN1 (réf. 0 V)", f"{noise['noise_rms_mV']:.1f} mV rms"],
        ["Offset boucle OUT0→IN1", f"{lb['offset_mV']:+.1f} mV",
         "Gain boucle OUT0→IN1", f"{gain_rel:.3f} ({(gain_rel-1)*100:+.1f} %)"],
        ["Voies mortes", "aucune (tons OK 100 Hz..10 kHz)",
         "Verdict voie", "fonctionnelle, compensable"],
    ]
    _table(ax, rows, ["Paramètre", "Valeur", "Paramètre", "Valeur"])

    ax = fig.add_axes([0.05, 0.42, 0.9, 0.18])
    rows = [
        ["Offset IN1", f"{noise['offset_in1_mV']:+.1f} mV (−59 LSB)", "corrigé en firmware (page cal)"],
        ["Offset OUT0 (réf. entrée)", f"{lb['offset_mV'] - noise['offset_in1_mV']:+.1f} mV (≈ 0)", "corrigé en firmware (page cal)"],
        ["Gain boucle OUT0×IN1", f"{gain_rel:.3f} (−11,7 %)", "corrigé en firmware (tout sur OUT, p.6)"],
        ["Bruit IN1", f"{noise['noise_rms_mV']:.1f} mV rms", "NON corrigeable log. → PATCH HARDWARE (p.5)"],
    ]
    _table(ax, rows, ["Grandeurs", "Valeur mesurée", "Traitement"])

    ax = fig.add_axes([0.05, 0.02, 0.9, 0.30])
    ax.axis("off")
    ax.text(0, 0.98,
            "Verdict global\n"
            "• Voies I/O vivantes et linéaires (planéité < 0,25 dB, THD < 0,8 % sur 100 Hz..10 kHz).\n"
            "• Offset et gain hors nominal mais STABLES et COMPENSABLES (page cal flash 0x0801F800).\n"
            "• Le « souffle » (≈35 mV rms, plat 100 Hz..20 kHz) n'est PAS supprimable par compensation :\n"
            "    il vient du bruit de commutation de la DC/DC MP1584 (+3V3) couplé à la référence analogique.\n"
            "    → patch hardware recommandé : 100 nF + 10 µF de +3V3 à GND, proche de la section analogique (p. 5).",
            fontsize=10.5, va="top", family="monospace")
    pdf.savefig(fig)
    plt.close(fig)


def page_loopback(pdf):
    fig = plt.figure(figsize=(11.7, 8.3))
    _page_header(fig, 2, 6, "2. Loopback OUT0 → IN1 (câble jack, sans référence externe)")

    lb = SESSION["loopback"]
    gain_rel = lb["gain_lsb_per_mV"] / lb["nominal_gain_lsb_per_mV"]
    ax = fig.add_axes([0.05, 0.60, 0.9, 0.30])
    rows = [
        ["Offset boucle", f"{lb['offset_mV']:+.1f} mV",
         "Gain boucle", f"{lb['gain_lsb_per_mV']:.4f} LSB/mV (nominal {lb['nominal_gain_lsb_per_mV']:.3f})"],
        ["Gain relatif", f"{gain_rel:.4f}  ({(gain_rel-1)*100:+.1f} %)",
         "Méthode", "V 0 / +500 / −500 mV + tons, moyennes 1,5 s (ordre sûr stream)"],
    ]
    _table(ax, rows, ["Grandeur", "Valeur", "Grandeur", "Valeur"])

    ax = fig.add_axes([0.05, 0.30, 0.9, 0.26])
    ref = lb["tones_mV"][1000]
    rows = []
    for f in (100, 1000, 10000):
        v = lb["tones_mV"][f]
        flat_db = 20 * np.log10(v / ref)
        rows.append([f"{f} Hz", f"{v:.1f} mV (nominal {lb['nominal_tone_mV']:.0f})",
                     f"{flat_db:+.3f} dB", f"{lb['thd_pct'][f]:.3f} %"])
    _table(ax, rows, ["Fréquence", "Amplitude crête mesurée", "Planéité (ref. 1 kHz)", "THD sinus"])

    ax = fig.add_axes([0.05, 0.04, 0.9, 0.20])
    ax.axis("off")
    ax.text(0, 0.95,
            "• Niveaux DC et tons indépendants du taux d'échantillonnage → valides avant/après la correction timer.\n"
            "• f0 mesuré = f0 commandée (100,00 / 1000,00 / 10000,00 Hz) : TIMER6 à 48 kHz exact vérifié (UA.1.0.8).\n"
            "• Boucle = OUT0 (DAC+op-amp) × IN1 (level-shift+ADC) : offset/gain indissociables (p. 6 pour la séparation).\n"
            "• Bessel vérifié (std ≈ amp/√2) : captures correctement alignées (commandes stream OFF).",
            fontsize=10, va="top", family="monospace")
    pdf.savefig(fig)
    plt.close(fig)


def page_in1(pdf, noise):
    fig = plt.figure(figsize=(11.7, 8.3))
    _page_header(fig, 3, 6, "3. Étape d'entrée IN1 — référence 0 V (short pointe/masse, OUT0 débranchée)")

    ax = fig.add_axes([0.05, 0.62, 0.9, 0.28])
    rows = [
        ["Offset IN1 (EXACT)", f"{noise['offset_in1_mV']:+.1f} mV  (= {noise['offset_in1_mV']*LSB_PER_V/1000:+.1f} LSB)",
         "Condition", "0 V sur la prise, sortie déconnectée"],
        ["Bruit total", f"{noise['noise_rms_mV']:.1f} mV rms",
         "Bruit crête-à-crête", f"{noise['noise_pp_mV']:.0f} mV"],
        ["Mesure", noise["measured_at"], "Firmware", noise.get("firmware", "")],
    ]
    _table(ax, rows, ["Grandeur", "Valeur", "Grandeur", "Valeur"])

    # répartition par bande
    ax = fig.add_axes([0.05, 0.32, 0.55, 0.24])
    bands = noise["bands"]
    los = [b["lo"] for b in bands]
    his = [b["hi"] for b in bands]
    rms = [b["rms_mV"] for b in bands]
    def _bl(b):
        if b["hi"] < 1000:
            return f"{b['lo']}-{b['hi']}"
        return f"{b['lo']/1000:g}-{b['hi']/1000:g}k"
    x = np.arange(len(bands))
    ax.bar(x, rms, color="#4477aa", alpha=0.85)
    ax.set_xticks(x)
    ax.set_xticklabels([_bl(b) for b in bands], fontsize=8)
    ax.set_xlabel("fréquence (Hz, bornes de bande)")
    ax.set_ylabel("bruit (mV rms)")
    ax.set_title("Répartition du bruit par bande", fontsize=11, loc="left")
    ax.grid(axis="y", alpha=0.3)
    for xi, v, p in zip(x, rms, [b["pct"] for b in bands]):
        ax.text(xi, v + 0.4, f"{v:.1f}", ha="center", fontsize=7.5)

    # densité spectrale
    ax = fig.add_axes([0.62, 0.32, 0.33, 0.24])
    fr = np.array(noise["spec_hz"])
    A = np.array(noise["spec_V"])
    m = fr < 24000
    dens = A[m] * 2.0  # V/√Hz (fenêtre de Hann, 1 bin = fs/n, densité = A·√(n/2fs), n/2fs≈2)
    ax.semilogy(fr[m], dens[m] * 1e6, lw=0.7, color="#222")
    ax.set_xlabel("Hz")
    ax.set_ylabel("µV/√Hz")
    ax.set_title("Densité spectrale du bruit", fontsize=11, loc="left")
    ax.grid(True, which="both", alpha=0.3)
    ax.axhspan(10, 50, color="green", alpha=0.12)
    ax.text(fr[m][5], 20, "étage propre : 10–50 µV/√Hz", fontsize=8, color="green")

    ax = fig.add_axes([0.05, 0.04, 0.9, 0.22])
    ax.axis("off")
    ax.text(0, 0.95,
            "• Le bruit est PLAT de 100 Hz à ~20 kHz (~150–270 µV/√Hz) : 100× plus haut que le bruit thermique\n"
            "    des résistances du level-shift (10 kΩ → ~1 µV/√Hz) → ce n'est PAS du bruit d'étage.\n"
            "• Aucun pic 50/100 Hz (pas de hum d'alim) ; la quasi-totalité de l'énergie est dans 500 Hz..24 kHz.\n"
            "• Offset IN1 exact (−59 LSB) : vient du level-shift référencé sur +3V3 (voir p. 4-5).",
            fontsize=10, va="top", family="monospace")
    pdf.savefig(fig)
    plt.close(fig)


def page_cause(pdf, noise):
    fig = plt.figure(figsize=(11.7, 8.3))
    _page_header(fig, 4, 6, "4. Cause racine — le bruit est numérique / commutation d'alimentation")

    # test DAC
    ax = fig.add_axes([0.05, 0.58, 0.55, 0.30])
    d = SESSION["dac_test"]
    x = np.arange(2)
    ax.bar(x, [d["silence_mV"], d["tone_mV"]], color=["#4477aa", "#cc6677"], alpha=0.85)
    ax.set_xticks(x)
    ax.set_xticklabels(["gén. SILENCE", "ton 1 kHz sur OUT0"])
    ax.set_ylabel("bruit IN1 (mV rms)")
    ax.set_title("Bruit IN1 selon l'activité du DAC (short 0 V sur IN1)", fontsize=11, loc="left")
    for xi, v in zip(x, [d["silence_mV"], d["tone_mV"]]):
        ax.text(xi, v + 0.5, f"{v:.1f}", ha="center", fontsize=9)
    ax.text(0.5, max(d.values()) * 1.15, f"+{100*(d['tone_mV']/d['silence_mV']-1):.0f} % quand le DAC est actif",
            ha="center", fontsize=10, color="#cc6677", weight="bold")
    ax.grid(axis="y", alpha=0.3)

    # schéma : DC/DC + net rose
    ax = fig.add_axes([0.62, 0.30, 0.33, 0.58])
    im = plt.imread(SCHEMATIC)
    ax.imshow(im)
    ax.set_xlim(0, im.shape[1] * 0.55)
    ax.set_ylim(im.shape[0] * 0.95, 0)
    ax.axis("off")
    # cadre autour du DC/DC (fractions du schéma)
    r = Rectangle((0.030 * im.shape[1], 0.560 * im.shape[0]),
                  0.105 * im.shape[1], 0.155 * im.shape[0],
                  fill=False, edgecolor="red", lw=2.5)
    ax.add_patch(r)
    ax.annotate("DC/DC MP1584 (commutée)\nsource du bruit sur +3V3",
                xy=(0.135 * im.shape[1], 0.60 * im.shape[0]),
                xytext=(0.30 * im.shape[1], 0.38 * im.shape[0]),
                fontsize=10, color="red", weight="bold",
                arrowprops=dict(arrowstyle="->", color="red", lw=1.5))
    # flèche le long du net rose vers l'analogique
    ax.annotate("+3V3 (net rose) alimente\nlevel-shift entrées + ref. op-amps",
                xy=(0.50 * im.shape[1], 0.52 * im.shape[0]),
                xytext=(0.30 * im.shape[1], 0.72 * im.shape[0]),
                fontsize=10, color="red",
                arrowprops=dict(arrowstyle="->", color="red", lw=1.5))

    ax = fig.add_axes([0.05, 0.04, 0.9, 0.24])
    ax.axis("off")
    ax.text(0, 0.98,
            "Chaîne de couplage identifiée sur le schéma (schematic.png) :\n"
            "  MP1584 (buck commuté) → +3V3 → [net rose] → diviseurs 10 kΩ du level-shift des entrées\n"
            "                                   → diviseurs 100 kΩ de référence des TL072 (sorties)\n"
            "                                   → MCU (numérique) + TFT.\n"
            "Sur toute la carte il n'y a qu'UN condensateur 100 nF, posé sur le ±12V (connecteur d'alim) —\n"
            "aucun découplage sur le +3V3 ni près de la section analogique. Le bruit de commutation de la\n"
            "DC/DC + le numérique MCU/DAC passent donc directement dans la référence analogique = le souffle.",
            fontsize=10, va="top", family="monospace")
    pdf.savefig(fig)
    plt.close(fig)


def page_patch(pdf):
    fig = plt.figure(figsize=(11.7, 8.3))
    _page_header(fig, 5, 6, "5. Patch recommandé — 100 nF + 10 µF de +3V3 à GND (localisation sur schéma)")

    ax = fig.add_axes([0.30, 0.06, 0.66, 0.80])
    im = plt.imread(SCHEMATIC)
    H, W = im.shape[:2]
    ax.imshow(im)
    ax.axis("off")
    # point de patch sur le net +3V3 (vertical x≈0.502 W), entre les deux refs analogiques
    px, py = 0.502 * W, 0.56 * H
    c = Circle((px, py), 60, fill=False, edgecolor="red", lw=3)
    ax.add_patch(c)
    ax.annotate("PATCH ici : 100 nF céramique (+ 10 µF) de +3V3 à GND\n"
                "le plus près possible de la section analogique",
                xy=(px, py), xytext=(0.05 * W, 0.80 * H),
                fontsize=11, color="red", weight="bold",
                arrowprops=dict(arrowstyle="->", color="red", lw=2))
    ax.annotate("section analogique\n(level-shift 10 kΩ + TL072)",
                xy=(0.62 * W, 0.60 * H), xytext=(0.78 * W, 0.40 * H),
                fontsize=9, color="#005500",
                arrowprops=dict(arrowstyle="->", color="#005500", lw=1.2))

    ax = fig.add_axes([0.03, 0.06, 0.26, 0.80])
    ax.axis("off")
    ax.text(0, 0.99,
            "COMPOSANT\n"
            "• 100 nF céramique (X7R)\n"
            "  +3V3 → GND, proche des\n"
            "  diviseurs d'entrée / TL072.\n"
            "• Idéalement + 10 µF\n"
            "  (tantalu/électro) en\n"
            "  parallèle : prend les MF.\n\n"
            "POURQUOI PAS UN RC ?\n"
            "• Un RC passe-bas sur\n"
            "  l'entrée ne couperait que\n"
            "  la tranche 20–24 kHz\n"
            "  (bruit plat jusqu'à 20 kHz)\n"
            "  → inefficace. Agir à la\n"
            "  source (découplage alim).\n\n"
            "SUR LE PCB\n"
            "• Net +3V3 = net reliant\n"
            "  out+ du MP1584 au pin 3V3\n"
            "  du MCU (net rose ci-contre).\n"
            "• Souder le condo entre ce\n"
            "  net et un GND proche, sur\n"
            "  la face des TL072 / jacks,\n"
            "  le plus près de l'analogique.\n\n"
            "VÉRIFICATION\n"
            "• Re-mesurer le bruit (outil\n"
            "  usbaudio, short sur IN1) :\n"
            "  avant ≈35 mV rms → objectif\n"
            "  nettement inférieur.",
            fontsize=8.8, va="top", family="monospace")
    pdf.savefig(fig)
    plt.close(fig)


def page_compensation(pdf, noise):
    fig = plt.figure(figsize=(11.7, 8.3))
    _page_header(fig, 6, 6, "6. Compensation courante (carte C1) + points en attente")

    lb = SESSION["loopback"]
    gain_rel = lb["gain_lsb_per_mV"] / lb["nominal_gain_lsb_per_mV"]
    out0_off = lb["offset_mV"] - noise["offset_in1_mV"]
    ax = fig.add_axes([0.05, 0.45, 0.9, 0.42])
    rows = [
        ["IN1", f"{noise['offset_in1_mV']:+.1f} mV", f"{noise['offset_in1_mV']*LSB_PER_V/1000:+.0f} LSB",
         "1.000 (supposé nominal)", "mesuré (réf. 0 V)"],
        ["IN0", "copie de IN1", "copie de IN1", "copie de IN1", "non mesurable (PA0=D+)"],
        ["OUT0", f"{out0_off:+.1f} mV (réf. entrée)", f"{out0_off*LSB_PER_V/1000:+.0f} LSB",
         f"{1/gain_rel:.4f}  (gain boucle)", "déduit : boucle − IN1"],
        ["OUT1", "non mesuré (à faire)", "—", "—", "câble à déplacer"],
    ]
    _table(ax, rows, ["Voie", "Offset mesuré", "Offset (LSB)", "Gain (×)", "Source"])

    ax = fig.add_axes([0.05, 0.04, 0.9, 0.34])
    ax.axis("off")
    ax.text(0, 0.98,
            "Hypothèses de compensation (documentées) :\n"
            "• La boucle donne gain_OUT × gain_IN = %.3f et offset_OUT·gain_IN + offset_IN. Avec la réf. 0 V,\n"
            "  offset_IN est exact ; la part exacte du gain OUT vs IN reste indissociable sans voltmètre calibré.\n"
            "  → on pose gain_IN = nominal et on applique tout le gain de correction sur OUT (documenté dans le rapport).\n"
            "• Page cal flash 0x0801F800 (7 mots : magic LEET, version, offset/gain Q15 par voie, checksum).\n\n"
            "Points en attente :\n"
            "  1. Phase OUT1 (déplacer le câble OUT1 → IN1) + phase IN0 (non mesurable, copie de IN1).\n"
            "  2. Seuils de rejet / classement flotte (~10 cartes) + export CSV comparatif (usbaudio_test.py, refonte en cours).\n"
            "  3. Gravure de la compensation (W) + vérification (R) une fois les seuils calés sur la flotte.\n"
            "  4. ⚠ firmware PRODUIT : drivers/timer.cpp (prescaler=2430, period=1) présente le MÊME doute de\n"
            "      division par deux qu'usbaudio (108 M/2431/2 = 22,2 kHz au lieu de 44,4) — à vérifier, hors périmètre ici." % gain_rel,
            fontsize=9.5, va="top", family="monospace")
    pdf.savefig(fig)
    plt.close(fig)


def main():
    ap = argparse.ArgumentParser(description="Rapport PDF diagnostic bruit + patch (carte C1).")
    ap.add_argument("--out", default=os.path.join(REPO, "documentation",
                                                  "rapport_bruit_C1_%s.pdf"
                                                  % datetime.date.today().isoformat()))
    args = ap.parse_args()

    noise = load_noise_json()
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)

    with PdfPages(args.out) as pdf:
        page_synthesis(pdf, noise)
        page_loopback(pdf)
        page_in1(pdf, noise)
        page_cause(pdf, noise)
        page_patch(pdf)
        page_compensation(pdf, noise)
    print("Rapport PDF :", args.out)


if __name__ == "__main__":
    main()
