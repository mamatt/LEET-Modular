# Changelog

Convention de versionnage :

- `VK.*` — firmware d'origine de Johan von Konow ([vonkonow.com](https://vonkonow.com/wordpress/leet-modular/))
- `MT.X.Y.Z` — versions Matthieu Le Corre (ce repo)

Le numéro est affiché à l'écran de chargement (`FW: X.Y.Z`) avec la version
du hardware (`HW: 1.0` = PCB rev1, `pcb_version 1`).

## MT.1.4.5 — CV unipolaires + Delay Leng + Delay plus sombre *(main, en validation banc)*

### Corrections

- **VCO tri morph** : le morph était **bipolaire** (0 V = triangle,
  −5 V = reverse-saw) et la plage était échelle par le potard Levl — avec un
  CV Eurorack standard **0→+5 V** seule la moitié triangle→saw était
  accessible, et un Levl modéré éteignait le CV. Passé en **unipolaire**
  (comme tous les autres CV de quantité du VCO) : **0 V = triangle,
  +5 V = saw**, un CV 0→+5 V couvre tout le morph. Levl redevient un vrai
  **niveau de sortie** (comme les modes AM). Reverse-saw supprimé (scie en
  contre-phase, même timbre). Jack IN 1 non branché = triangle propre
  (deadzone ±0,33 V).
- **LFO morph** : même problème que le tri morph — morph bipolaire
  (−5 V = reverse-saw, 0 V = triangle, +5 V = saw), échelle par Levl. Passé
  en **unipolaire** : 0 V = triangle, +5 V = saw ; Levl = niveau de sortie.
- **LFO 3x** : le détune était bipolaire (−5 V = unison, +5 V = max) — un CV
  0→+5 V partait à mi-largeur et ne pouvait jamais atteindre l'unisson. Passé
  en **unipolaire** (comme le VCO 3x) : 0 V = unison, +5 V = max.
- **Delay Leng inversé** : un `(4095 − length)` historique (de l'époque où le
  potard était sur un canal inversé) double-inversait le Leng sur le LL →
  « au minimum la length est maximum ». Retiré : **sens horaire = écho plus
  long** (cohérent avec tous les autres potards LL).
- **Delay encore un peu métallique** : le lowpass de feedback (coef 700,
  −3 dB ~1,2 kHz, MT.1.4.3) assombri à **coef 400 (−3 dB ~630 Hz)** — le
  contenu HF (4–10 kHz) de la traîne chute d'environ 25 % de plus, style
  « tape ».

### Norme Eurorack appliquée aux CV

Audit de tous les CV du firmware : les **CV de quantité/indice** (FM, morph,
fold, détune, width, darkening, gain) sont désormais tous **unipolaires**
(0 V = neutre/aucun, +5 V = max) — convention Eurorack pour les sources de
modulation unipolaires (0→+5 V). Les **CV de modulation** (VCF cutoff ±4 oct,
Delay time ±23 ms, rate FM du LFO) restent **bipolaires ±5 V**, conçus pour
les LFO. Cas de conception conservés : LFO duty et VCO pw centrés sur 50 %
(0 V = 50 %, évite le DC) ; Phaser depth = offset bipolaire sur le potard.

## MT.1.4.4 — Phaser 8 stades *(main, en validation banc)*

### Modifié

- **Phaser** : 4 → **8 stades biquad** all-pass (r = 0,8, même tableau
  C2RC) : 7 notches au lieu de 3, peigne plus dense, whoosh plus prononcé
  (sim saw 220 Hz : le RMS de la sortie varie de 151 LSB au lieu de 84).

## MT.1.4.3 — cohérence potards + VCF CV + Env release + Phaser biquad + Delay dé-métallisé *(main, validée banc #5/#6/#7)*

### Corrections

- **Cohérence des potards** : le potard Mix/niveau du Delay et du Noise est
  déplacé sur **LR** (bleu), comme tous les autres modules (sens horaire =
  plus).
- **VCF CV cutoff** : le CV ne déplaçait que ±0,25 octave (un `>> 4`
  résiduel) ; corrigé → **±5 V = ±4 octaves** (balayage net au banc).
- **Env release trop courte** : la release max était ~369 ms (overflow
  uint16) ; passée en uint32 → **max ~3 s**.
- **Phaser rework biquad** : la v1 (8 all-pass du 1ᵉʳ ordre) avait ses
  notches à 1,7–9,5 kHz (aigus, « presque pas perceptible ») et le plus
  profond sautait de façon non-monotone. Remplacé par des **all-pass biquad
  du 2ᵉ ordre** (|H| = 1 exact) : notches lisses qui balayent le **médium
  ~450 Hz–4,8 kHz** — whoosh audible et visible à l'oscillo. Le mix est une
  **somme** sec + wet (pas un mélange convexe, qui ne peut jamais annuler le
  sec) clampée au plafond de la chaîne.
- **Delay métallique** : le lowpass de feedback (−3 dB 3,6 kHz) assombri à
  ~1,2 kHz (coef 700) : le contenu HF de l'écho chute de ~56 %.

## MT.1.4.2 — VCA dither + Delay plafond + Phaser somme *(main)*

### Corrections

