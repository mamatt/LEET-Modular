#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
usbaudio_test.py — LEET-Modular: mesure des voies I/O matérielles.

Compagnon du firmware de test firmware/usbaudio (CDC USB, 48 kHz).
Mesure offset / gain / SNR / THD / réponse en fréquence de chaque voie,
détecte les cartes défectueuses (PASS/WARN/FAIL + composant suspect),
calcule et grave la compensation par carte (page flash 0x0801F800),
et produit un rapport PDF avec courbes.

Voies mesurées
--------------
  Méthode principale : LOOPBACK seul (sans carte son). La carte génère
  (G/V/S) sur OUT0 ou OUT1, un câble relie la sortie à IN1, et la carte
  stream les échantillons ADC sur USB.
  - Boucle OUT->IN1 : offset + gain round-trip (exact), planéité / THD /
    SNR / bruit (internes à la carte), détection de voie morte.
  - Offset IN1 exact : référence 0 V sur IN1 (câble pointe+masse
    court-circuitées) -> lecture ADC.
  - IN0 : NON mesurable en mode USB (PA0 = USB D+). Supposé symétrique à
    IN1 (noté dans le rapport, compensation copiée d'IN1).

  Méthode optionnelle (--soundcard) : carte son PC comme référence
  absolue (SNR/THD absolus, séparation des gains). Non utilisée par défaut :
  les entrées des cartes USB bas de gamme sont peu fiables (passe-bas,
  biais, routage capricieux).

Limite connue (loopback seul)
-----------------------------
  La boucle donne le produit gain_OUT x gain_IN et la somme offset_OUT x
  gain_IN + offset_IN. Avec la référence 0 V, offset_IN est exact ; la part
  exacte du gain OUT vs IN reste indissociable sans voltmètre calibré.

Hypothèses
----------
  - 2048 LSB = 0 V, 192 LSB/V (documentation/README.md).
  - Les mesures loopback sont exactes (sans référence externe) : pour une
    flotte testée avec le même câble, les valeurs sont comparables entre
    cartes, et le classement par écart à la moyenne flotte est valide.

Usage
-----
  python3 usbaudio_test.py --simulate            # test offline (données factices, PDF d'exemple)
  python3 usbaudio_test.py --selftest            # USB seul : ID / R / P / IN1 (pas de carte son)
  python3 usbaudio_test.py --port /dev/ttyACM0   # mesure complète (interactive, câblage guidé)
  python3 usbaudio_test.py --list-devices        # liste des cartes son

Options : --quick (sous-ensemble rapide), --no-write (ne pas graver la
compensation), --card-id, --out-dir, --dbfs (niveau du ton de test, def -20).

Dépendances : pip install pyserial numpy scipy matplotlib
              (+ sounddevice et le paquet système portaudio19-dev pour la carte son)
"""

import argparse
import datetime
import json
import os
import sys
import threading
import time

import numpy as np

try:
    import serial
except ImportError:
    sys.exit("pyserial manquant : pip install pyserial")

try:
    from scipy.signal import welch
except ImportError:
    sys.exit("scipy manquant : pip install scipy")

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.backends.backend_pdf import PdfPages

FS = 48000                 # taux audio (carte + carte son)
LSB_PER_V = 192.0          # 2048 LSB = 0 V
MID = 2048                 # code 0 V
NOM_GAIN_IN = 0.192        # LSB / mV en loopback (192 LSB/V)
CAL_MAGIC = 0x4C454554     # "LEET"
# v1 : gain Q15 signé (32768 = 1.0) — trop petit : compenser un gain mesuré
#     < 1.0 exige un facteur > 1.0 qui ne tient pas dans −1.0..+1.0.
# v2 : gain Q14 signé (16384 = 1.0, plage −2.0..+2.0).
CAL_VERSION = 2
GAIN_SCALE = 16384         # 1.0 en Q14 signé

# ---------------------------------------------------------------------------
# Seuils de verdict (ajuster après les premières mesures réelles)
# ---------------------------------------------------------------------------
TH = {
    "out_offset_mV":   (50.0, 200.0),    # |offset| mV        (loopback, exact)
    "out_gain_pct":    (5.0, 15.0),      # |gain-1| %         (relatif carte son)
    "out_snr_db":      (50.0, 40.0),     # SNR min            (inf = seuil bas)
    "out_thd_pct":     (1.0, 5.0),       # THD sinus max
    "out_thd_sq_pct":  (3.0, 10.0),      # THD carré max
    "out_overshoot_pct": (10.0, 25.0),   # ringing du carré
    "out_resp_db":     (3.0, 8.0),       # |réponse| max 100 Hz / 10 kHz
    "in_offset_mV":    (20.0, 100.0),    # |offset| mV        (exact)
    "in_gain_pct":     (5.0, 15.0),      # |gain-1| %         (relatif)
    "in_snr_db":       (50.0, 40.0),
    "in_thd_pct":      (1.0, 5.0),
    "in_resp_db":      (3.0, 8.0),
    "no_signal_pct":   (1.0,),           # amp < 1 % du nominal -> FAIL
}

HINTS = {
    "out_offset":  "référence DAC / polarisation de l'op-amp de sortie (TL072)",
    "out_gain":    "résistances 100k/100k (tolérance) ou op-amp de sortie",
    "out_snr":     "alimentation (MP1584) / découplage / masse",
    "out_thd":     "op-amp de sortie (saturation, alimentation)",
    "out_overshoot": "op-amp de sortie (stabilité, compensation de phase)",
    "out_resp":    "bande passante op-amp / filtre de sortie",
    "in_offset":   "polarisation entrée (10k, diodes) / op-amp d'entrée / ADC",
    "in_gain":     "diviseur d'entrée / op-amp d'entrée",
    "in_snr":      "alimentation / découplage / blindage de l'entrée",
    "in_thd":      "op-amp d'entrée / ADC",
    "in_resp":     "bande passante entrée / filtre",
    "no_signal":   "voie morte : DAC ou op-amp (sortie) / 10k-diodes-op-amp-ADC (entrée)",
}


class CardError(Exception):
    pass


# ---------------------------------------------------------------------------
# Page de calibration (format identique au firmware usbaudio)
# ---------------------------------------------------------------------------
def cal_sum(a, b, c, d, e, f):
    """Somme rotative 32 bits, identique au firmware (lib/config.cpp)."""
    s = a & 0xFFFFFFFF
    for x in (b, c, d, e, f):
        s = ((s << 3) + (s >> 29) + x) & 0xFFFFFFFF
    return s


def pack16(lo, hi):
    return (lo & 0xFFFF) | ((hi & 0xFFFF) << 16)


def pack_cal_page(offsets, gains):
    """offsets/gains : dict ch -> int16 (offset LSB, gain Q14 signé 16384=1.0).
    Renvoie la chaîne hex 56 caractères (7 mots, ordre du firmware)."""
    words = [
        CAL_MAGIC,
        CAL_VERSION,
        pack16(offsets["out0"], gains["out0"]),
        pack16(offsets["out1"], gains["out1"]),
        pack16(offsets["in1"], gains["in1"]),
        pack16(offsets["in0"], gains["in0"]),
    ]
    words.append(cal_sum(words[0], words[1], words[2], words[3], words[4], words[5]))
    return "".join(f"{w:08x}" for w in words)


def parse_cal_reply(reply):
    """'OK R <7 mots hex>' -> dict ou None si page absente/corrompue."""
    parts = reply.split()
    if len(parts) < 8 or parts[0] != "OK" or parts[1] != "R":
        return None
    w = [int(p, 16) for p in parts[2:9]]
    if w[0] != CAL_MAGIC or w[1] != CAL_VERSION:
        return None
    if w[6] != cal_sum(w[0], w[1], w[2], w[3], w[4], w[5]):
        return None
    out = {}
    for i, ch in enumerate(("out0", "out1", "in1", "in0")):
        word = w[2 + i]
        off = word & 0xFFFF
        gain = (word >> 16) & 0xFFFF
        if off >= 0x8000:
            off -= 0x10000
        if gain >= 0x8000:
            gain -= 0x10000
        out[ch] = {"offset_lsb": off, "gain_q15": gain}
    return out


# ---------------------------------------------------------------------------
# Carte (CDC USB)
# ---------------------------------------------------------------------------
class Card:
    def __init__(self, port):
        self.port = port
        self.ser = serial.Serial(port, 115200, timeout=0.2)
        time.sleep(0.5)
        self.ser.reset_input_buffer()

    def cmd(self, line, timeout=3.0, flash_write=False):
        """Envoie une commande, attend la réponse 'OK ...' / 'ERR ...'."""
        self.ser.reset_input_buffer()
        self.ser.write((line + "\n").encode())
        if flash_write:
            # l'effacement flash bloque le CPU (dizaines de ms) : on ne doit
            # pas avoir de lecture USB en attente pendant ce temps
            time.sleep(1.5)
        deadline = time.time() + timeout
        buf = b""
        while time.time() < deadline:
            buf += self.ser.read(256)
            if b"\n" in buf:
                resp = buf.split(b"\n")[0].decode(errors="replace").strip()
                self.ser.reset_input_buffer()
                if resp.startswith("ERR"):
                    raise CardError(resp)
                return resp
        raise CardError(f"timeout sur {line!r} (reçu: {buf[:64]!r})")

    def stream(self, seconds, fs=FS):
        """Lit le stream IN1 (après 'D 1'). Renvoie les raw int32 (0..4095)."""
        n = int(seconds * fs)
        t0 = time.time()
        buf = b""
        while len(buf) < n * 2:
            buf += self.ser.read(n * 2 - len(buf))
            if time.time() - t0 > seconds + 5:
                raise CardError("timeout du stream IN1")
        return np.frombuffer(buf[: n * 2], dtype="<u2").astype(np.int32)

    def close(self):
        self.ser.close()


# ---------------------------------------------------------------------------
# Carte son (sounddevice, import différé)
# ---------------------------------------------------------------------------
class Soundcard:
    def __init__(self, in_dev=None, out_dev=None):
        try:
            import sounddevice as sd
        except ImportError:
            sys.exit("sounddevice manquant : pip install sounddevice "
                     "(+ paquet système portaudio19-dev)")
        self.sd = sd
        self.in_dev = in_dev
        self.out_dev = out_dev

    def record(self, seconds):
        with self.sd.InputStream(samplerate=FS, channels=1, dtype="float32",
                                 device=self.in_dev) as s:
            return s.read(int(FS * seconds))[0][:, 0]

    def play(self, x, block=True):
        self.sd.play(x, FS, device=self.out_dev, blocking=block)

    def play_thread(self, x, lead=0.5):
        """Joue x en arrière-plan ; renvoie le thread (join à la fin)."""
        t = threading.Thread(target=self.play, args=(x,), daemon=True)
        t.start()
        time.sleep(lead)
        return t


def make_tone(f, amp, seconds, fs=FS):
    t = np.arange(int(fs * seconds)) / fs
    return amp * np.sin(2 * np.pi * f * t)


# ---------------------------------------------------------------------------
# Analyse
# ---------------------------------------------------------------------------
def _steady(x):
    """Fenêtre d'état établi (10 %..95 %)."""
    n = len(x)
    return x[int(0.10 * n):int(0.95 * n)]


def tone_metrics(x, fs, f, nominal_amp=None, label=""):
    """Analyse d'un ton : amplitude, offset, THD, SNR, overshoot, spectre."""
    w = _steady(x)
    m = len(w)
    win = np.hanning(m)
    X = np.fft.rfft(w * win)
    freqs = np.fft.rfftfreq(m, 1.0 / fs)
    amp_spec = 2.0 * np.abs(X) / np.sum(win)

    offset = float(np.mean(w))
    lo = max(1, int(m * (f * 0.99) / fs))
    hi = min(len(amp_spec) - 1, int(m * (f * 1.01) / fs))
    i0 = lo + int(np.argmax(amp_spec[lo: hi + 1]))
    f0 = float(freqs[i0])
    amp = float(amp_spec[i0])

    h_pows, h_even_pows = [], []
    for h in range(2, 11):
        ih = int(round(h * i0))
        if ih < len(amp_spec):
            h_pows.append(amp_spec[ih] ** 2)
            if h % 2 == 0:
                h_even_pows.append(amp_spec[ih] ** 2)
    thd = float(np.sqrt(sum(h_pows)) / amp) if amp > 1e-9 else float("inf")
    # distorsion harmoniques PAIRES : pour un carré idéal (impair uniquement)
    # elle vaut 0 ; c'est le vrai indicateur de linéarité d'un carré (le THD
    # total d'un carré idéal est ~48 %, c'est la forme, pas un défaut)
    thd_even = float(np.sqrt(sum(h_even_pows)) / amp) if amp > 1e-9 else float("inf")

    ac = w - offset
    sig_p = amp ** 2 / 2

    # bruit : PSD (Welch, Blackman-Harris) hors fondamental et harmoniques
    # 1..10. (la soustraction total-signal est numériquement instable à fort
    #  SNR, et les lobes latéraux d'une fenêtre Hann leakent ~-62 dB à 5 bins
    #  dans la bande "bruit")
    nperseg = min(4096, m // 4)
    f_psd, psd = welch(ac, fs=fs, nperseg=nperseg, window="blackmanharris")
    bw = f_psd[1] - f_psd[0]
    for h in range(1, 11):
        fh = h * f
        if fh < fs / 2:
            psd[np.abs(f_psd - fh) < 8 * bw] = 0.0
    psd[:2] = 0.0  # DC
    noise_p = max(float(np.sum(psd) * bw), 1e-15)
    snr_db = 10 * np.log10(sig_p / noise_p) if sig_p > 1e-12 else float("-inf")
    thd_n_db = 10 * np.log10((sum(h_pows) / 2 + noise_p) / sig_p) if sig_p > 1e-12 else float("inf")

    # overshoot relatif à l'amplitude du carré (pk-pk/2), pas au fondamental :
    # ~0 pour un carré propre, > 0 en cas de ringing de l'op-amp
    peak_max = float(np.max(ac))
    peak_min = float(np.min(ac))
    sq_amp = (peak_max - peak_min) / 2
    sq_overshoot = (peak_max - sq_amp) / sq_amp if sq_amp > 1e-9 else 0.0

    return {
        "label": label, "freq": f, "f0": f0, "amp": amp,
        "offset": offset, "thd_pct": thd * 100, "thd_even_pct": thd_even * 100,
        "snr_db": snr_db, "thd_n_db": thd_n_db, "sq_overshoot_pct": sq_overshoot * 100,
        "nominal_amp": nominal_amp,
        "gain_rel": (amp / nominal_amp) if nominal_amp else None,
        "no_signal": amp < (nominal_amp * TH["no_signal_pct"][0] / 100) if nominal_amp else False,
        "freqs": freqs, "amp_spec": amp_spec, "wave": w,
    }


def noise_metrics(x, fs):
    w = _steady(x)
    offset = float(np.mean(w))
    ac = w - offset
    rms = float(np.sqrt(np.mean(ac ** 2)))
    pp = float(np.max(ac) - np.min(ac))
    f, psd = welch(ac, fs=fs, nperseg=min(4096, len(ac) // 4))
    return {"offset": offset, "rms": rms, "pp": pp, "freqs": f, "psd": psd, "wave": w}


def dc_metrics(x):
    return float(np.mean(_steady(x)))


# ---------------------------------------------------------------------------
# Mesures (run réel)
# ---------------------------------------------------------------------------
def prompt(msg):
    print(f"\n>>> {msg}")
    input("    ... quand c'est prêt, Entrée")


def safe_capture(card, cmd, seconds=2.0, settle=0.3, fs=FS):
    """Capture du stream IN1 avec ordre sûr.

    La commande part avec le stream OFF (la réponse CDC ne se croise jamais
    avec les données du flux), puis D 1 juste avant la capture : la fenêtre
    d'armement (100 ms) est jetée par le firmware, donc le premier byte sur
    le fil est un début d'échantillon. D 0 après chaque lecture.

    (Envoyer une commande PENDANT le stream est fragile : la réponse se
    mélange au flux, un nombre pair ou impair de bytes peut être consommé,
    et l'alignement 16 bits est perdu.)
    """
    card.cmd(cmd)
    time.sleep(settle)
    card.cmd("D 1")
    time.sleep(0.2)                    # armement (100 ms) + marge
    raw = card.stream(seconds, fs)
    card.cmd("D 0")
    return raw


def measure_loopback(card):
    """OUT -> IN1 : offset (exact) + gain round-trip (exact)."""
    raw = {}
    for mv in (0, 500, -500):
        raw[mv] = float(np.mean(safe_capture(card, f"V {mv}", seconds=1.5)))
    card.cmd("S")
    offset_lsb = raw[0] - MID
    gain = (raw[500] - raw[-500]) / 1000.0          # LSB / mV
    return {
        "raw": raw,
        "offset_mV": offset_lsb / LSB_PER_V * 1000,
        "gain_lsb_per_mV": gain,
        "gain_rel": gain / NOM_GAIN_IN,
    }


def measure_in1_offset(card):
    """Offset IN1 exact : référence 0 V sur la prise IN1 (short pointe/masse)."""
    raw = safe_capture(card, "S", seconds=2.0)
    return {"offset_mV": (float(np.mean(raw)) - MID) / LSB_PER_V * 1000}


def measure_loopback_tones(card, dbfs=-20, quick=False):
    """Planéité / THD / SNR / bruit via la boucle OUT->IN1 (sans référence).
    Les amplitudes sont relatives (planéité) ; THD/SNR/bruit sont internes
    à la carte. nominal = amplitude de SORTIE (0 dBFS = 10 V crête)."""
    nominal = 10 * 10 ** (dbfs / 20)
    res = {}
    res["silence"] = noise_metrics((safe_capture(card, "S", seconds=3.0)
                                    - MID) / LSB_PER_V, FS)
    freqs = (1000,) if quick else (100, 1000, 10000)
    for f in freqs:
        raw = safe_capture(card, f"G {f} {dbfs} s")
        res[f"tone_{f}"] = tone_metrics((raw - MID) / LSB_PER_V, FS, f,
                                        nominal, f"{f} Hz")
    if not quick:
        raw = safe_capture(card, f"G 1000 {dbfs} sq")
        res["square_1k"] = tone_metrics((raw - MID) / LSB_PER_V, FS, 1000,
                                        nominal, "carré 1 kHz")
    return res


def measure_output_soundcard(card, sc, dbfs=-20, quick=False):
    """Carte génère, carte son enregistre (OUT0 ou OUT1)."""
    res = {}
    # 0 dBFS = 1920 LSB = 10 V crête (échelle du firmware usbaudio), gain son = 1 supposé
    nominal = 10 * 10 ** (dbfs / 20)                  # en volts carte

    card.cmd("S")
    time.sleep(0.2)
    res["silence"] = noise_metrics(sc.record(2.0), FS)

    card.cmd(f"G 1000 {dbfs} s")
    time.sleep(0.3)
    res["tone_1k"] = tone_metrics(sc.record(2.0), FS, 1000, nominal, "1 kHz")

    if not quick:
        for f in (100, 10000):
            card.cmd(f"G {f} {dbfs} s")
            time.sleep(0.3)
            res[f"tone_{f}"] = tone_metrics(sc.record(2.0), FS, f, nominal, f"{f} Hz")
        card.cmd(f"G 1000 {dbfs} sq")
        time.sleep(0.3)
        res["square_1k"] = tone_metrics(sc.record(2.0), FS, 1000, nominal, "carré 1 kHz")
        card.cmd("G 1000 -40 s")
        time.sleep(0.3)
        res["tone_1k_low"] = tone_metrics(sc.record(2.0), FS, 1000, 10 * 10 ** (-40 / 20), "1 kHz -40 dBFS")

    dc = {}
    for mv in (0, 500, -500):
        card.cmd(f"V {mv}")
        time.sleep(0.3)
        dc[mv] = dc_metrics(sc.record(1.5))
    card.cmd("S")
    res["dc"] = {
        "v0": dc[0], "v500": dc[500], "vm500": dc[-500],
        "gain": (dc[500] - dc[-500]) / 1.0,           # V (son) / V (commandé)
        "offset": dc[0],
    }
    return res


def measure_input_soundcard(card, sc, quick=False):
    """Carte son injecte dans IN1, carte stream les échantillons ADC."""
    res = {}
    card.cmd("D 1")
    try:
        # silence -> offset exact (0 V est 0 V, quel que soit le gain son)
        t = sc.play_thread(np.zeros(int(FS * 3)), lead=0.5)
        raw = card.stream(2.0)
        t.join()
        res["silence"] = noise_metrics((raw - MID) / LSB_PER_V, FS)

        levels = (0.5,) if quick else (0.5, 0.25, 0.1)
        for amp in levels:
            t = sc.play_thread(make_tone(1000, amp, 3.0), lead=0.5)
            raw = card.stream(2.0)
            t.join()
            res[f"tone_{amp}"] = tone_metrics((raw - MID) / LSB_PER_V, FS, 1000, amp,
                                              f"1 kHz {amp} V")

        if not quick:
            for f in (100, 10000):
                t = sc.play_thread(make_tone(f, 0.5, 3.0), lead=0.5)
                raw = card.stream(2.0)
                t.join()
                res[f"tone_{f}"] = tone_metrics((raw - MID) / LSB_PER_V, FS, f, 0.5, f"{f} Hz")
    finally:
        card.cmd("D 0")

    amps = [a for a in (0.5, 0.25, 0.1) if f"tone_{a}" in res]
    meas = [res[f"tone_{a}"]["amp"] for a in amps]
    slope = float(np.polyfit(amps, meas, 1)[0]) if len(amps) >= 2 else (meas[0] / amps[0])
    res["gain"] = {"slope": slope, "rel": slope / 1.0, "levels": dict(zip(amps, meas))}
    return res


# ---------------------------------------------------------------------------
# Verdicts
# ---------------------------------------------------------------------------
def _verdict(val, warn, fail, lower_is_bad=False):
    """val = métrique (ou écart en valeur absolue) ; (warn, fail) = seuils.
    lower_is_bad=True : une valeur basse est mauvaise (ex : SNR en dB)."""
    if lower_is_bad:
        return "PASS" if val >= warn else ("WARN" if val >= fail else "FAIL")
    return "PASS" if val <= warn else ("WARN" if val <= fail else "FAIL")


def evaluate(results):
    """Construit la liste des checks (channel, metric, value, unit, verdict, hint)."""
    checks = []

    def add(ch, metric, value, unit, warn, fail, nominal="0", lower_is_bad=False,
            hint_key=None, hint_extra=""):
        v = _verdict(value, warn, fail, lower_is_bad)
        limit = f">= {warn:g} / {fail:g}" if lower_is_bad else f"±{warn:g} / ±{fail:g}"
        checks.append({
            "channel": ch, "metric": metric, "value": value, "unit": unit,
            "nominal": nominal, "limit": limit,
            "verdict": v, "hint": HINTS.get(hint_key or metric.split('_')[0] + '_' + metric.split('_')[1], "") + hint_extra,
        })

    for ch in ("out0", "out1"):
        r = results.get(ch)
        if not r:
            continue
        lb = r.get("loopback")
        tn = r.get("tones", {})
        t1k = tn.get("tone_1000")
        # voie morte : le ton 1 kHz ne passe pas la boucle (OUT ou IN HS)
        if t1k is not None and t1k["no_signal"]:
            checks.append({"channel": ch, "metric": "signal 1 kHz (boucle)",
                           "value": t1k["amp"], "unit": "V",
                           "nominal": f"{t1k['nominal_amp']:g}",
                           "limit": ">= 1 %", "verdict": "FAIL", "hint": HINTS["no_signal"]})
        if lb:
            add(ch, "offset boucle (loopback)", lb["offset_mV"], "mV",
                *TH["out_offset_mV"], hint_key="out_offset")
            add(ch, "gain boucle (loopback)", (lb["gain_rel"] - 1) * 100, "%",
                *TH["out_gain_pct"], nominal="1.0", hint_key="out_gain")
        if t1k is not None and not t1k["no_signal"]:
            add(ch, "THD 1 kHz (boucle)", t1k["thd_pct"], "%",
                *TH["out_thd_pct"], nominal="< 1", hint_key="out_thd")
            add(ch, "SNR 1 kHz (boucle)", t1k["snr_db"], "dB",
                TH["out_snr_db"][0], TH["out_snr_db"][1],
                nominal=">= 50", lower_is_bad=True, hint_key="out_snr")
            for f, key in ((100, "tone_100"), (10000, "tone_10000")):
                t = tn.get(key)
                if t and not t["no_signal"]:
                    dev = 20 * np.log10(t["amp"] / t1k["amp"])
                    add(ch, f"planéité {f} Hz", abs(dev), "dB",
                        *TH["out_resp_db"], nominal="0", hint_key="out_resp")
        sq = tn.get("square_1k")
        if sq and not sq["no_signal"]:
            add(ch, "THD carré (H paires)", sq["thd_even_pct"], "%",
                *TH["out_thd_sq_pct"], nominal="< 3", hint_key="out_thd")
            add(ch, "overshoot carré", sq["sq_overshoot_pct"], "%",
                *TH["out_overshoot_pct"], nominal="< 10", hint_key="out_overshoot")
        # carte son (optionnel, --soundcard) : référence absolue
        sc = r.get("soundcard")
        if sc:
            t = sc["tone_1k"]
            add(ch, "SNR 1 kHz (absolu)", t["snr_db"], "dB",
                TH["out_snr_db"][0], TH["out_snr_db"][1],
                nominal=">= 50", lower_is_bad=True, hint_key="out_snr")
            add(ch, "offset (carte son)", t["offset"] * 1000, "mV",
                *TH["out_offset_mV"], hint_key="out_offset")

    r = results.get("in1")
    if r:
        ref = r.get("offset_ref")
        if ref:
            add("in1", "offset (réf. 0 V)", ref["offset_mV"], "mV",
                *TH["in_offset_mV"], hint_key="in_offset")
        t = r.get("tone_1k")
        if t:
            if t["no_signal"]:
                checks.append({"channel": "in1", "metric": "signal 1 kHz", "value": t["amp"],
                               "unit": "V", "nominal": f"{t['nominal_amp']:g}",
                               "limit": ">= 1 %", "verdict": "FAIL", "hint": HINTS["no_signal"]})
            else:
                add("in1", "gain", (t["gain_rel"] - 1) * 100, "%",
                    *TH["in_gain_pct"], nominal="1.0", hint_key="in_gain")
                add("in1", "THD 1 kHz", t["thd_pct"], "%",
                    *TH["in_thd_pct"], nominal="< 1", hint_key="in_thd")
    return checks


def overall_verdict(checks):
    if any(c["verdict"] == "FAIL" for c in checks):
        return "FAIL"
    if any(c["verdict"] == "WARN" for c in checks):
        return "WARN"
    return "PASS"


# ---------------------------------------------------------------------------
# Compensation
# ---------------------------------------------------------------------------
def compute_compensation(results):
    """offset LSB (à soustraire) + gain Q15 (1/gain mesuré) par voie."""
    comp = {}
    for ch in ("out0", "out1"):
        r = results.get(ch, {})
        lb = r.get("loopback", {})
        off_mV = lb.get("offset_mV", 0.0)
        # gain : relatif carte son si dispo, sinon round-trip / gain IN
        gain_rel = None
        sc = r.get("soundcard", {})
        if sc.get("dc", {}).get("gain"):
            gain_rel = sc["dc"]["gain"]
        elif lb.get("gain_rel") and results.get("in1", {}).get("gain", {}).get("rel"):
            gain_rel = lb["gain_rel"] / results["in1"]["gain"]["rel"]
        comp[ch] = {
            "offset_lsb": int(round(-off_mV * LSB_PER_V / 1000)),
            "gain_q15": int(round(GAIN_SCALE / gain_rel)) if gain_rel else GAIN_SCALE,
            "source": "loopback" + (" + carte son" if sc.get("dc") else ""),
        }
    r = results.get("in1", {})
    off_mV = r.get("silence", {}).get("offset", 0.0) * 1000
    gain_rel = r.get("gain", {}).get("rel")
    comp["in1"] = {
        "offset_lsb": int(round(-off_mV * LSB_PER_V / 1000)),
        "gain_q15": int(round(GAIN_SCALE / gain_rel)) if gain_rel else GAIN_SCALE,
        "source": "carte son (offset exact)",
    }
    comp["in0"] = dict(comp["in1"])
    comp["in0"]["source"] = "copie d'IN1 (symétrie PCB supposée)"
    return comp


def export_compensation(comp, card_id, outdir):
    json_path = os.path.join(outdir, "compensation.json")
    with open(json_path, "w") as f:
        json.dump({"card": card_id,
                   "date": datetime.datetime.now().isoformat(),
                   "offsets_lsb": {k: v["offset_lsb"] for k, v in comp.items()},
                   "gains_q15": {k: v["gain_q15"] for k, v in comp.items()},
                   "sources": {k: v["source"] for k, v in comp.items()}}, f, indent=2)
    c_path = os.path.join(outdir, "compensation.c")
    with open(c_path, "w") as f:
        f.write(f"// LEET-Modular compensation carte {card_id}\n")
        f.write(f"// généré par usbaudio_test.py le {datetime.date.today()}\n")
        f.write("// offset = LSB à soustraire, gain = Q14 signé (16384 = 1.0) à appliquer\n")
        for ch in ("out0", "out1", "in1", "in0"):
            f.write(f"#define LEET_CAL_{ch.upper()}_OFFSET  {comp[ch]['offset_lsb']}\n")
            f.write(f"#define LEET_CAL_{ch.upper()}_GAIN    {comp[ch]['gain_q15']}\n")
    return json_path, c_path


# ---------------------------------------------------------------------------
# Rapport PDF
# ---------------------------------------------------------------------------
def _fmt(v, unit=""):
    if isinstance(v, float):
        return f"{v:.4g}{unit}"
    return f"{v}{unit}"


def _plot_tone(ax, t, title):
    ax.plot(t["freqs"], 20 * np.log10(np.maximum(t["amp_spec"], 1e-9)), lw=0.8)
    ax.axvline(t["f0"], color="r", ls=":", lw=0.8)
    for h in range(2, 11):
        fh = h * t["f0"]
        if fh < t["freqs"][-1]:
            ax.axvline(fh, color="orange", ls=":", lw=0.5, alpha=0.5)
    ax.set_xlim(0, FS / 2)
    ax.set_ylim(-120, 20)
    ax.set_title(title)
    ax.set_xlabel("Hz")
    ax.set_ylabel("dBFS")
    ax.grid(True, which="both", alpha=0.3)


def _plot_wave(ax, x, fs, title, n_ms=10):
    n = min(len(x), int(fs * n_ms / 1000))
    ax.plot(np.arange(n) / fs * 1000, x[:n], lw=0.5)
    ax.set_xlim(0, n / fs * 1000)
    ax.set_title(title)
    ax.set_xlabel("ms")
    ax.set_ylabel("V")
    ax.grid(True, alpha=0.3)


def _plot_psd(ax, nm, title):
    ax.loglog(nm["freqs"], np.maximum(nm["psd"], 1e-14), lw=0.8)
    ax.set_title(title)
    ax.set_xlabel("Hz")
    ax.set_ylabel("V²/Hz")
    ax.grid(True, which="both", alpha=0.3)


def make_pdf(results, checks, comp, meta, outdir):
    pdf_path = os.path.join(outdir, "rapport.pdf")
    verdict = overall_verdict(checks)
    colors = {"PASS": "#c8e6c9", "WARN": "#fff9c4", "FAIL": "#ffcdd2"}

    with PdfPages(pdf_path) as pdf:
        # ---- page 1 : résumé ------------------------------------------------
        fig = plt.figure(figsize=(11.7, 8.3))
        fig.text(0.05, 0.95, "LEET-Modular — Rapport de mesure I/O", fontsize=16, weight="bold")
        fig.text(0.05, 0.90,
                 f"Carte : {meta['card_id']}    Date : {meta['date']}    "
                 f"Firmware : {meta.get('firmware', '?')}\n"
                 f"Verdict global : {verdict}    (simulate : {meta.get('simulated', False)})",
                 fontsize=11)
        ax = fig.add_axes([0.05, 0.08, 0.9, 0.75])
        ax.axis("off")
        cols = ["Voie", "Métrique", "Valeur", "Nominal", "Seuils", "Verdict", "Composant suspect"]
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

        # ---- pages voie : OUT0, OUT1, IN1 ------------------------------------
        for ch in ("out0", "out1", "in1"):
            r = results.get(ch)
            if not r:
                continue
            fig, axes = plt.subplots(2, 2, figsize=(11.7, 8.3))
            fig.suptitle(f"{ch.upper()} — détails", fontsize=14, weight="bold")
            if ch in ("out0", "out1"):
                sc = r.get("soundcard", {})
                t = sc.get("tone_1k")
                if t:
                    _plot_wave(axes[0][0], t["wave"], FS, f"ton 1 kHz (ampl. {t['amp']:.3f} V, offset {t['offset']*1000:.1f} mV)")
                    _plot_tone(axes[0][1], t, f"spectre (THD {t['thd_pct']:.3f} %, SNR {t['snr_db']:.1f} dB)")
                if sc.get("silence"):
                    _plot_psd(axes[1][0], sc["silence"], "bruit (silence)")
                if sc.get("dc"):
                    dc = sc["dc"]
                    axes[1][1].plot([0, 500, -500], [dc["v0"], dc["v500"], dc["vm500"]], "o-")
                    axes[1][1].plot([-500, 500], [-0.5 * dc["gain"], 0.5 * dc["gain"]], "k--", alpha=0.4)
                    axes[1][1].set_title(f"étalons DC (gain {dc['gain']:.3f})")
                    axes[1][1].set_xlabel("mV commandés")
                    axes[1][1].set_ylabel("V mesurés")
                    axes[1][1].grid(True, alpha=0.3)
            else:
                t = r.get("tone_1k") or r.get("tone_0.5")
                if t:
                    _plot_wave(axes[0][0], t["wave"], FS, f"stream IN1 (ampl. {t['amp']:.3f} V)")
                    _plot_tone(axes[0][1], t, f"spectre IN1 (THD {t['thd_pct']:.3f} %, SNR {t['snr_db']:.1f} dB)")
                if r.get("silence"):
                    _plot_psd(axes[1][0], r["silence"], "bruit IN1 (silence)")
                if r.get("gain"):
                    g = r["gain"]
                    lv = sorted(g["levels"].items())
                    axes[1][1].plot([a for a, _ in lv], [m for _, m in lv], "o-")
                    axes[1][1].plot([0, 0.6], [0, 0.6], "k--", alpha=0.4)
                    axes[1][1].set_title(f"linéarité (pente {g['slope']:.3f})")
                    axes[1][1].set_xlabel("V injectés")
                    axes[1][1].set_ylabel("V mesurés")
                    axes[1][1].grid(True, alpha=0.3)
            pdf.savefig(fig)
            plt.close(fig)

        # ---- page compensation ------------------------------------------------
        fig = plt.figure(figsize=(11.7, 8.3))
        fig.text(0.05, 0.95, "Compensation par carte", fontsize=14, weight="bold")
        ax = fig.add_axes([0.05, 0.55, 0.9, 0.3])
        ax.axis("off")
        rows = [[ch, comp[ch]["offset_lsb"], comp[ch]["gain_q15"],
                 f"{comp[ch]['gain_q15']/GAIN_SCALE:.4f}", comp[ch]["source"]]
                for ch in ("out0", "out1", "in1", "in0")]
        tbl = ax.table(cellText=rows,
                       colLabels=["Voie", "offset (LSB)", "gain (Q15)", "gain (×)", "Source"],
                       loc="center", cellLoc="left")
        tbl.auto_set_font_size(False)
        tbl.set_fontsize(10)
        tbl.scale(1, 1.6)
        fig.text(0.05, 0.45,
                 "Hypothèses : la carte son PC sert de référence (gain ≈ 1, plat 100 Hz..10 kHz).\n"
                 "IN0 non mesurable en mode USB (PA0 = D+) : compensation copiée d'IN1 (symétrie PCB).\n"
                 "Offset exact (0 V = 0 V) ; gains relatifs à la référence PC.\n"
                 "Page flash : 0x0801F800 (7 mots, magic LEET, version 1).",
                 fontsize=10, verticalalignment="top")
        pdf.savefig(fig)
        plt.close(fig)

    return pdf_path


# ---------------------------------------------------------------------------
# Modes
# ---------------------------------------------------------------------------
def run_selftest(card, args):
    print(f"== Selftest USB sur {card.port} ==")
    id_str = card.cmd("ID")
    print("  ID :", id_str)
    cal_str = card.cmd("R")
    print("  Calibration page :", cal_str)
    cal = parse_cal_reply(cal_str)
    if cal:
        for ch, v in cal.items():
            print(f"    {ch}: offset {v['offset_lsb']} LSB, gain {v['gain_q15']} Q15")
    else:
        print("    (page absente ou non calibrée)")
    pots = card.cmd("P")
    print("  Pots :", pots)
    # IN1 : demande une entrée terminée
    prompt("Terminez IN1 (câble vers GND ou source à 0 V), puis Entrée")
    card.cmd("D 1")
    raw = card.stream(2.0)
    card.cmd("D 0")
    off = float(np.mean(raw)) - MID
    rms = float(np.std(raw))
    print(f"  IN1 : offset {off/LSB_PER_V*1000:.1f} mV, bruit {rms/LSB_PER_V*1000:.2f} mV rms, "
          f"min {raw.min()} max {raw.max()}")
    if raw.min() < 16 or raw.max() > 4079:
        print("  !! IN1 saturé — vérifier le câblage / la tension d'entrée")
    print("== Selftest terminé ==")


def run_full(args):
    card = Card(args.port)
    sc = Soundcard(args.in_dev, args.out_dev)
    outdir = args.out_dir or os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                          "reports",
                                          f"usbaudio_{datetime.datetime.now():%Y%m%d_%H%M%S}")
    os.makedirs(outdir, exist_ok=True)
    meta = {"card_id": args.card_id or os.path.basename(args.port),
            "date": datetime.datetime.now().isoformat(timespec="seconds"),
            "firmware": "", "simulated": False}

    try:
        meta["firmware"] = card.cmd("ID")
        print("Firmware :", meta["firmware"])
        card.cmd("S")

        results = {}
        prompt("PHASE 1 — Loopback : branchez OUT0 sur IN1 (câble jack/stereo)")
        results["out0"] = {"loopback": measure_loopback(card)}
        prompt("PHASE 1 — Loopback : branchez OUT1 sur IN1")
        results["out1"] = {"loopback": measure_loopback(card)}

        prompt("PHASE 2 — Branchez l'ENTRÉE de la carte son PC sur OUT0")
        results["out0"]["soundcard"] = measure_output_soundcard(card, sc, args.dbfs, args.quick)
        prompt("PHASE 2 — Branchez l'ENTRÉE de la carte son PC sur OUT1")
        results["out1"]["soundcard"] = measure_output_soundcard(card, sc, args.dbfs, args.quick)

        prompt("PHASE 3 — Branchez la SORTIE de la carte son PC sur IN1")
        results["in1"] = measure_input_soundcard(card, sc, args.quick)
    finally:
        card.close()

    checks = evaluate(results)
    comp = compute_compensation(results)
    print("\n== Verdicts ==")
    for c in checks:
        print(f"  [{c['verdict']:4s}] {c['channel']:5s} {c['metric']:22s} "
              f"{_fmt(c['value'], c['unit']):>12s}  (seuil ±{c['limit'].strip('±')})")
    print(f"\nVerdict global : {overall_verdict(checks)}")

    # écriture de la compensation
    hexstr = pack_cal_page({k: v["offset_lsb"] for k, v in comp.items()},
                           {k: v["gain_q15"] for k, v in comp.items()})
    if args.no_write:
        print("\nCompensation (non gravée, --no-write) :", hexstr)
    else:
        prompt(f"Graver la compensation ? Page : {hexstr}\n"
               f"(la carte se fige ~200 ms pendant l'effacement flash)")
        card2 = Card(args.port)
        try:
            card2.cmd(f"W {hexstr}", timeout=10, flash_write=True)
            back = parse_cal_reply(card2.cmd("R"))
            if back and all(back[ch]["offset_lsb"] == comp[ch]["offset_lsb"]
                            and back[ch]["gain_q15"] == comp[ch]["gain_q15"]
                            for ch in ("out0", "out1", "in1", "in0")):
                print("Compensation gravée et vérifiée (R).")
            else:
                print("!! Lecture de contrôle divergente :", back)
        finally:
            card2.close()

    json_path, c_path = export_compensation(comp, meta["card_id"], outdir)
    pdf_path = make_pdf(results, checks, comp, meta, outdir)
    print(f"\nRapport PDF : {pdf_path}\nCompensation : {json_path}\n               {c_path}")


def run_simulate(args):
    """Pipeline complet sur des données factices (valide analyse + rapport)."""
    print("== Mode simulation (données factices, carte saine) ==")
    rng = np.random.default_rng(42)
    outdir = args.out_dir or os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                          "reports", "usbaudio_simulate")
    os.makedirs(outdir, exist_ok=True)
    meta = {"card_id": "SIMULATE", "date": datetime.datetime.now().isoformat(timespec="seconds"),
            "firmware": "OK ID LEET-USBAUDIO v1.0 96MHz 48kHz (sim)", "simulated": True}

    def rec(seconds, sig_fn, noise=0.0015):
        t = np.arange(int(FS * seconds)) / FS
        return sig_fn(t) + rng.normal(0, noise, len(t))

    def out_sig(t, off=0.008, gain=0.97, f=1000, amp=1.0, thd=0.003):
        return (off + gain * (amp * np.sin(2 * np.pi * f * t)
                              + thd * amp * np.sin(4 * np.pi * f * t)
                              + thd / 2 * amp * np.sin(6 * np.pi * f * t)))

    def in_sig(t, off=0.012, gain=1.03, f=1000, amp=0.5, thd=0.002):
        return (off + gain * (amp * np.sin(2 * np.pi * f * t)
                              + thd * amp * np.sin(4 * np.pi * f * t)))

    results = {}
    for ch, off, gain in (("out0", 0.008, 0.97), ("out1", -0.005, 1.01)):
        results[ch] = {
            "loopback": {
                "raw": {0: MID + off * LSB_PER_V, 500: MID + (off * 1000 + 500) * LSB_PER_V / 1000,
                        -500: MID + (off * 1000 - 500) * LSB_PER_V / 1000},
                "offset_mV": off * 1000,
                "gain_lsb_per_mV": gain * NOM_GAIN_IN,
                "gain_rel": gain,
            },
            "soundcard": {
                "silence": noise_metrics(rec(2.0, lambda t: np.full_like(t, off)), 0.0015),
                "tone_1k": tone_metrics(rec(2.0, lambda t: out_sig(t, off, gain)), FS, 1000, 1.0, "1 kHz"),
                "tone_100": tone_metrics(rec(2.0, lambda t: out_sig(t, off, gain, 100)), FS, 100, 1.0, "100 Hz"),
                "tone_10000": tone_metrics(rec(2.0, lambda t: out_sig(t, off, gain * 0.98, 10000)), FS, 10000, 1.0, "10 kHz"),
                "square_1k": tone_metrics(rec(2.0, lambda t: off + gain * 1.0 * np.sign(np.sin(2 * np.pi * 1000 * t))), FS, 1000, 1.0, "carré"),
                "tone_1k_low": tone_metrics(rec(2.0, lambda t: out_sig(t, off, gain, 1000, 0.1)), FS, 1000, 0.1, "1 kHz -40 dBFS"),
                "dc": {"v0": off, "v500": off + 0.5 * gain, "vm500": off - 0.5 * gain,
                       "gain": gain, "offset": off},
            },
        }
    results["in1"] = {
        "silence": noise_metrics(rec(2.0, lambda t: np.full_like(t, 0.012)), 0.0012),
        "tone_0.5": tone_metrics(rec(2.0, lambda t: in_sig(t)), FS, 1000, 0.5, "1 kHz 0.5 V"),
        "tone_0.25": tone_metrics(rec(2.0, lambda t: in_sig(t, amp=0.25)), FS, 1000, 0.25, "1 kHz 0.25 V"),
        "tone_0.1": tone_metrics(rec(2.0, lambda t: in_sig(t, amp=0.1)), FS, 1000, 0.1, "1 kHz 0.1 V"),
        "tone_100": tone_metrics(rec(2.0, lambda t: in_sig(t, f=100)), FS, 100, 0.5, "100 Hz"),
        "tone_10000": tone_metrics(rec(2.0, lambda t: in_sig(t, f=10000)), FS, 10000, 0.5, "10 kHz"),
    }
    amps = [0.5, 0.25, 0.1]
    meas = [results["in1"][f"tone_{a}"]["amp"] for a in amps]
    results["in1"]["gain"] = {"slope": float(np.polyfit(amps, meas, 1)[0]),
                              "rel": float(np.polyfit(amps, meas, 1)[0]),
                              "levels": dict(zip(amps, meas))}

    checks = evaluate(results)
    comp = compute_compensation(results)
    print("\n== Verdicts (simulation) ==")
    for c in checks:
        print(f"  [{c['verdict']:4s}] {c['channel']:5s} {c['metric']:22s} "
              f"{_fmt(c['value'], c['unit']):>12s}")
    print(f"Verdict global : {overall_verdict(checks)}")

    json_path, c_path = export_compensation(comp, meta["card_id"], outdir)
    pdf_path = make_pdf(results, checks, comp, meta, outdir)
    print(f"\nRapport PDF : {pdf_path}\nCompensation : {json_path}\n               {c_path}")


# ---------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description="LEET-Modular — mesure des voies I/O")
    ap.add_argument("--port", help="port série (ex /dev/ttyACM0)")
    ap.add_argument("--card-id", help="identifiant de la carte (défaut : nom du port)")
    ap.add_argument("--selftest", action="store_true", help="USB seul, pas de carte son")
    ap.add_argument("--simulate", action="store_true", help="pipeline offline (données factices)")
    ap.add_argument("--quick", action="store_true", help="sous-ensemble rapide")
    ap.add_argument("--no-write", action="store_true", help="ne pas graver la compensation")
    ap.add_argument("--dbfs", type=int, default=-20, help="niveau du ton de test (défaut -20)")
    ap.add_argument("--in-dev", type=int, help="index carte son (entrée)")
    ap.add_argument("--out-dev", type=int, help="index carte son (sortie)")
    ap.add_argument("--out-dir", help="dossier de sortie (défaut reports/usbaudio_<date>)")
    ap.add_argument("--list-devices", action="store_true", help="liste les cartes son")
    args = ap.parse_args()

    if args.list_devices:
        try:
            import sounddevice as sd
            print(sd.query_devices())
        except ImportError:
            sys.exit("sounddevice manquant : pip install sounddevice")
        return

    if args.simulate:
        run_simulate(args)
        return

    if not args.port:
        # auto-détection
        cands = [f"/dev/ttyACM{i}" for i in range(8) if os.path.exists(f"/dev/ttyACM{i}")]
        if len(cands) == 1:
            args.port = cands[0]
            print(f"Port auto-détecté : {args.port}")
        elif not cands:
            sys.exit("Aucun /dev/ttyACM* trouvé — branchez la carte (firmware usbaudio) ou passez --port")
        else:
            sys.exit(f"Plusieurs ports : {cands} — passez --port")

    if args.selftest:
        card = Card(args.port)
        try:
            run_selftest(card, args)
        finally:
            card.close()
        return

    run_full(args)


if __name__ == "__main__":
    main()
