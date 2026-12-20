# Phaser — all-pass balayé (mode 8)

Effet de modulation de phase sur le signal audio **IN 0** : un réseau de
**8 all-pass du 2ᵉ ordre (biquad) en cascade** dont la fréquence de résonance
est balayée par un LFO triangle interne. La somme sec + mouillé crée un
**notch qui se déplace** dans le spectre (le « whoosh » du phaser).
Implémenté en **point fixe** (100 % entier, pas de division, pas de
soft-float), dans l'esprit du module Delay.

- Code DSP : `src/modules/module_phaser.cpp` / `.h` (classe `module_phaser`)
- Appel audio : `src/main.cpp` (case `modePhaser`, fonction `OnTimer`, 44,4 kHz)
- Couleur du mode : `phaserColor` `#ff9933` (orange / ambre)
- Sous-modes : aucun (1 seul, `mode_Phaser`)
- Logo : `in-phs.png` (double-sine déphasée + « PHS » Verdana Bold Italic)

> **Ordre des modes** : le Phaser est le mode **8** ; **Cal reste le dernier
> (mode 9)** car c'est un mode de setup (`res/modes.h`).

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| Audio | **IN 0** (`anRaw[0]`, brut) | signal à phaseriser, 0 V = 2048 |
| CV depth | **IN 1** (`anRaw[1]`, brut) | profondeur **additive** : 0 V = valeur du potard, +5 V = +max |
| Rate | potard **Rate** (rose UR, `anAvg[2]`) | vitesse du sweep, 0 Hz → ~4 Hz |
| Dpth | potard **Dpth** (jaune LL, `anAvg[4]`) | largeur du balayage |
| Mix | potard **Mix** (bleu LR, `anAvg[3]`) | sec / mouillé (0 = bypass) |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

## Comportement

### Réseau all-pass (8 stades biquad)

Chaque stade est un **all-pass du 2ᵉ ordre** (biquad), pôles en
`r·e^{±jθ}` avec `r = 0,8` fixe et `θ` balayé. Coefficients en Q12 (×4096) :

```
CR2  = r²           (constant = 2621)
C2RC = 2·r·cos(θ)   (balayé, 5587..6480, tableau 256 entrées)

y = (CR2·x[n] − C2RC·x[n−1] + 4096·x[n−2]
     + C2RC·y[n−1] − CR2·y[n−2]) >> 12
```

- La numératrice est le **palindrome** du dénominateur → `|H| = 1` **exact** :
  le stade ne change que la **phase**, jamais l'amplitude.
- Rayon des pôles `r = 0,8` → **toujours stable**, transitoires éteints en
  ~5 échantillons (pas de résonance parasite quand `θ` bouge).
- Un all-pass a un gain en amplitude = 1 : l'effet « phaser » vient de la
  **somme sec + mouillé** : là où le mouillé est à 180° du sec, les deux
  s'annulent → **notch**.
- Les 8 stades partagent le **même** `θ` (classique : les notches s'étaillent
  par enroulement de phase, pas par désaccord des stades).

### Pourquoi du biquad (v2, MT.1.4.3)

