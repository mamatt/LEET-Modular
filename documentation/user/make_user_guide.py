#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LEET-Modular - generate the user guide (PDF) with a rendered faceplate image.

Reads the 3D faceplate model (front-integrated2.stl), renders a flat front
view (software rasterizer, flat shading), auto-detects the panel features
(screen recess + circular holes) to place numbered markers, then builds the
user-guide PDF.

Usage:
    .venv/bin/python make_user_guide.py [--ascii]

Outputs (next to this script):
    faceplate.png
    LEET-Modular-guide-utilisateur.pdf   (French)
    LEET-Modular-user-guide.pdf          (English)

Dependencies: numpy, Pillow, fpdf2 (see .venv)
"""

import math
import os
import struct
import sys
from collections import deque

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
STL_PATH = os.path.join(REPO, "hardware", "pcb", "3D-print", "front-integrated2.stl")
OUT_PNG = os.path.join(HERE, "faceplate.png")
OUT_PDF_FR = os.path.join(HERE, "LEET-Modular-guide-utilisateur.pdf")
OUT_PDF_EN = os.path.join(HERE, "LEET-Modular-user-guide.pdf")

# marker colors: the firmware's own theme (src/res/colors.h) so the render
# matches what the screen shows for each control
MARKER_COLORS = [
    (35, 35, 35),     # 0 screen      (black, per user)
    (0, 255, 255),    # 1 encoder     (main1Color, cyan)
    (255, 51, 153),   # 2 pot pink    (potUpperRightColor)
    (255, 204, 51),   # 3 pot yellow  (potLowerLeftColor)
    (0, 68, 150),     # 4 pot blue    (navy blue, distinct from screen/pink)
    (0, 255, 0),      # 5 IN 0        (in1Color)
    (0, 255, 0),      # 6 IN 1        (in2Color)
    (255, 255, 255),  # 7 OUT 0       (out1Color)
    (255, 255, 255),  # 8 OUT 1       (out2Color)
]

# per-language texts; marker labels live here too (see assign_markers order)
TEXT = {
    "fr": {
        "subtitle": "Guide utilisateur - module Eurorack",
        "version": "Firmware MT.1.0.0",
        "footer": "LEET-Modular - guide utilisateur - MT.1.0.0",
        "intro": ("Le LEET-Modular est un module Eurorack polyvalent "
                  "(multi-modes) propulsé par une carte Sipeed Longan Nano "
                  "(GD32VF103). Il met à disposition 2 entrées CV/audio, 2 "
                  "sorties CV/audio, 3 potards, un encodeur rotatif et un "
                  "écran TFT 240x240."),
        "s1": "1. Panneau frontal",
        "legend": "Légende :",
        "s2": "2. Écran et navigation",
        "screen_desc": ("L'écran affiche en haut le logo du mode actif, le "
                        "sous-mode sélectionné, les noms des 3 potards "
                        "(haut-droite, bas-gauche, bas-droite) avec leurs "
                        "couleurs respectives (rose, jaune, bleu), un "
                        "oscilloscope et, en bas, une barre de niveau pour "
                        "chaque potard (dans sa couleur) et chaque entrée "
                        "(vert)."),
        "scope_label": "Oscilloscope :",
        "scope_cyan": ("Ligne cyan : entrée IN 1 (le CV de modulation, en "
                       "temps réel)."),
        "scope_violet": ("Ligne violet : sortie du module (amplifiée 2x "
                         "pour la lisibilité)."),
        "scope_ex": ("Exemple d'écran (mode VCO, sous-mode square fm) : "
                     "logo du mode en haut, nom du sous-mode (avec "
                     "l'indicateur Sub), oscilloscope au centre et, en "
                     "bas, les barres de niveau des pots (couleur du "
                     "pot) et des entrées (vert)."),
        "encoder_label": "Encodeur :",
        "enc_turn": "Rotation : précédent / suivant (mode principal ou sous-mode).",
        "enc_push": ("Appui court : bascule entre la sélection des modes "
                     "principaux (Main) et des sous-modes (Sub). Le mot "
                     "« Main » ou « Sub » à gauche du sous-mode indique la "
                     "sélection en cours."),
        "enc_longpress": ("Appui long (5 secondes) : sauvegarde de la "
                          "configuration. Une barre de progression apparaît "
                          "sous le sous-menu ; quand elle est pleine, la "
                          "sauvegarde s'effectue et le message « CONFIG "
                          "SAVED » s'affiche 2 secondes."),
        "restart": ("La configuration sauvegardée (mode principal + sous-mode "
              "+ calibration des potards) est restaurée au redémarrage. "
              "Sans sauvegarde, le module repart sur le mode par défaut. "
              "Voir « Sauvegarde de la configuration » plus bas."),
        "s3": "3. Entrées / sorties",
        "io_desc": ("Les 4 jacks acceptent/émettent des signaux CV ou audio "
                    "de -10 V à +10 V (0 V au milieu de la plage, référence "
                    "Eurorack)."),
        "io_in": ("IN 0 / IN 1 : les deux entrées. IN 0 porte le signal "
                  "(Audio, Note, Rate ou Gate selon le mode) ; IN 1 porte "
                  "toujours un CV de contrôle."),
        "io_out": "OUT 0 / OUT 1 : sorties, identiques (signal mono dupliqué).",
        "io_warn": ("Attention : branchez des signaux Eurorack standards "
                    "(-10/+10 V). Ne surchargez pas les entrées au-delà de "
                    "cette plage."),
        "s4":  "4. Mode Calibration (mise en service)",
        "vca_desc": ("Le VCA multiplie le signal de l'entrée IN 0 par un "
                     "gain piloté par le CV de l'entrée IN 1. Le gain est "
                     "compris entre 0 et 1 (aucune amplification)."),
        "vca_in0": "Audio (IN 0) : signal à atténuer (oscillateur, filtre, ligne de synthèse).",
        "vca_in1": ("CV (IN 1) : contrôle du gain. 0 V = muet, +5 V = gain "
                    "maximum. Brancher ici une enveloppe ou un gate pour "
                    "moduler le volume."),
        "vca_blue": "Potard bleu (bas-droite) : niveau global 0..100 %.",
        "vca_yellow": ("Potard jaune (bas-gauche) : offset (décalage) du point "
                       "0 V de la sortie, à utiliser en trim (50 % = aucun "
                       "décalage)."),
        "vca_smooth": ("Le gain est lissé (attaque de quelques millisecondes) "
                       ": les fronts de gate ne produisent pas de "
                       "claquements, même sur un signal continu."),
        "s5":  "5. Mode VCA (atténuateur piloté en tension)",
        "vcf_desc": ("Le VCF filtre le signal de l'entrée IN 0 : les fréquences "
                     "au-dessus de la coupure sont atténuées, avec un pic de "
                     "résonance réglable (effet « ring »)."),
        "vcf_cutoff": ("Potard jaune (bas-gauche) : fréquence de coupure, "
                       "~30 Hz à ~7,5 kHz (8 octaves)."),
        "vcf_reso": ("Potard bleu (bas-droite) : résonance. Plus elle est "
                     "haute, plus le pic au-dessus de la coupure est marqué ; "
                     "à fond, le filtre « ring » (stabilisé, il ne "
                     "s'auto-oscille pas)."),
        "vcf_wobble": ("Un wobble interne (0,1 à 2,5 Hz, plus marqué quand la "
                       "résonance est haute) module légèrement la coupure : "
                       "le filtre « vibre » naturellement."),
        "vcf_cv": ("CV (IN 1) : module la fréquence de coupure "
                   "(0 V = valeur du potard, ±5 V = ±4 octaves)."),
        "vcf_sub2": ("Sous-mode « 2 poles » : filtre classique, lisse, sans "
                     "distorsion."),
        "vcf_sub4": ("Sous-mode « 4 poles moog » : deux filtres en cascade "
                     "(pente plus raide) + une légère distorsion sur les "
                     "attaques (son « Moog », grunt sur les carrés)."),
        "vcf_subt": "Sous-mode « test » : passage brut (outil de développement).",
        "s6":  "6. Mode VCF (filtre passe-bas résonant)",
        "del_desc": ("Le Delay répète le signal de l'entrée IN 0 à intervalle "
                     "régulier, avec des répétitions qui décroissent et "
                     "s'assombissent progressivement (rendu doux, pas "
                     "métallique)."),
        "del_mix": ("Potard jaune (bas-gauche) : part de répétition (mix "
                    "sec/mouillé) et intensité des répétitions."),
        "del_len": ("Potard bleu (bas-droite) : durée de l'écho, ~10 ms à "
                    "~90 ms (sens horaire = plus long)."),
        "del_cv": ("CV (IN 1) : module la durée de l'écho "
                   "(0 V = valeur du potard, ±5 V = ±~23 ms)."),
        "del_tip": ("Astuce : avec une résonance haute sur le VCF en amont et "
                    "ce delay, on obtient des nappes et des « self-oscillations » "
                    "lentes très musicales."),
        "s7":  "7. Mode Delay (écho)",
        "noi_desc": ("Le générateur produit un bruit blanc. Son niveau est "
                     "réglé par le potard jaune, et il peut être "
                     "ouvert/fermé par une commande CV (porte)."),
        "noi_lvl": ("Potard jaune (bas-gauche) : niveau du bruit "
                    "(sens horaire = plus fort)."),
        "noi_in0": ("Gate (IN 0) : amplitude du bruit. -5 V = muet, "
                    "0 V = moitié, +5 V = max. Un gate carré sur cette "
                    "entrée donne des rafales de bruit."),
        "noi_in1": ("CV (IN 1) : assombrit le bruit (0 V = blanc, "
                    "+5 V = bruit grave « vent »)."),
        "s8":  "8. Mode Noise (bruit blanc)",
        "env_desc": ("Générateur d'enveloppe : un gate sur IN 0 (seuil "
                     "~ +2,3 V) déclenche Attaque - Décroissance - Sustain "
                     "- Release. Transitions linéaires, sortie 0 à +5 V."),
        "env_in0": ("Gate (IN 0) : gate de déclenchement. Front montant au-dessus "
                    "du seuil (~ +2,3 V) = nouvelle enveloppe ; front "
                    "descendant = release. Brancher un trigger (gate 5 V)."),
        "env_in1": ("CV (IN 1) : gain de sortie sur OUT 1 : 0 V = muet, "
                    "+2,5 V = 100 %, +5 V = 200 % (clamped à +10 V). "
                    "OUT 0 sort l'enveloppe brute."),
        "env_atck": "Potard rose (haut-droite) : attaque, 0 à ~185 ms.",
        "env_dcy": "Potard jaune (bas-gauche) : décroissance, 0 à ~185 ms.",
        "env_rel": "Potard bleu (bas-droite) : release, 0 à ~370 ms.",
        "env_adsr": ("Sous-mode « ADSR » : tant que le gate reste haut, le "
                     "niveau se maintient à ~50 % (2,3 V) ; au retour à "
                     "0, la release ramène la sortie à 0 V."),
        "env_adr": ("Sous-mode « ADR » : pas de sustain, la décroissance se "
                    "poursuit jusqu'à 0 V (percussions)."),
        "env_scope": ("L'écran dessine la forme de l'enveloppe (A rose, "
                      "D jaune, S gris, R bleu) avec un carré de trig en "
                      "haut à droite ; la courbe se réduit si elle "
                      "déborde du cadre."),
        "s9":  "9. Mode Env (enveloppe AD(S)R)",
        "vco_desc": ("Le VCO est l'oscillateur du module : sa hauteur suit "
                     "le CV de l'entrée IN 0 (1 V par octave). Il propose "
                     "12 sous-modes : 4 formes de base, modulables en "
                     "amplitude ou en fréquence, plus des variantes "
                     "(duty cycle, morphing, unisson de 3 oscillateurs)."),
        "vco_in0": ("Note (IN 0) : CV de hauteur (1 V/octave). 0 V = ~24 Hz, "
                    "+2 V = ~65 Hz ; la plage monte jusqu'à ~17 kHz."),
        "vco_in1": ("CV (IN 1) : CV de modulation. Rôle selon le sous-mode : "
                    "amplitude (AM), fréquence (FM), duty cycle "
                    "(square pw), morphing (tri morph) ou largeur de "
                    "détune (3x)."),
        "vco_note": "Potard rose (haut-droite) : accord fin (±1 octave environ).",
        "vco_octv": "Potard jaune (bas-gauche) : octave, +0 à +8 octaves.",
        "vco_levl": "Potard bleu (bas-droite) : profondeur de la modulation IN 1.",
        "vco_modes": ("Sous-modes : sine, sine fm, square, square fm, "
                      "square pw, square 3x, saw, saw fm, saw 3x, "
                      "triangle, tri morph, tri 3x."),
        "vco_shapes": "Formes d'onde (sortie du module) :",
        "wf_sine": "Sine",
        "wf_square": "Carré",
        "wf_saw": "Saw",
        "wf_triangle": "Triangle",
        "wf_morph": "Morph",
        "vco_morph": ("Le sous-mode « tri morph » fait glisser la forme "
                      "entre le saw inversé et le saw normal (triangle au "
                      "milieu), piloté par IN 1."),
        "s10": "10. Mode VCO (oscillateur)",
        "lfo_desc": ("Le LFO est un oscillateur lent de modulation : sa "
                     "fréquence suit le CV de l'entrée IN 0 (1 V par "
                     "octave). Il propose 10 sous-modes : 4 formes de base, "
                     "plus duty cycle, morphing, unisson de 3 oscillateurs, "
                     "reset synchronisé, sortie clock et générateur aléatoire."),
        "lfo_in0": ("Rate (IN 0) : CV de fréquence (1 V/octave). 0 V = ~5 s par "
                    "cycle ; la plage monte à ~130 Hz avec IN 0 et le pot "
                    "octave au maximum."),
        "lfo_in1": ("CV (IN 1) : CV de modulation. Rôle selon le sous-mode : "
                    "FM de la fréquence (sine/square/saw/triangle), duty "
                    "cycle, morphing, largeur de détune (3x), reset de "
                    "phase (sync) ou lissage (random)."),
        "lfo_rate": "Potard rose (haut-droite) : réglage fin de la fréquence.",
        "lfo_octv": "Potard jaune (bas-gauche) : octave, +0 à +8 octaves.",
        "lfo_levl": ("Potard bleu (bas-droite) : niveau de sortie 0 à 100 % "
                     "(et largeur de pulse en mode clock)."),
        "lfo_modes": ("Sous-modes : sine, square, saw, triangle, square "
                      "duty, tri morph, 3x unison, sync, clock, random."),
        "lfo_shapes": "Formes d'onde (sortie du module) :",
        "wf_lfo_sine": "Sine",
        "wf_lfo_square": "Carré",
        "wf_lfo_saw": "Saw",
        "wf_lfo_triangle": "Triangle",
        "wf_lfo_morph": "Morph",
        "wf_lfo_random": "Random",
        "lfo_notes": ("« sync » : un front montant sur IN 1 remet la phase "
                      "à zéro (wobble verrouillé au tempo). « clock » : "
                      "sortie pulse à la fréquence du LFO, utilisable comme "
                      "clock. « random » : valeur aléatoire tirée à chaque "
                      "cycle, lissée par IN 1."),
        "s11": "11. Mode LFO (basses fréquences)",
        "ph_desc": ("Le Phaser module la phase du signal de l'entrée IN 0 "
                    "avec un réseau de 8 all-pass en cascade dont le "
                    "balayage est fait par un LFO triangle interne. La "
                    "somme sec/mouillé crée un creux (notch) qui se "
                    "déplace dans le spectre : le « whoosh » caractéristique."),
        "ph_in0": "Audio (IN 0) : signal audio à phaseriser.",
        "ph_in1": ("CV (IN 1) : CV de profondeur (additif au potard). Brancher "
                   "un LFO module dessus pour un balayage automatique."),
        "ph_rate": ("Potard rose (haut-droite) : vitesse du balayage, "
                    "0 Hz à ~4 Hz."),
        "ph_dpth": ("Potard jaune (bas-gauche) : profondeur du balayage. "
                    "0 = notch statique ; à fond = balayage complet."),
        "ph_mix": ("Potard bleu (bas-droite) : mix sec/mouillé "
                   "(0 = signal sec, pas d'effet)."),
        "ph_tip": ("Astuce : un VCO en amont + phaser à mi-profondeur "
                   "donne des lead « talkers » ; avec le LFO du module sur "
                   "IN 1, le phaser se balaye tout seul à la vitesse du LFO."),
        "s12": "12. Mode Phaser (all-pass balayé)",
        "ch_desc": ("Le Chorus épaissit le signal de l'entrée IN 0 avec 4 "
                    "voix légèrement décalées, pilotées par un LFO sinus "
                    "interne, dans le style du Juno-106. Les deux sorties "
                    "forment une stéréo : la largeur « respire » au rythme "
                    "du balayage."),
        "ch_in0": "Audio (IN 0) : signal audio à choruser.",
        "ch_in1": ("CV (IN 1) : CV de width (profondeur du balayage). Brancher "
                   "un LFO module dessus pour une largeur qui « danse »."),
        "ch_rate": ("Potard rose (haut-droite) : vitesse du balayage, "
                    "0 Hz à ~6 Hz."),
        "ch_time": ("Potard jaune (bas-gauche) : délai de base, ~5 ms à "
                    "~30 ms (sens horaire = plus large)."),
        "ch_mix": ("Potard bleu (bas-droite) : mix sec/mouillé "
                   "(0 = signal sec, pas d'effet)."),
        "ch_tip": ("Astuce : brancher les deux sorties (OUT 0 + OUT 1) en "
                   "stéréo. À width = 0 les deux sorties sont identiques "
                   "(mono exact). Un VCO ou une nappe en amont, Time vers "
                   "20 ms, donne un son « gros » vintage."),
        "s13": "13. Mode Chorus (épaississement stéréo)",
        "s14": "14. Ordre de câblage et patches types",
        "pt_intro": ("Ordre classique de la chaîne audio : source (VCO ou "
                     "bruit) -> filtre (VCF) -> gain (VCA) -> effets de "
                     "temps (Delay) -> modulation (Phaser ou Chorus). Le "
                     "Chorus sort en stéréo (OUT 0 = gauche, OUT 1 = "
                     "droite) : le placer en fin de chaîne."),
        "pt_chain": ("Chaîne principale, jack IN 0 (audio) de chaque "
                     "module : VCO -> VCF -> VCA -> Delay -> Phaser ou "
                     "Chorus."),
        "pt_pad": ("Patch type 1, « pad » (style Juno) : VCO (triangle 3x) "
                   "-> VCF (résonance moyenne, cutoff médium) -> VCA -> "
                   "Delay (mix ~30 %, ~40 ms) -> Chorus (stéréo). "
                   "Modulation : le LFO du module sur CV IN 1 du VCF "
                   "(wobble) ; le gate du VCO sur IN 0 de l'Env, la "
                   "sortie de l'Env (OUT 0) sur CV IN 1 du VCA (gain) et "
                   "du VCF (cutoff)."),
        "pt_bass": ("Patch type 2, « basse acide » : VCO (saw) -> VCF "
                    "(résonance élevée) -> VCA, sans délai. L'enveloppe "
                    "(gate sur IN 0 de l'Env) pilote CV IN 1 du VCF "
                    "(cutoff) et du VCA (gain) : le « grondeur » vient "
                    "du 4 pôles du VCF."),
        "pt_cv": ("Rappel CV : IN 1 de chaque module est toujours le CV "
                  "de modulation (profondeur, cutoff, mix, largeur...), "
                  "le plus souvent piloté par le LFO ou l'enveloppe du "
                  "module."),
        "cal_desc": ("Le mode Calibration sert à la mise en service et au "
                     "diagnostic : tensions de référence, passages "
                     "bruts, tonalité de référence et calibration des "
                     "potards. Il ne produit pas de son musical."),
        "cal_refs": ("Sous-modes « out -10V / 0V / 3V3 / +10V » : une "
                     "tension de référence fixe sur OUT 0 et OUT 1, à "
                     "mesurer au multimètre."),
        "cal_in": ("Sous-modes « in1 to out1 » / « in2 to out1 » : "
                   "connecter OUT 0 sur IN 0 (respectivement IN 1) et "
                   "vérifier à l'oscilloscope que les deux triangles "
                   "correspondent (gain d'entrée)."),
        "cal_thru": ("Sous-mode « pass thru » : passage brut des entrées "
                     "aux sorties (mesure du bruit et du crosstalk)."),
        "cal_tone": ("Sous-mode « square 440Hz » : carré 440 Hz (La4), "
                     "pour vérifier la justesse de fréquence."),
        "cal_manual": ("Sous-modes « manual sine » / « manual CV » : "
                       "balayage manuel de la fréquence (potard rose) ou "
                       "des deux sorties (potards jaune et bleu)."),
        "cal_procedure": ("Calibration des potards : les potards ont des "
                          "zones mortes mécaniques (ils ne couvrent pas "
                          "toujours 0..100 %). Dans le sous-mode "
                          "correspondant, placer le potard en butée basse "
                          "et appuyer sur l'encodeur (capture du min), "
                          "puis en butée haute et appuyer (capture du "
                          "max) : l'échelle complète 0..100 % s'applique "
                          "ensuite dans tous les modes. Un 3e appui "
                          "relance la séquence ; une capture invalide "
                          "revient à l'échelle d'origine."),
        "cal_ur": "Pot cal UR : potard rose (haut-droite).",
        "cal_lr": "Pot cal LR : potard bleu (bas-droite).",
        "cal_ll": "Pot cal LL : potard jaune (bas-gauche).",
        "cal_ram": ("La calibration est persistée en flash avec le reste de "
                    "la configuration (voir « 15. Sauvegarde de la "
                    "configuration ») ; sans sauvegarde, elle est perdue à "
                    "la prochaine mise sous tension."),
        "s15": "15. Sauvegarde de la configuration",
        "save_desc": ("Le module peut mémoriser sa configuration dans sa "
                      "mémoire interne (flash) : elle est alors restaurée "
                      "automatiquement à chaque mise sous tension."),
        "save_contents": ("La sauvegarde contient : le mode principal, le "
                          "sous-mode et la calibration des trois potards "
                          "(valeurs min/max)."),
        "save_howto": ("Pour sauvegarder : maintenir l'encodeur appuyé "
                       "pendant 5 secondes. Une barre de progression "
                       "apparaît sous le sous-menu ; quand elle est "
                       "pleine, la sauvegarde s'effectue et le message « "
                       "CONFIG SAVED » s'affiche pendant 2 secondes. La "
                       "sortie audio est coupée le temps de l'écriture "
                       "(quelques millisecondes), puis remise."),
        "save_boot": ("Au redémarrage, le module reprend la dernière "
                      "configuration sauvegardée (mode, sous-mode et "
                      "calibration des potards). Tant qu'aucune sauvegarde "
                      "n'a été faite, il repart sur le mode par défaut. La "
                      "configuration est validée au démarrage : un "
                      "firmware qui a modifié les modes ne peut pas "
                      "planter le module (retombée sur les valeurs par "
                      "défaut). Aucun enregistrement automatique : rien "
                      "n'est écrit sans l'appui long."),
        "labels": [
            "Écran TFT 240x240",
            "Encodeur (rotatif + poussoir)",
            "Potard rose (haut-droite)",
            "Potard jaune (bas-gauche)",
            "Potard bleu (bas-droite)",
            "Jack IN 0",
            "Jack IN 1",
            "Jack OUT 0",
            "Jack OUT 1",
        ],
    },
    "en": {
        "subtitle": "User guide - Eurorack module",
        "version": "Firmware MT.1.0.0",
        "footer": "LEET-Modular - user guide - MT.1.0.0",
        "intro": ("LEET-Modular is a versatile multi-mode Eurorack module "
                  "driven by a Sipeed Longan Nano board (GD32VF103). It "
                  "provides 2 CV/audio inputs, 2 CV/audio outputs, 3 "
                  "potentiometers, a rotary encoder and a 240x240 TFT "
                  "screen."),
        "s1": "1. Front panel",
        "legend": "Legend:",
        "s2": "2. Screen & navigation",
        "screen_desc": ("The screen shows the active mode logo at the top, "
                        "the selected sub-mode, the names of the 3 pots "
                        "(top-right, bottom-left, bottom-right) with their "
                        "respective colors (pink, yellow, blue), an "
                        "oscilloscope and, at the bottom, a level bar for "
                        "each pot (in its color) and each input (green)."),
        "scope_label": "Oscilloscope:",
        "scope_cyan": ("Cyan line: IN 1 input (the modulation CV, in real "
                       "time)."),
        "scope_violet": ("Purple line: module output (amplified 2x for "
                         "readability)."),
        "scope_ex": ("Screen example (VCO mode, square fm sub-mode): "
                     "mode logo on top, sub-mode name (with the Sub "
                     "indicator), oscilloscope in the middle and, at the "
                     "bottom, the level bars of the pots (in the pot "
                     "color) and the inputs (green)."),
        "encoder_label": "Encoder:",
        "enc_turn": "Turn: previous / next (main mode or sub-mode).",
        "enc_push": ("Short push: toggles between selecting main modes "
                     "(Main) and sub-modes (Sub). The word \"Main\" or "
                     "\"Sub\" to the left of the sub-mode shows the "
                     "current selection."),
        "enc_longpress": ("Long press (5 seconds): saves the configuration. "
                          "A progress bar appears under the sub-mode label; "
                          "when it is full, the save happens and the "
                          "message \"CONFIG SAVED\" is shown for 2 seconds."),
        "restart": ("The saved configuration (main mode + sub-mode + pot "
              "calibration) is restored on power-up. Without a save, the "
              "module starts on the default mode. See \"12. Saving the "
              "configuration\" below."),
        "s3": "3. Inputs / outputs",
        "io_desc": ("The 4 jacks accept/emit CV or audio signals from -10 V "
                    "to +10 V (0 V in the middle of the range, Eurorack "
                    "standard)."),
        "io_in": ("IN 0 / IN 1: the two inputs. IN 0 carries the signal "
                  "(Audio, Note, Rate or Gate depending on the mode); IN 1 "
                  "always carries a control CV."),
        "io_out": "OUT 0 / OUT 1: outputs, identical (duplicated mono signal).",
        "io_warn": ("Warning: connect standard Eurorack signals (-10/+10 V). "
                    "Do not exceed this range on the inputs."),
        "s4":  "4. Calibration mode (setup)",
        "vca_desc": ("The VCA multiplies the IN 0 signal by a gain "
                     "controlled by the CV on IN 1. The gain is between 0 "
                     "and 1 (no amplification)."),
        "vca_in0": "Audio (IN 0): signal to attenuate (oscillator, filter, synth chain).",
        "vca_in1": ("CV (IN 1): gain control. 0 V = silent, +5 V = maximum gain. "
                    "Connect an envelope or a gate here to modulate the "
                    "volume."),
        "vca_blue": "Blue pot (bottom-right): global level 0..100 %.",
        "vca_yellow": ("Yellow pot (bottom-left): offset of the 0 V point "
                       "of the output, to be used as a trim (50 % = no "
                       "offset)."),
        "vca_smooth": ("The gain is smoothed (a few milliseconds attack): "
                       "gate edges produce no clicks, even on a continuous "
                       "signal."),
        "s5":  "5. VCA mode (voltage-controlled attenuator)",
        "vcf_desc": ("The VCF filters the IN 0 signal: frequencies above the "
                     "cutoff are attenuated, with an adjustable resonance "
                     "peak (the « ring » effect)."),
        "vcf_cutoff": ("Yellow pot (bottom-left): cutoff frequency, ~30 Hz to "
                       "~7.5 kHz (8 octaves)."),
        "vcf_reso": ("Blue pot (bottom-right): resonance. The higher it is, "
                     "the "
                     "sharper the peak above the cutoff; at maximum the "
                     "filter « rings » (stable - it never self-oscillates)."),
        "vcf_wobble": ("An internal wobble (0.1 to 2.5 Hz, more pronounced "
                       "at high resonance) gently modulates the cutoff, so "
                       "the filter « vibrates » naturally."),
        "vcf_cv": ("CV (IN 1): modulates the cutoff frequency "
                   "(0 V = pot value, ±5 V = ±4 octaves)."),
        "vcf_sub2": ("Sub-mode « 2 poles »: classic, smooth filter, no "
                     "distortion."),
        "vcf_sub4": ("Sub-mode « 4 poles moog »: two cascaded filters "
                     "(steeper slope) + a slight distortion on the attacks "
                     "(the « Moog » sound, grunt on square waves)."),
        "vcf_subt": "Sub-mode « test »: raw passthrough (development tool).",
        "s6":  "6. VCF mode (resonant low-pass filter)",
        "del_desc": ("The Delay repeats the IN 0 signal at regular intervals; "
                     "the repeats decay and progressively darken (soft, "
                     "non-metallic character)."),
        "del_mix": ("Yellow pot (bottom-left): repeat amount (dry/wet mix) "
                    "and echo intensity."),
        "del_len": ("Blue pot (bottom-right): echo time, ~10 ms to ~90 ms "
                    "(clockwise = longer)."),
        "del_cv": ("CV (IN 1): modulates the echo time "
                   "(0 V = pot value, ±5 V = ±~23 ms)."),
        "del_tip": ("Tip: a high-resonance VCF upstream, followed by this "
                    "delay, gives very musical slow self-oscillation pads."),
        "s7":  "7. Delay mode (echo)",
        "noi_desc": ("The generator produces white noise. Its level is set "
                     "by the yellow pot, and it can be opened/closed with a "
                     "CV control (gate)."),
        "noi_lvl": ("Yellow pot (bottom-left): noise level "
                    "(clockwise = louder)."),
        "noi_in0": ("Gate (IN 0): noise amplitude. -5 V = silent, "
                    "0 V = half, +5 V = max. A square gate on this "
                    "input gives bursts of noise."),
        "noi_in1": ("CV (IN 1): darkens the noise (0 V = white, "
                    "+5 V = low « wind » noise)."),
        "s8":  "8. Noise mode (white noise)",
        "env_desc": ("Envelope generator: a gate on IN 0 (threshold "
                     "~ +2.3 V) triggers Attack - Decay - Sustain - "
                     "Release. Linear transitions, output 0 to +5 V."),
        "env_in0": ("Gate (IN 0): gate/trigger input. Rising edge above the "
                    "threshold (~ +2.3 V) = new envelope; falling edge "
                    "= release. Connect a trigger (5 V gate)."),
        "env_in1": ("CV (IN 1): output gain on OUT 1: 0 V = muted, "
                    "+2.5 V = 100 %, +5 V = 200 % (clamped at +10 V). "
                    "OUT 0 carries the raw envelope."),
        "env_atck": "Pink pot (top-right): attack, 0 to ~185 ms.",
        "env_dcy": "Yellow pot (bottom-left): decay, 0 to ~185 ms.",
        "env_rel": "Blue pot (bottom-right): release, 0 to ~370 ms.",
        "env_adsr": ("ADSR sub-mode: while the gate stays high, the level "
                     "holds at ~50 % (2.3 V); when it falls, the release "
                     "brings the output back to 0 V."),
        "env_adr": ("ADR sub-mode: no sustain, the decay runs all the way "
                    "to 0 V (percussion)."),
        "env_scope": ("The screen draws the envelope shape (A pink, D "
                      "yellow, S grey, R blue) with a trig square in the "
                      "top-right corner; the curve shrinks when it would "
                      "overflow the frame."),
        "s9":  "9. Env mode (AD(S)R envelope)",
        "vco_desc": ("The VCO is the module's oscillator: its pitch follows "
                     "the IN 0 input CV (1 V per octave). It offers 12 "
                     "sub-modes: 4 base waveforms, amplitude- or "
                     "frequency-modulable, plus variants (duty cycle, "
                     "morphing, 3-oscillator unison)."),
        "vco_in0": ("Note (IN 0): pitch CV (1 V/octave). 0 V = ~24 Hz, "
                    "+2 V = ~65 Hz; the range goes up to ~17 kHz."),
        "vco_in1": ("CV (IN 1): modulation CV. Role depends on the sub-mode: "
                    "amplitude (AM), frequency (FM), duty cycle "
                    "(square pw), morphing (tri morph) or detune width "
                    "(3x)."),
        "vco_note": "Pink pot (top-right): fine tune (about ±1 octave).",
        "vco_octv": "Yellow pot (bottom-left): octave, +0 to +8 octaves.",
        "vco_levl": "Blue pot (bottom-right): IN 1 modulation depth.",
        "vco_modes": ("Sub-modes: sine, sine fm, square, square fm, "
                      "square pw, square 3x, saw, saw fm, saw 3x, "
                      "triangle, tri morph, tri 3x."),
        "vco_shapes": "Waveforms (module output):",
        "wf_sine": "Sine",
        "wf_square": "Square",
        "wf_saw": "Saw",
        "wf_triangle": "Triangle",
        "wf_morph": "Morph",
        "vco_morph": ("The « tri morph » sub-mode slides the shape between "
                      "reverse saw and saw (triangle in the middle), "
                      "driven by IN 1."),
        "s10": "10. VCO mode (oscillator)",
        "lfo_desc": ("The LFO is a slow modulation oscillator: its rate "
                     "follows the CV on input IN 0 (1 V per octave). It "
                     "offers 10 sub-modes: 4 base waveforms, plus duty "
                     "cycle, morphing, 3-oscillator unison, synced reset, "
                     "clock output and a random generator."),
        "lfo_in0": ("Rate (IN 0): rate CV (1 V/octave). 0 V = ~5 s per cycle; "
                    "the range goes up to ~130 Hz with this input and the "
                    "octave pot at maximum."),
        "lfo_in1": ("CV (IN 1): modulation CV. Role depends on the sub-mode: "
                    "rate FM (sine/square/saw/triangle), duty cycle, "
                    "morphing, detune width (3x), phase reset (sync) or "
                    "smoothing (random)."),
        "lfo_rate": "Pink pot (top-right): fine rate adjustment.",
        "lfo_octv": "Yellow pot (bottom-left): octave, +0 to +8 octaves.",
        "lfo_levl": ("Blue pot (bottom-right): output level 0 to 100 % "
                     "(and pulse width in clock mode)."),
        "lfo_modes": ("Sub-modes: sine, square, saw, triangle, square "
                      "duty, tri morph, 3x unison, sync, clock, random."),
        "lfo_shapes": "Waveforms (module output) :",
        "wf_lfo_sine": "Sine",
        "wf_lfo_square": "Square",
        "wf_lfo_saw": "Saw",
        "wf_lfo_triangle": "Triangle",
        "wf_lfo_morph": "Morph",
        "wf_lfo_random": "Random",
        "lfo_notes": ("« sync »: a rising edge on IN 1 resets the phase to "
                      "zero (tempo-locked wobble). « clock »: pulse output "
                      "at the LFO rate, usable as a clock. « random »: a "
                      "new random value each cycle, smoothed by IN 1."),
        "s11": "11. LFO mode (low frequencies)",
        "ph_desc": ("The Phaser modulates the phase of the IN 0 signal with "
                    "a network of 8 cascaded all-pass filters, swept by an "
                    "internal triangle LFO. The dry/wet sum creates a notch "
                    "that travels through the spectrum: the characteristic "
                    "« whoosh »."),
        "ph_in0": "Audio (IN 0): audio signal to phase.",
        "ph_in1": ("CV (IN 1): depth CV (added to the pot). Connect the module "
                   "LFO here for an automatic sweep."),
        "ph_rate": ("Pink pot (top-right): sweep rate, 0 Hz to ~4 Hz."),
        "ph_dpth": ("Yellow pot (bottom-left): sweep depth. 0 = static "
                    "notch; full = complete sweep."),
        "ph_mix": ("Blue pot (bottom-right): dry/wet mix (0 = dry signal, "
                   "no effect)."),
        "ph_tip": ("Tip: a VCO upstream + phaser at mid depth gives "
                   "« talking » leads; with the module LFO on IN 1 the "
                   "phaser sweeps itself at the LFO rate."),
        "s12": "12. Phaser mode (swept all-pass)",
        "ch_desc": ("The Chorus thickens the IN 0 signal with 4 slightly "
                    "delayed voices, driven by an internal sine LFO, in "
                    "the style of the Juno-106. The two outputs form a "
                    "stereo pair: the width « breathes » at the sweep "
                    "rate."),
        "ch_in0": "Audio (IN 0): audio signal to chorus.",
        "ch_in1": ("CV (IN 1): width CV (sweep depth). Connect the module LFO "
                   "here for a width that « dances »."),
        "ch_rate": ("Pink pot (top-right): sweep rate, 0 Hz to ~6 Hz."),
        "ch_time": ("Yellow pot (bottom-left): base delay, ~5 ms to ~30 ms "
                    "(clockwise = wider)."),
        "ch_mix": ("Blue pot (bottom-right): dry/wet mix (0 = dry signal, "
                   "no effect)."),
        "ch_tip": ("Tip: use both outputs (OUT 0 + OUT 1) in stereo. At "
                   "width = 0 the two outputs are identical (exact mono). "
                   "A VCO or pad upstream, Time near 20 ms, gives a thick "
                   "vintage sound."),
        "s13": "13. Chorus mode (stereo thickening)",
        "s14": "14. Patching order and example patches",
        "pt_intro": ("Classical order of the audio chain: source (VCO or "
                     "noise) -> filter (VCF) -> gain (VCA) -> time "
                     "effects (Delay) -> modulation (Phaser or Chorus). "
                     "The Chorus outputs stereo (OUT 0 = left, OUT 1 = "
                     "right): put it at the end of the chain."),
        "pt_chain": ("Main chain, jack IN 0 (audio) of each module: VCO "
                     "-> VCF -> VCA -> Delay -> Phaser or Chorus."),
        "pt_pad": ("Example patch 1, « pad » (Juno style): VCO (triangle "
                   "3x) -> VCF (mid resonance, mid cutoff) -> VCA -> "
                   "Delay (mix ~30 %, ~40 ms) -> Chorus (stereo). "
                   "Modulation: the module LFO on the VCF CV IN 1 "
                   "(wobble); the VCO gate on the Env IN 0, the Env "
                   "output (OUT 0) on the VCA CV IN 1 (gain) and the "
                   "VCF CV IN 1 (cutoff)."),
        "pt_bass": ("Example patch 2, « acid bass »: VCO (saw) -> VCF "
                    "(high resonance) -> VCA, no delay. The envelope "
                    "(gate on the Env IN 0) drives the VCF CV IN 1 "
                    "(cutoff) and the VCA CV IN 1 (gain): the « growl » "
                    "comes from the 4-pole VCF."),
        "pt_cv": ("CV reminder: IN 1 of every module is always the "
                  "modulation CV (depth, cutoff, mix, width...), "
                  "usually driven by the module LFO or envelope."),
        "cal_desc": ("The Calibration mode is for setup and diagnostics: "
                     "reference voltages, pass-through, a reference tone "
                     "and pot calibration. It does not make musical sound."),
        "cal_refs": ("« out -10V / 0V / 3V3 / +10V » sub-modes: a fixed "
                     "reference voltage on OUT 0 and OUT 1, to be "
                     "measured with a multimeter."),
        "cal_in": ("« in1 to out1 » / « in2 to out1 » sub-modes: connect "
                   "OUT 0 to IN 0 (respectively IN 1) and check on the "
                   "oscilloscope that the two triangles match (input "
                   "gain)."),
        "cal_thru": ("« pass thru » sub-mode: raw pass-through of the "
                     "inputs to the outputs (noise and crosstalk "
                     "measurement)."),
        "cal_tone": ("« square 440Hz » sub-mode: a 440 Hz square wave "
                     "(A4), to check frequency accuracy."),
        "cal_manual": ("« manual sine » / « manual CV » sub-modes: manual "
                       "frequency sweep (pink pot) or both outputs "
                       "(yellow and blue pots)."),
        "cal_procedure": ("Pot calibration: the pots have mechanical dead "
                          "zones (they do not always cover 0..100 %). In "
                          "the matching sub-mode, put the pot at its low "
                          "detent and push the encoder (captures the min), "
                          "then at its high detent and push (captures the "
                          "max): the full 0..100 % scale is then applied "
                          "in every mode. A 3rd push restarts the "
                          "sequence; an invalid capture reverts to the "
                          "original scale."),
        "cal_ur": "Pot cal UR: pink pot (top-right).",
        "cal_lr": "Pot cal LR: blue pot (bottom-right).",
        "cal_ll": "Pot cal LL: yellow pot (bottom-left).",
        "cal_ram": ("The calibration is stored in flash with the rest of "
                    "the configuration (see \"15. Saving the "
                    "configuration\"); without a save, it is lost on the "
                    "next power-up."),
        "s15": "15. Saving the configuration",
        "save_desc": ("The module can store its configuration in its "
                      "internal memory (flash): it is then restored "
                      "automatically at every power-up."),
        "save_contents": ("The saved configuration contains: the main "
                          "mode, the sub-mode and the calibration of the "
                          "three pots (min/max values)."),
        "save_howto": ("To save: hold the encoder button down for 5 "
                       "seconds. A progress bar appears under the "
                       "sub-mode label; when it is full, the save "
                       "happens and the message \"CONFIG SAVED\" is "
                       "shown for 2 seconds. The audio output is muted "
                       "for the write (a few milliseconds), then "
                       "restored."),
        "save_boot": ("On power-up, the module resumes the last saved "
                      "configuration (mode, sub-mode and pot "
                      "calibration). Until a save has been made, it "
                      "starts on the default mode. The configuration is "
                      "validated at boot: a firmware that changed the "
                      "modes cannot crash the module (it falls back to "
                      "the defaults). No automatic saving: nothing is "
                      "written without the long press."),
        "labels": [
            "240x240 TFT screen",
            "Encoder (rotary + push)",
            "Pink pot (top-right)",
            "Yellow pot (bottom-left)",
            "Blue pot (bottom-right)",
            "Jack IN 0",
            "Jack IN 1",
            "Jack OUT 0",
            "Jack OUT 1",
        ],
    },
}


# ----------------------------------------------------------------------------
# STL parsing (binary)
# ----------------------------------------------------------------------------
def load_stl(path):
    with open(path, "rb") as f:
        data = f.read()
    n = struct.unpack_from("<I", data, 80)[0]
    need = 84 + n * 50
    if len(data) < need:
        raise SystemExit("STL too short for %d triangles" % n)
    block = np.ascontiguousarray(
        np.frombuffer(data, dtype=np.uint8, offset=84, count=n * 50).reshape(n, 50)[:, :48]
    ).view(np.float32).reshape(n, 12)
    normal = block[:, 0:3]
    verts = block[:, 3:12].reshape(n, 3, 3)
    return verts, normal


# ----------------------------------------------------------------------------
# software renderer (orthographic front view, flat shading, z-buffer)
# ----------------------------------------------------------------------------
def make_basis(cam_dir, up_hint):
    cam = np.asarray(cam_dir, np.float64)
    cam /= np.linalg.norm(cam)
    up = np.asarray(up_hint, np.float64)
    up = up - np.dot(up, cam) * cam
    up /= np.linalg.norm(up)
    # screen axes: with cam = view direction (into the scene) and up, the
    # camera's right is cross(cam, up) (right-handed, non-mirrored view)
    right = np.cross(cam, up)
    right /= np.linalg.norm(right)
    return right, up, cam


def render_view(verts, normals, cam_dir, up_hint, W, H, light_dir=(0.35, 0.5, 0.8),
                min_bbox_area=4.0):
    """Render the model from cam_dir; returns (canvas HxWx3, depth HxW)."""
    right, up, cam = make_basis(cam_dir, up_hint)
    V = verts.reshape(-1, 3)
    X = (V @ right).reshape(-1, 3)
    Y = (V @ up).reshape(-1, 3)
    Z = (V @ cam).reshape(-1, 3)

    xs = X.min(), X.max()
    ys = Y.min(), Y.max()
    span = max(xs[1] - xs[0], ys[1] - ys[0])
    scale = min(W, H) / span * 0.94
    offx = (W - (xs[1] - xs[0]) * scale) / 2 - xs[0] * scale
    offy = (H - (ys[1] - ys[0]) * scale) / 2 - ys[0] * scale
    X = X * scale + offx
    Y = (H - 1 - (Y * scale + offy))  # flip y for image coords
    Z = Z.astype(np.float32)

    zb = np.full((H, W), np.inf, np.float32)
    img = np.zeros((H, W, 3), np.float32)
    L = np.asarray(light_dir, np.float64)
    L /= np.linalg.norm(L)

    # vectorized prefilter: skip degenerate / off-screen / too-small triangles
    x0 = np.clip(np.floor(X.min(axis=1)).astype(np.int64), 0, W - 1)
    x1 = np.clip(np.ceil(X.max(axis=1)).astype(np.int64), 0, W - 1)
    y0 = np.clip(np.floor(Y.min(axis=1)).astype(np.int64), 0, H - 1)
    y1 = np.clip(np.ceil(Y.max(axis=1)).astype(np.int64), 0, H - 1)
    bbox_area = (x1 - x0 + 1) * (y1 - y0 + 1)
    keep = (bbox_area >= min_bbox_area)
    idx = np.where(keep)[0]
    if idx.size == 0:
        return img, zb

    Ld = np.maximum(0.0, normals[idx] @ L)
    color = ((0.22 + 0.78 * Ld)[:, None] * np.array((0.93, 0.93, 0.91)))

    X, Y, Z = X[idx], Y[idx], Z[idx]
    x0, x1, y0, y1 = x0[idx], x1[idx], y0[idx], y1[idx]

    for k in range(idx.size):
        ax, ay, az = float(X[k, 0]), float(Y[k, 0]), float(Z[k, 0])
        bx, by, bz = float(X[k, 1]), float(Y[k, 1]), float(Z[k, 1])
        cx, cy, cz = float(X[k, 2]), float(Y[k, 2]), float(Z[k, 2])
        sx0, sx1, sy0, sy1 = int(x0[k]), int(x1[k]), int(y0[k]), int(y1[k])

        px = np.arange(sx0, sx1 + 1) + 0.5
        py = np.arange(sy0, sy1 + 1) + 0.5
        gx, gy = np.meshgrid(px, py)

        # edge functions; at vertex A they give the doubled signed triangle
        # area, which is the correct barycentric denominator
        e0 = (cx - bx) * (gy - by) - (cy - by) * (gx - bx)
        e1 = (ax - cx) * (gy - cy) - (ay - cy) * (gx - cx)
        e2 = (bx - ax) * (gy - ay) - (by - ay) * (gx - ax)
        area2 = (cx - bx) * (ay - by) - (cy - by) * (ax - bx)
        if abs(area2) < 1e-6:
            continue
        inv = 1.0 / area2
        b0, b1, b2 = e0 * inv, e1 * inv, e2 * inv
        inside = (
            (b0 >= 0) & (b1 >= 0) & (b2 >= 0)
            | (b0 <= 0) & (b1 <= 0) & (b2 <= 0)
        )
        if not inside.any():
            continue
        z = b0 * az + b1 * bz + b2 * cz
        sl = (slice(sy0, sy1 + 1), slice(sx0, sx1 + 1))
        sub_zb = zb[sl]
        mask = inside & (z < sub_zb)
        if not mask.any():
            continue
        img[sl][mask] = color[k]
        zb[sl][mask] = z[mask]

    return img, zb


def depth_edges(zb):
    """count of depth discontinuities - proxy for 'how many features' a view has."""
    f = np.isfinite(zb)
    if f.sum() < 100:
        return 0
    dz = np.abs(np.diff(zb, axis=1))
    dy = np.abs(np.diff(zb, axis=0))
    return int(np.sum((dz > 1e-3) & np.isfinite(dz)) + np.sum((dy > 1e-3) & np.isfinite(dy)))


# ----------------------------------------------------------------------------
# feature detection (holes deeper than the front face) -> numbered markers
# ----------------------------------------------------------------------------
def connected_components(mask):
    H, W = mask.shape
    labels = np.zeros((H, W), np.int32)
    comps = []
    cur = 0
    for y in range(H):
        for x in range(W):
            if mask[y, x] and labels[y, x] == 0:
                cur += 1
                q = deque([(y, x)])
                labels[y, x] = cur
                pix = []
                while q:
                    cy, cx = q.popleft()
                    pix.append((cy, cx))
                    for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                        ny, nx = cy + dy, cx + dx
                        if 0 <= ny < H and 0 <= nx < W and mask[ny, nx] and labels[ny, nx] == 0:
                            labels[ny, nx] = cur
                            q.append((ny, nx))
                comps.append(pix)
    return comps


def flood_background(inf_mask):
    """flood-fill the border-connected void (the background) - everything
    else in the void is an enclosed feature (screen recess or through-hole)."""
    H, W = inf_mask.shape
    bg = np.zeros((H, W), bool)
    dq = deque()
    for x in range(W):
        if inf_mask[0, x] and not bg[0, x]:
            bg[0, x] = True; dq.append((0, x))
        if inf_mask[H - 1, x] and not bg[H - 1, x]:
            bg[H - 1, x] = True; dq.append((H - 1, x))
    for y in range(H):
        if inf_mask[y, 0] and not bg[y, 0]:
            bg[y, 0] = True; dq.append((y, 0))
        if inf_mask[y, W - 1] and not bg[y, W - 1]:
            bg[y, W - 1] = True; dq.append((y, W - 1))
    while dq:
        y, x = dq.popleft()
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            ny, nx = y + dy, x + dx
            if 0 <= ny < H and 0 <= nx < W and inf_mask[ny, nx] and not bg[ny, nx]:
                bg[ny, nx] = True
                dq.append((ny, nx))
    return bg


def detect_features(enclosed, W, H):
    """enclosed void regions (screen recess + through-holes) ->
    list of (cx, cy, area, bw, bh)."""
    if enclosed.sum() < 100:
        return []
    min_area = 0.0003 * W * H
    out = []
    for pix in connected_components(enclosed):
        a = len(pix)
        if a < min_area:
            continue
        ys = [p[0] for p in pix]
        xs = [p[1] for p in pix]
        y0, y1, x0, x1 = min(ys), max(ys), min(xs), max(xs)
        out.append(((x0 + x1) / 2, (y0 + y1) / 2, a, x1 - x0 + 1, y1 - y0 + 1))
    return out


def assign_markers(features, W, H):
    """map detected features to the marker labels (TEXT[lang]["labels"]):
    screen = largest region (label 0); the rest are holes clustered into
    rows (top->bottom, 2 per row, left then right) -> labels 1..8.
    Returns {label_index: (cx, cy)} or None if nothing was detected."""
    if not features:
        return None
    order = sorted(range(len(features)), key=lambda i: -features[i][2])
    screen_i = order[0]
    rest = [i for i in range(len(features)) if i != screen_i]
    rest.sort(key=lambda i: features[i][1])
    rows = []
    for i in rest:
        if rows and features[i][1] - features[rows[-1][-1]][1] < H * 0.07:
            rows[-1].append(i)
        else:
            rows.append([i])
    pos = {0: (features[screen_i][0], features[screen_i][1])}
    label = 1
    for row in rows:
        row.sort(key=lambda i: features[i][0])
        for i in row:
            pos[label] = (features[i][0], features[i][1])
            label += 1
    return pos


def ascii_preview(img, w=72):
    h = int(img.shape[0] / img.shape[1] * w)
    small = np.asarray(Image.fromarray(img).resize((w, h)))
    lum = small.mean(axis=2)
    chars = " .:-=+*#%@"
    out = []
    for row in lum:
        out.append("".join(chars[min(9, int((255 - v) / 26))] for v in row))
    return "\n".join(out)


# ----------------------------------------------------------------------------
# main
# ----------------------------------------------------------------------------
def main():
    show_ascii = "--ascii" in sys.argv
    print("loading %s" % STL_PATH)
    verts, normals = load_stl(STL_PATH)
    print("  %d triangles" % len(verts))

    # the faceplate is a slab: smallest bbox axis = view axis
    all_v = verts.reshape(-1, 3)
    lo, hi = all_v.min(axis=0), all_v.max(axis=0)
    span = hi - lo
    d_axis = int(span.argmin())
    up_axis = int(span.argmax())
    print("  bbox span: %s (view axis = %d)" % (np.round(span, 2), d_axis))

    # try both signs of the view axis, pick the side with more features
    best = None
    for sign in (1, -1):
        cam_dir = np.zeros(3)
        cam_dir[d_axis] = float(sign)
        up_hint = np.zeros(3)
        up_hint[up_axis] = 1.0
        img, zb = render_view(verts, normals, cam_dir, up_hint, 160, 200,
                              min_bbox_area=0.5)
        score = depth_edges(zb)
        print("  cam dir axis%d*%+d: edge features = %d" % (d_axis, sign, score))
        if best is None or score > best[0]:
            best = (score, sign)
    print("  chosen view: axis %d * %+d" % (d_axis, best[1]))

    # full-resolution render (portrait)
    H, W = 960, 800
    cam_dir = np.zeros(3)
    cam_dir[d_axis] = float(best[1])
    up_hint = np.zeros(3)
    up_hint[up_axis] = 1.0
    img, zb = render_view(verts, normals, cam_dir, up_hint, W, H)

    # composite: light background, panel where finite, enclosed voids
    # (screen recess + through-holes) filled dark so they read as screen/holes
    inf = ~np.isfinite(zb)
    bg = np.full((H, W, 3), (250, 250, 250), np.float32)
    canvas = np.where(np.isfinite(zb)[..., None], img, bg)
    enclosed = inf & ~flood_background(inf)
    canvas[enclosed] = (40, 44, 52)
    canvas_u8 = np.clip(canvas, 0, 255).astype(np.uint8)
    if show_ascii:
        print(ascii_preview(canvas_u8))
    canvas_img = Image.fromarray(canvas_u8, "RGB")

    # feature detection + numbered markers
    feats = detect_features(enclosed, W, H)
    if show_ascii:
        for f in feats:
            print("  feature at (%6.1f, %6.1f) area=%7d" % f[:3])
    pos = assign_markers(feats, W, H)
    draw = ImageDraw.Draw(canvas_img)
    if pos:
        r = int(W * 0.045)
        try:
            font = ImageFont.truetype(
                "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", int(r * 1.15))
        except Exception:
            font = ImageFont.load_default()
        for i in sorted(pos.keys()):
            cx, cy = pos[i]
            col = MARKER_COLORS[i]
            # colored ring (firmware theme) with dark edge, white center,
            # dark number
            draw.ellipse([cx - r, cy - r, cx + r, cy + r],
                         fill=col, outline=(35, 35, 35), width=4)
            draw.ellipse([cx - r + 12, cy - r + 12, cx + r - 12, cy + r - 12],
                         fill=(255, 255, 255), outline=(35, 35, 35), width=2)
            draw.text((cx, cy), str(i), fill=(40, 40, 40), anchor="mm", font=font)
    else:
        print("  WARNING: feature detection failed - no markers drawn")

    canvas_img.save(OUT_PNG)
    print("wrote %s" % OUT_PNG)

    marker_ids = sorted(pos.keys()) if pos else []
    for lang, out in (("fr", OUT_PDF_FR), ("en", OUT_PDF_EN)):
        build_pdf(lang, marker_ids, out)
        print("wrote %s" % out)


# ----------------------------------------------------------------------------
# PDF
# ----------------------------------------------------------------------------
def build_pdf(lang, marker_ids, out_path):
    from fpdf import FPDF
    T = TEXT[lang]

    class PDF(FPDF):
        def footer(self):
            self.set_y(-12)
            self.set_font("helvetica", "I", 8)
            self.cell(0, 10, T["footer"], align="C")

    pdf = PDF(format="A4")
    pdf.set_auto_page_break(auto=True, margin=18)
    pdf.add_page()

    def h1(t):
        pdf.set_x(pdf.l_margin)
        pdf.set_font("helvetica", "B", 15)
        pdf.ln(4)
        pdf.multi_cell(0, 8, t)

    def h1_module(t, est_mm):
        # Module sections must not be split across two pages: if the section
        # (estimated height) does not fit below the current position, start
        # it on a fresh page.
        if pdf.get_y() + est_mm > pdf.h - pdf.b_margin:
            pdf.add_page()
        h1(t)

    def para(t):
        pdf.set_x(pdf.l_margin)
        pdf.set_font("helvetica", "", 10.5)
        pdf.multi_cell(0, 5.5, t)
        pdf.ln(1)

    def logo(name, w=75):
        # full mode logo (icon + name, 240x60, 4:1) in the mode color,
        # left-aligned under the section title
        pdf.set_x(pdf.l_margin)
        pdf.image(os.path.join(HERE, "logos", name), w=w)
        pdf.ln(w / 4.0 + 3)

    # pictogram colors (firmware theme, src/res/colors.h)
    PICTO = {
        "pink":   (255, 51, 153),
        "yellow": (255, 204, 51),
        "blue":   (0, 153, 255),
        "green":  (0, 220, 0),
    }
    # text prefix -> picto color key (FR + EN)
    PICTO_PREFIX = [
        ("potard rose", "pink"),   ("pink pot", "pink"),
        ("potard jaune", "yellow"), ("yellow pot", "yellow"),
        ("potard bleu", "blue"),   ("blue pot", "blue"),
        ("pot cal ur", "pink"),
        ("pot cal ll", "yellow"),
        ("pot cal lr", "blue"),
        ("in 0", "green"),         ("in 1", "green"),
        ("entrée in 0", "green"),  ("input in 0", "green"),
        ("entrée in 1", "green"),  ("input in 1", "green"),
        ("entrée in", "green"),    ("input in", "green"),
    ]

    def bullet(t):
        # Hanging indent: the round bullet sits on the first line, wrapped
        # lines align under the first text character (manual wrapping:
        # fpdf2 has no indent()).
        pdf.set_font("helvetica", "", 10.5)
        x_dot = pdf.l_margin + 8
        x_txt = x_dot + 4.5 + 2.5
        line_h = 5.5
        max_w = pdf.w - pdf.r_margin - x_txt
        lines, cur = [], ""
        for w in t.split(" "):
            trial = cur + " " + w if cur else w
            if pdf.get_string_width(trial) <= max_w:
                cur = trial
            else:
                if cur:
                    lines.append(cur)
                cur = w
        if cur:
            lines.append(cur)
        rgb = None
        low = t.lower()
        for prefix, key in PICTO_PREFIX:
            if low.startswith(prefix):
                rgb = PICTO[key]
                break
        for i, ln in enumerate(lines):
            if pdf.get_y() + line_h > pdf.h - pdf.b_margin:
                pdf.add_page()
            if rgb is not None and i == 0:
                pdf.set_fill_color(*rgb)
                pdf.set_draw_color(*rgb)
                pdf.ellipse(x_dot, pdf.get_y() + (line_h - 4.5) / 2,
                            4.5, 4.5, style="F")
            pdf.set_xy(x_txt, pdf.get_y())
            pdf.cell(0, line_h, ln)
            pdf.ln(line_h)   # cell() does not advance Y: do it explicitly

    # ---- title
    pdf.set_font("helvetica", "B", 24)
    pdf.cell(0, 12, "LEET-Modular", ln=True, align="C")
    pdf.set_font("helvetica", "", 13)
    pdf.cell(0, 8, T["subtitle"], ln=True, align="C")
    pdf.set_font("helvetica", "I", 10)
    pdf.cell(0, 7, T["version"], ln=True, align="C")
    pdf.ln(2)

    para(T["intro"])

    # ---- faceplate
    h1(T["s1"])
    img_w = 108
    x0 = (pdf.w - pdf.l_margin - pdf.r_margin - img_w) / 2 + pdf.l_margin
    pdf.image(OUT_PNG, x=x0, w=img_w)
    if marker_ids:
        pdf.ln(2)
        pdf.set_font("helvetica", "B", 10.5)
        pdf.cell(0, 6, T["legend"], ln=True)
        pdf.set_font("helvetica", "", 10.5)
        for i in marker_ids:
            col = MARKER_COLORS[i]
            lum = 0.299 * col[0] + 0.587 * col[1] + 0.114 * col[2]
            pdf.set_fill_color(*col)
            if lum < 140:
                pdf.set_text_color(255, 255, 255)
            else:
                pdf.set_text_color(40, 40, 40)
            pdf.cell(14, 6, str(i), border=1, fill=True, align="C")
            pdf.set_text_color(40, 40, 40)
            pdf.cell(0, 6, "  " + T["labels"][i], ln=True)

    # ---- screen & navigation (mockup image 100mm: keep the whole
    # section together, start it on page 2 if it does not fit)
    h1_module(T["s2"], 205)
    para(T["screen_desc"])
    para(T["encoder_label"])
    bullet(T["enc_turn"])
    bullet(T["enc_push"])
    bullet(T["enc_longpress"])
    para(T["restart"])
    para(T["scope_label"])
    bullet(T["scope_cyan"])
    bullet(T["scope_violet"])
    # scope screen example (720x720 mock rendered at 3x, printed large so
    # the in-screen labels stay legible)
    img_w = 100
    x0 = (pdf.w - pdf.l_margin - pdf.r_margin - img_w) / 2 + pdf.l_margin
    pdf.image(os.path.join(HERE, "waveforms", "screen-example.png"),
              x=x0, y=pdf.get_y() + 2, w=img_w)
    pdf.set_xy(pdf.l_margin, pdf.get_y() + img_w + 3)
    pdf.set_font("helvetica", "I", 9)
    pdf.cell(0, 5, T["scope_ex"], align="C")
    pdf.ln(5)

    # ---- I/O
    h1(T["s3"])
    para(T["io_desc"])
    bullet(T["io_in"])
    bullet(T["io_out"])
    para(T["io_warn"])

    # ---- Calibration (setup: first thing to do, even if last in the menu)
    h1_module(T["s4"], 147)
    logo("cal.png")
    para(T["cal_desc"])
    bullet(T["cal_refs"])
    bullet(T["cal_in"])
    bullet(T["cal_thru"])
    bullet(T["cal_tone"])
    bullet(T["cal_manual"])
    para(T["cal_procedure"])
    bullet(T["cal_ur"])
    bullet(T["cal_lr"])
    bullet(T["cal_ll"])
    para(T["cal_ram"])

    # ---- VCA
    h1_module(T["s5"], 102)
    logo("vca.png")
    para(T["vca_desc"])
    bullet(T["vca_in0"])
    bullet(T["vca_in1"])
    bullet(T["vca_blue"])
    bullet(T["vca_yellow"])
    para(T["vca_smooth"])

    # ---- VCF
    h1_module(T["s6"], 142)
    logo("vcf.png")
    para(T["vcf_desc"])
    bullet(T["vcf_cutoff"])
    bullet(T["vcf_reso"])
    bullet(T["vcf_wobble"])
    bullet(T["vcf_cv"])
    para(T["vcf_sub2"])
    para(T["vcf_sub4"])
    para(T["vcf_subt"])

    # ---- Delay
    h1_module(T["s7"], 102)
    logo("dly.png")
    para(T["del_desc"])
    bullet(T["del_mix"])
    bullet(T["del_len"])
    bullet(T["del_cv"])
    para(T["del_tip"])

    # ---- Noise
    h1_module(T["s8"], 87)
    logo("rnd.png")
    para(T["noi_desc"])
    bullet(T["noi_lvl"])
    bullet(T["noi_in0"])
    bullet(T["noi_in1"])

    # ---- Env
    h1_module(T["s9"], 142)
    logo("env.png")
    para(T["env_desc"])
    bullet(T["env_in0"])
    bullet(T["env_in1"])
    bullet(T["env_atck"])
    bullet(T["env_dcy"])
    bullet(T["env_rel"])
    para(T["env_adsr"])
    para(T["env_adr"])
    para(T["env_scope"])

    # ---- VCO (with waveform illustrations)
    h1_module(T["s10"], 182)
    logo("vco.png")
    para(T["vco_desc"])
    bullet(T["vco_in0"])
    bullet(T["vco_in1"])
    bullet(T["vco_note"])
    bullet(T["vco_octv"])
    bullet(T["vco_levl"])
    para(T["vco_modes"])
    para(T["vco_shapes"])
    # row of 5 mini waveforms (2:1 images), caption under each
    wf_names = ["sine", "square", "saw", "triangle", "morph"]
    wf_caps = [T["wf_sine"], T["wf_square"], T["wf_saw"],
               T["wf_triangle"], T["wf_morph"]]
    img_w = 34
    gap = (pdf.epw - len(wf_names) * img_w) / (len(wf_names) - 1)
    y = pdf.get_y()
    if y + img_w / 2 + 12 > pdf.h - pdf.b_margin:
        pdf.add_page()
        y = pdf.get_y()
    for i, (name, cap) in enumerate(zip(wf_names, wf_caps)):
        x = pdf.l_margin + i * (img_w + gap)
        pdf.image(os.path.join(HERE, "waveforms", "vco-%s.png" % name),
                  x=x, y=y, w=img_w)
        pdf.set_xy(x, y + img_w / 2 + 1.5)
        pdf.set_font("helvetica", "", 9)
        pdf.cell(img_w, 5, cap, align="C")
    pdf.set_y(y + img_w / 2 + 8)
    para(T["vco_morph"])

    # ---- LFO (with waveform illustrations)
    h1_module(T["s11"], 147)
    logo("lfo.png")
    para(T["lfo_desc"])
    bullet(T["lfo_in0"])
    bullet(T["lfo_in1"])
    bullet(T["lfo_rate"])
    bullet(T["lfo_octv"])
    bullet(T["lfo_levl"])
    para(T["lfo_modes"])
    para(T["lfo_shapes"])
    # row of 6 mini waveforms (2:1 images), caption under each
    wf_names = ["sine", "square", "saw", "triangle", "morph", "random"]
    wf_caps = [T["wf_lfo_sine"], T["wf_lfo_square"], T["wf_lfo_saw"],
               T["wf_lfo_triangle"], T["wf_lfo_morph"], T["wf_lfo_random"]]
    img_w = 29
    gap = (pdf.epw - len(wf_names) * img_w) / (len(wf_names) - 1)
    y = pdf.get_y()
    if y + img_w / 2 + 12 > pdf.h - pdf.b_margin:
        pdf.add_page()
        y = pdf.get_y()
    for i, (name, cap) in enumerate(zip(wf_names, wf_caps)):
        x = pdf.l_margin + i * (img_w + gap)
        pdf.image(os.path.join(HERE, "waveforms", "lfo-%s.png" % name),
                  x=x, y=y, w=img_w)
        pdf.set_xy(x, y + img_w / 2 + 1.5)
        pdf.set_font("helvetica", "", 9)
        pdf.cell(img_w, 5, cap, align="C")
    pdf.set_y(y + img_w / 2 + 8)
    para(T["lfo_notes"])

    # ---- Phaser
    h1_module(T["s12"], 102)
    logo("phs.png")
    para(T["ph_desc"])
    bullet(T["ph_in0"])
    bullet(T["ph_in1"])
    bullet(T["ph_rate"])
    bullet(T["ph_dpth"])
    bullet(T["ph_mix"])
    para(T["ph_tip"])

    # ---- Chorus
    h1_module(T["s13"], 112)
    logo("ch.png")
    para(T["ch_desc"])
    bullet(T["ch_in0"])
    bullet(T["ch_in1"])
    bullet(T["ch_rate"])
    bullet(T["ch_time"])
    bullet(T["ch_mix"])
    para(T["ch_tip"])

    # ---- Patching order / example patches
    h1_module(T["s14"], 120)
    para(T["pt_intro"])
    para(T["pt_chain"])
    para(T["pt_pad"])
    para(T["pt_bass"])
    para(T["pt_cv"])

    # ---- configuration save
    h1_module(T["s15"], 70)
    para(T["save_desc"])
    para(T["save_contents"])
    para(T["save_howto"])
    para(T["save_boot"])

    pdf.output(out_path)


if __name__ == "__main__":
    main()