- **VCA** : le dither est **coupé sous un seuil de gain de ~2,4 %** (le
  dither était le plancher de bruit en passage calme, croissant avec le
  potard Gain).
- **Delay saturation en aval** : la sortie est clampée au **plafond de la
  chaîne ±960 LSB (±5 V)** au lieu des rails DAC (±10,7 V) — fini la
  saturation/craquements du module suivant à fort Mix.
- **Phaser mix convexe** : remplacé par la **somme** sec + wet (voir
  MT.1.4.3) — un mélange convexe ne peut jamais creuser le notch.

## MT.1.4.1 — VCO/VCF/chorus-delay fixes *(main)*

### Corrections

- **VCO** : FM interne réelle (modulateur 1:1, index piloté par IN 1), PWM
  propre (0 V = 50 %, jamais de DC), unison 3x musical (détune en cents,
  indépendant de la fréquence, plus d'oscillateur en reverse aux graves),
  saw fold (0 V = scie plain, +5 V = ×8).
- **VCF** : sortie bornée au plafond de la chaîne + potard **Wobl**
  (wobble du cutoff).
- **Chorus / Delay / Phaser** : audit bruit — voix en retard d'un quart de
  cycle (le chorus n'était qu'une copie décalée), CV IN 1 flottant
  deadzoné + lissé one-pole (−29 dB à 50 Hz).
- **Scope** : canal 0 en vert (couleur de l'entrée).

## MT.1.4.0 — VCA Sens + retrait comp stack *(main)*

### Corrections

- Retrait du **comp stack** (compensation logicielle par carte) — le
  « repisse » venait de la carte #2 bugguée, pas du firmware.
- **VCA Sens** : c'est un **seuil de déclenchement** du CV (et non un gain
  du CV), avec **genou doux** (soft knee).

## MT.1.0.0 — persistance config *(sortie, validée carte)*

### Ajout

- **Configuration persistante (flash, layout v2)**
  - Sauvegarde **manuelle** : appui long sur l'encodeur ≥ 5 s → message
    « CONFIG SAVED » (2 s, UI bloquée pendant l'effacement/programmation).
  - Restaurée au boot : mode principal + sous-mode + calibration des 3
    potards (min/max).
  - Page flash 1 Ko @ `0x0801FC00`, 7 mots + checksum (somme tournante) ;
    mode / sous-mode validés au chargement, sinon valeurs par défaut.
  - Pas d'auto-save : la config n'est écrite qu'à la demande.
- **Écran de chargement** : version firmware `FW:` + version hardware `HW:`
  (avant : numéro seul, sans préfixe).

### Modifié

- L'auto-save du mode principal (introduit dans MT.0.1.0) est remplacé par
  la sauvegarde manuelle ci-dessus.

## MT.0.1.0 — base « rework » *(main, `b0fe963`)*

### Nouvelles fonctionnalités

- **LFO** : rework complet — 10 sous-modes (cœur entier), level, FM,
  sync/clock/random.
- **VCO** : rewrite — 12 sous-modes, fix LUT d'octave.
- **Calibration** : rework en classe, écran dédié, calibration des 3
    potards (min/max en RAM, flash prévu → MT.1.0.0), fix A4.
- **VCF** : rewrite en biquad résonant fixed-point, cutoff piloté par CV (IN 1).
- **Delay** : feedback plafonné + LP dans la boucle (moins harsh), Leng
  fonctionnel, time piloté par CV (IN 1).
- **VCA** : lissage anti-click du gain, gain Q14, potards Gain/Offt
  fonctionnels, dither.
- **Noise** : fix clip DAC, CV d'assombrissement (IN 1).
- **Mode principal persisté au boot** (auto-save flash, remplacé par la
  sauvegarde manuelle en MT.1.0.0).

### Améliorations / corrections

- **Affichage** : barres de valeur, VCA Offt → jaune, Env dans le cadre.
- **Build** : reproductible (SDK/toolchain localisés), `platformio.ini`
  nettoyé (env commun + `build_src_filter`).
- **Docs** : user guide FR/EN (PDF avec faceplate rendue), documentation
  par module (`documentation/modules/`).

## VK.0.9.0 — version originale *(tag `VK.0.9.0`, `7ec0bc3`)*

- Firmware d'origine de Johan von Konow (import 2022, dernier commit
  `7ec0bc3` avant tout modification locale) : VCO, VCF, VCA, LFO, Env,
  Delay, Noise + calibration.

## En développement *(branche `modules`, non inclus dans MT.1.0.0)*

- **Phaser** (mode 8, all-pass 8 stades balayé) et **Chorus** (mode 9,
  4 voix stéréo) — Cal repositionné toujours en dernier (mode 10).
- **VCO** : cœur 100 % fixed-point (phase Q16, LUT uint32).
- **VCF** : placement de pôles linéaire (RBJ), lissage CV 1-pôle.
- **Delay v3** : topologie 303/606 (line + feedback, echo LP dans la boucle).
- **DAC** : déclenchement matériel par TIMER6 TRGO (fini le trigger software).
- Affichage : labels IN 0 / IN 1 sémantiques par mode.
- `tools/flash_rack.py` : flash en chaîne d'un rack de cartes en DFU.