La v1 utilisait **8 all-pass du 1ᵉʳ ordre**. Deux problèmes, entendus au banc
(« le phaser est presque pas perceptible, la forme d'onde ne bouge quasi pas ») :

1. **Le notch était trop haut** : avec 8 stades du 1ᵉʳ ordre, le notch
   principal balayait **1,7..9,5 kHz** (les aigus, où un saw/synth a peu
   d'énergie) → la forme d'onde ne bougeait pas, l'effet inaudible.
2. **Sauts non-monotones** : des stades du 1ᵉʳ ordre en cascade accumulent la
   phase jusqu'à −160°×8, ce qui produit **plusieurs** notches dont la plus
   profonde **saute** d'un enroulement à l'autre quand le coefficient bouge →
   balayage saccadé, imprévisible.

Le biquad du 2ᵉ ordre a **un seul notch lisse par stade** ; 8 stades en cascade
donnent le « whoosh » classique du phaser à 7 notches, qui balaie la **bande
médium (~450 Hz .. ~5 kHz)** — là où l'oreille est sensible, donc nettement
audible **et** visible à l'oscillo.

### Sweep (LFO triangle interne)

`θ` est balayé entre **0,15 et 0,55 rad** (la bande de notch), la largeur
échelle par le potard Depth :

```
off = ((tri12 − 2048) × depth) >> 16        // −128..127 à pleine depth
idx = clamp(128 + off, 0, 255)              // position dans le tableau
C2RC = phaserC2rc[idx]                      // = 2·r·cos(θ)·4096
```

- Le tableau `phaserC2rc[256]` mappe la position de sweep (centrée sur 128)
  sur `C2RC = 2·r·cos(θ)·4096` pour `θ` dans 0,15..0,55 rad.
- **Depth = 0** → `off = 0` → `θ` constant → notch **statique** (bypassable
  avec Mix = 0). **Depth max** → sweep complet 0,15..0,55 rad.
- Le triangle vient d'une **phase Q16** (`ph`, wrap à 2³²) :
  `step = rate × 6 >> 12` → **0..~4 Hz** sur le potard Rate.

### Position du notch

Avec 8 stades biquad (`r = 0,8`), la phase totale enroule jusqu'à −1440°, ce
qui donne **7 notches** (phase totale = 180°, 540°, …, 1260°) qui balaient la
bande médium ensemble. Sim bit-exact, les 7 notches balaient la plage :

| `θ` (sweep) | notch le plus grave | notch le plus aigu |
|-------------|--------------------|--------------------|
| 0,15 rad (bas) | ~220 Hz | ~5,2 kHz |
| 0,35 rad (base) | ~520 Hz | ~5,9 kHz |
| 0,55 rad (haut) | ~1,0 kHz | ~5,3 kHz |

→ les **7 notches** balaient la **bande médium (~220 Hz .. ~5,9 kHz)** ensemble
à pleine profondeur — le « peigne » mobile du phaser, là où l'oreille est
sensible. C'est ce qui donne le « whoosh » (et le creux visible à l'oscillo
sur un sinus ~1 kHz quand un notch le traverse). 8 stades = peigne plus dense
et **whoosh plus prononcé** que 4 stades (sim : le RMS d'un saw varie de 151
LSB à 8 stades contre 84 à 4).

### Mix sec/mouillé (vraie somme, pas un mélange convexe)

```
sortie = clamp( sec + (mouillé × mix >> 12), 1088, 3008 )
       = sec + Mix × mouillé,  clampée au PLAFOND DE LA CHAÎNE (±960 LSB)
```

- **Somme sec + wet** (le wet est mis à l'échelle par Mix puis **ajouté** au
  sec), clampée au **plafond de la chaîne ±960 LSB (1088..3008)**, comme tous
  les autres modules. **Mix = 0** → bypass exact. **Mix = 4095** → sec + 100 %
  wet.
- **Pourquoi pas un mélange convexe** : un mélange `(1−m)·sec + m·wet` **ne
  peut jamais annuler le sec** — l'all-pass ayant un gain en amplitude = 1, la
  sortie vaut le signal all-pass tel quel à m = 100 % (amplitude plate,
  **aucun notch**). La **somme** sec + wet, elle, annule là où le wet est à
  180° du sec : notch réel, et le niveau oscille autour de l'unité quand le
  notch passe — le « whoosh » audible.
- La somme peut atteindre ±2× l'entrée (sec et wet en phase) → d'où le clamp
  au plafond de la chaîne : une entrée pleine échelle à 50/50 clippe doucement
  au niveau de bus standard, une entrée de niveau normal ne clippe jamais.

## Numérique

```
signal    : 12 bits (2048 = 0 V), calcul centré sur 0 (int32)
all-pass  : 8 stades biquad, r = 0,8, θ balayé 0,15..0,55 rad
coeff     : CR2 = 2621 (const), C2RC = 5587..6480 (tableau 256 entrées)
LFO       : triangle, phase Q16, 0..~4 Hz
mix       : sec + (wet × Mix >> 12), clampée 1088..3008 (plafond chaîne)
```

- **Aucune division, aucun soft-float** (assemblage `mul`/`mulh` uniquement).
- Budget CPU : ~40 instructions/échantillon → ~2 % du budget ISR.
- RAM : 8 stades × 4 états × 4 B + phase = **~132 octets** + tableau 256 × 2 B
  = **512 B** (négligeable).
- Flash : **~1,3 Ko** (logo 539 B + tableau 512 B + DSP).
- Init des états à **0** (DC) via le BSS → pas de transitoire au power-on.

## Formule complète (1 échantillon)

```
step   = rate × 6 >> 12
ph    += step ;  p = ph >> 16
tri12  = (p < 32768) ? p >> 3 : (65535 − p) >> 3        // 0..4095
cvT    = in1 − 2048 ;  si |cvT| < 64 : cvT = 0          // deadzone ±0,33 V
cvSm += one-pole fractionnaire (alpha = 1/4096)         // tau ~92 ms
depth  = clamp(potDpth + cvSm, 0, 4095)
off    = ((tri12 − 2048) × depth) >> 16
idx    = clamp(128 + off, 0, 255)
C2RC   = phaserC2rc[idx]
sig    = in0 − 2048 ;  sec = sig
for i in 0..7:
    yn = (2621·sig − C2RC·xp1[i] + 4096·xp2[i]
          + C2RC·yp1[i] − 2621·yp2[i]) >> 12
    xp2[i] = xp1[i] ;  xp1[i] = sig
    yp2[i] = yp1[i] ;  yp1[i] = yn ;  sig = yn
sortie = clamp( sec + (sig × mix >> 12), −960, +960 ) + 2048   // 1088..3008
```

## Repérage écran

- Logo Phaser en haut, couleur `#ff9933`.
- Ligne sous-menu : « Phaser » (unique).
- Étiquettes des pots (bas d'écran) :
  - rose (UR) : `Rate`
  - jaune (LL) : `Dpth`
  - bleu (LR) : `Mix`
- Oscilloscope : canal 0 = IN 0, canal 1 = sortie phaser (×2).

## Connaissances

1. **All-pass = phase uniquement** : le gain en amplitude est 1, l'effet vient
   de l'interférence sec/mouillé. C'est pour ça que Mix = 0 = bypass exact
   (pas de changement de tonalité quand on coupe l'effet).

2. **Le bug de précédence `+` vs `>>`** : en C, `+` a une précédence plus
   forte que `>>`. L'écriture `BASE + X >> 11` serait interprétée
   `(BASE + X) >> 11`. Le code met des parenthèses explicites partout.

3. **Rayon des pôles fixé à 0,8** : si `r` allait vers 1,0 les pôles
   colleraient au cercle unité et les transitoires (quand `θ` bouge avec le
   sweep) ne décroîtraient plus → « grésillement ». `r = 0,8` les éteint en
   ~5 échantillons.

4. **Depth additive (pot + CV)** : `IN 1` **ajoute** à la profondeur du
   potard (borné à 4095). Brancher un LFO module sur IN 1 = sweep auto à la
   vitesse du LFO externe (le « phaser qui se phasise tout seul »).
   **Anti-bruit (jack flottant)** : même traitement que Delay/Chorus —
   deadzone ±0,33 V + one-pole fractionnaire (alpha = 1/4096, tau ≈ 92 ms) :
   un jack IN 1 non branché flotte (ronflette 50 Hz + dérive) et ne module
   plus le sweep.

5. **8 stades biquad, même θ** : le nombre de stades fixe la « densité » des
   notches (8 = 7 notches, « mordant » et prononcé — le réglage par défaut ;
   4 = 3 notches, plus doux). Le réglage du nombre de stades et de la plage
   `θ` est le premier levier de la passe son.

6. **Le mix convexe tuait le notch** : la v1 faisait un mélange convexe
   `(1−m)·sec + m·wet`. Comme l'all-pass a un gain en amplitude = 1, ce
   mélange ne peut **jamais** annuler le sec : à m = 100 % la sortie est le
   signal all-pass tel quel (amplitude plate, **zéro notch**). La v2 fait la
   **somme** `sec + m·wet` (clampée au plafond de la chaîne) : là où le wet
   est à 180° du sec, les deux s'annulent → notch réel et le niveau oscille →
   le « whoosh » audible.

7. **Le notch doit balayer le médium** : c'est le point clé de la v2. Un notch
   dans les aigus (> 5 kHz) est inaudible sur un saw (peu d'énergie là-haut)
   et invisible à l'oscillo. Le balayage 450 Hz..5 kHz creuse les harmoniques
   médiums → « whoosh » net. *Bug MT.1.4.x* : la v1 (8 stades 1ᵉʳ ordre)
   balayait 1,7..9,5 kHz → « presque pas perceptible », corrigé MT.1.4.3.

## Test / mesure

- **Bypass** : Mix = 0 → sortie = IN 0 (identique, pas de changement de ton).
- **Notch audible** : Mix ~50–75 %, Rate ~milieu, Dpth à fond → le « whoosh »
  du notch qui se déplace dans le médium doit être **nettement audible**.
  Plus le Mix monte, plus le notch est profond.
- **Oscillo** : avec un **sinus ~1 kHz** sur IN 0, le notch qui passe doit
  **creuser l'amplitude** de façon périodique (le « whoosh » visible).
- **Sweep** : Mix ~75 %, Rate ~milieu, Dpth à fond → balayage du notch dans la
  bande médium (~450 Hz..5 kHz).
- **Profondeur** : Dpth = 0 → notch statique ; Dpth max → balayage complet.
- **CV** : IN 1 = LFO module → le sweep suit la vitesse du LFO externe.
- **Stabilité** : Dpth + Rate à fond → pas de grésillement / auto-oscillation.

## Améliorations à prévoir (passe son)

- **Nombre de stades** : 8 (défaut, prononcé) ; 4 = plus doux (3 notches).
- **Plage du notch** : 450 Hz..5 kHz ; élargir vers le grave (~200 Hz) si
  besoin (élargir la plage `θ` du tableau).
- **Taux max** : 4 Hz est le haut de la plage wobble ; à confirmer à l'oreille.
- **LFO de forme** : le triangle est linéaire ; un sinus serait plus « doux ».
