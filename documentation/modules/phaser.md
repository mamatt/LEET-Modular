# Phaser — all-pass balayé (mode 7)

Effet de modulation de phase sur le signal audio **IN 0** : un réseau de
**4 all-pass du 2ᵉ ordre (biquad) en cascade** dont la fréquence de résonance
est balayée par un LFO triangle interne. La somme sec + mouillé crée un
**notch qui se déplace** dans le spectre (le « whoosh » du phaser).
Implémenté en **point fixe** (100 % entier, pas de division, pas de
soft-float), dans l'esprit du module Delay.

- Code DSP : `src/modules/module_phaser.cpp` / `.h` (classe `module_phaser`)
- Appel audio : `src/main.cpp` (case `modePhaser`, fonction `OnTimer`, 44,4 kHz)
- Couleur du mode : `phaserColor` `#ff9933` (orange / ambre)
- Sous-modes : aucun (1 seul, `mode_Phaser`)
- Logo : `in-phs.png` (double-sine déphasée + « PHS » Verdana Bold Italic)

> **Ordre des modes** (MT.1.4.6) : le Phaser est le mode **7** ; la suite est
> `… Delay(6), Phaser(7), Chorus(8), Noise(9), Cal(10)`. Le Noise (rnd) a été
> déplacé juste avant Cal pour ne plus tomber dessus en naviguant entre
> Phaser/Delay/Chorus (`res/modes.h`).

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| Audio | **IN 0** (`anRaw[0]`, brut) | signal à phaseriser, 0 V = 2048 |
| CV depth | **IN 1** (`anRaw[1]`, brut) | profondeur **additive** : 0 V = valeur du potard, +5 V = +max |
| Rate | potard **Rate** (rose UR, `anAvg[2]`) | vitesse du sweep, 0 Hz → ~8 Hz |
| Dpth | potard **Dpth** (jaune LL, `anAvg[4]`) | largeur du balayage |
| Mix | potard **Mix** (bleu LR, `anAvg[3]`) | sec / mouillé (0 = bypass) |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

## Comportement

### Réseau all-pass (4 stades biquad)

Chaque stade est un **all-pass du 2ᵉ ordre** (biquad), pôles en
`r·e^{±jθ}` avec `r = 0,9` fixe et `θ` balayé. Coefficients en Q12 (×4096) :

```
CR2  = r²           (constant = 3318)
C2RC = 2·r·cos(θ)   (balayé, 6285..7369, tableau 256 entrées)

y = (CR2·x[n] − C2RC·x[n−1] + 4096·x[n−2]
     + C2RC·y[n−1] − CR2·y[n−2]) >> 12
```

- La numératrice est le **palindrome** du dénominateur → `|H| = 1` **exact** :
  le stade ne change que la **phase**, jamais l'amplitude.
- Rayon des pôles `r = 0,9` → **toujours stable**, transitoires éteints en
  ~6 échantillons (pas de résonance parasite quand `θ` bouge).
- Un all-pass a un gain en amplitude = 1 : l'effet « phaser » vient de la
  **somme sec + mouillé** : là où le mouillé est à 180° du sec, les deux
  s'annulent → **notch**.
- Les 4 stades partagent le **même** `θ` (classique : les notches s'étaillent
  par enroulement de phase, pas par désaccord des stades).

### Pourquoi biquad + 4 stades (v3, MT.1.4.6)

L'histoire a trois versions :

1. **v1** — 8 all-pass du **1ᵉʳ ordre**. Le notch balayait **1,7..9,5 kHz**
   (les aigus, peu d'énergie sur un saw) et les notches sautaient de façon
   non-monotone → « presque pas perceptible ».
2. **v2 (MT.1.4.3)** — 4 **biquad** (|H| = 1) balayant le médium. Mieux, mais
   à rayon `r = 0,8` le notch ne creusait que ~**−6 dB** et restait **haut
   (3..4,6 kHz)** → « pas assez prononcé ».
3. **v3 (MT.1.4.6)** — deux leviers corrigés :
   - **rayon `r = 0,9`** → notch plus **profond (~−15 dB)** ;
   - **`θ` balayé 0,03..0,55 rad** → le notch **VIOLE la bande médium
     (~380 Hz .. ~3,3 kHz)** au lieu de rester dans les aigus.
   Et on revient à **4 stades** (pas 8) : le banc préférait les notches
   **larges** de 4 stades ; 8 stades affinent le peigne au point que chaque
   creux n'annule qu'une fine part du spectre → le niveau global bouge peu →
   moins de « whoosh ».

### Sweep (LFO triangle interne)

`θ` est balayé entre **0,03 et 0,55 rad** (la bande de notch), la largeur
échelle par le potard Depth :

```
off = ((tri12 − 2048) × depth) >> 16        // −128..127 à pleine depth
idx = clamp(128 + off, 0, 255)              // position dans le tableau
C2RC = phaserC2rc[idx]                      // = 2·r·cos(θ)·4096
```

- Le tableau `phaserC2rc[256]` mappe la position de sweep (centrée sur 128)
  sur `C2RC = 2·r·cos(θ)·4096` pour `θ` dans 0,03..0,55 rad.
- **Depth = 0** → `off = 0` → `θ` constant → notch **statique** (bypassable
  avec Mix = 0). **Depth max** → sweep complet 0,03..0,55 rad.
- Le triangle vient d'une **phase 32 bits** (`ph`, wrap à 2³² ; `p = ph>>16`,
  un cycle complet du triangle = **2³² pas** de `ph`). Le step doit donc être
  ~96 734 par Hz :
  `step = rate × 189` → **0..~8 Hz** sur le potard Rate (CW = plus rapide,
  rate 0 = notch statique). *Bug corrigé MT.1.4.6* : l'ancien step
  (`rate×6>>12` puis `1 + rate×11>>12`) était **65 536× trop petit** → le
  sweep tournait une fois toutes les 22 à 226 h (« Rate ne fait rien » ; seul
  Depth semblait bouger le notch, en réalité il déplaçait un notch statique).

### Position du notch

Avec 4 stades biquad (`r = 0,9`), la phase totale enroule jusqu'à −720°, ce
qui donne **3 notches** (phase totale = 180°, 540°, 900°). Quand `θ` balaie
0,03..0,55 rad, les notches **voyagent** :

| `θ` (sweep) | notch le plus grave | notch le plus aigu |
|-------------|--------------------|--------------------|
| 0,03 rad (bas) | ~380 Hz | ~2,2 kHz |
| 0,29 rad (centre) | ~1,0 kHz | ~2,4 kHz |
| 0,55 rad (haut) | ~3,3 kHz | ~3,2 kHz |

→ les **3 notches** balaient la **bande médium (~380 Hz .. ~3,3 kHz)** ensemble
à pleine profondeur — le « peigne » mobile du phaser, là où l'oreille est
sensible. Le creux typique est à **~−15 dB** (contre ~−6 dB en v2) : c'est ce
qui rend le « whoosh » net, audible **et** visible à l'oscillo sur un sinus
~1 kHz quand un notch le traverse.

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
all-pass  : 4 stades biquad, r = 0,9, θ balayé 0,03..0,55 rad
coeff     : CR2 = 3318 (const), C2RC = 6285..7369 (tableau 256 entrées)
LFO       : triangle, phase 32 bits, step = rate × 189, 0..~8 Hz
mix       : sec + (wet × Mix >> 12), clampée 1088..3008 (plafond chaîne)
```

- **Aucune division, aucun soft-float** (assemblage `mul`/`mulh` uniquement).
- Budget CPU : ~30 instructions/échantillon → ~1,5 % du budget ISR.
- RAM : 4 stades × 4 états × 4 B + phase = **~68 octets** + tableau 256 × 2 B
  = **512 B** (négligeable).
- Flash : **~1,3 Ko** (logo 539 B + tableau 512 B + DSP).
- Init des états à **0** (DC) via le BSS → pas de transitoire au power-on.

## Formule complète (1 échantillon)

```
step   = rate × 189                 # 0..~8 Hz (CW = plus rapide)
ph    += step ;  p = ph >> 16
tri12  = (p < 32768) ? p >> 3 : (65535 − p) >> 3        // 0..4095
cvT    = in1 − 2048 ;  si |cvT| < 64 : cvT = 0          // deadzone ±0,33 V
cvSm += one-pole fractionnaire (alpha = 1/4096)         // tau ~92 ms
depth  = clamp(potDpth + cvSm, 0, 4095)
off    = ((tri12 − 2048) × depth) >> 16
idx    = clamp(128 + off, 0, 255)
C2RC   = phaserC2rc[idx]
sig    = in0 − 2048 ;  sec = sig
for i in 0..3:
    yn = (3318·sig − C2RC·xp1[i] + 4096·xp2[i]
          + C2RC·yp1[i] − 3318·yp2[i]) >> 12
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

3. **Rayon des pôles fixé à 0,9** : plus `r` est proche de 1,0, plus le notch
   est **profond et étroit**. `r = 0,9` donne un creux ~−15 dB, assez profond
   pour un « whoosh » net sans coller au cercle unité (où les transitoires ne
   décroîtraient plus → « grésillement »). `r = 0,8` (v2) ne creusait que
   ~−6 dB → « pas assez prononcé ».

4. **Depth additive (pot + CV)** : `IN 1` **ajoute** à la profondeur du
   potard (borné à 4095). Brancher un LFO module sur IN 1 = sweep auto à la
   vitesse du LFO externe (le « phaser qui se phasise tout seul »).
   **Anti-bruit (jack flottant)** : même traitement que Delay/Chorus —
   deadzone ±0,33 V + one-pole fractionnaire (alpha = 1/4096, tau ≈ 92 ms) :
   un jack IN 1 non branché flotte (ronflette 50 Hz + dérive) et ne module
   plus le sweep.

5. **4 stades biquad, même θ** : le nombre de stades fixe la « densité » des
   notches (4 = 3 notches larges, **choisi MT.1.4.6** : le banc préfère le
   « whoosh » de notches larges ; 8 = 7 notches fines, niveau global qui
   bouge peu). Le réglage du nombre de stades, du rayon `r` et de la plage
   `θ` est le premier levier de la passe son.

6. **Le mix convexe tuait le notch** : la v1 faisait un mélange convexe
   `(1−m)·sec + m·wet`. Comme l'all-pass a un gain en amplitude = 1, ce
   mélange ne peut **jamais** annuler le sec : à m = 100 % la sortie est le
   signal all-pass tel quel (amplitude plate, **zéro notch**). La v2 fait la
   **somme** `sec + m·wet` (clampée au plafond de la chaîne) : là où le wet
   est à 180° du sec, les deux s'annulent → notch réel et le niveau oscille →
   le « whoosh » audible.

7. **Le notch doit balayer le médium** : c'est le point clé. Un notch dans
   les aigus (> 5 kHz) est inaudible sur un saw (peu d'énergie là-haut) et
   invisible à l'oscillo. Le balayage 380 Hz..3,3 kHz creuse les harmoniques
   médiums → « whoosh » net. *Bug MT.1.4.x* : la v1 (8 stades 1ᵉʳ ordre)
   balayait 1,7..9,5 kHz ; la v2 (r = 0,8) restait à 3..4,6 kHz et ne creusait
   que −6 dB ; la v3 corrige les deux.

## Test / mesure

- **Bypass** : Mix = 0 → sortie = IN 0 (identique, pas de changement de ton).
- **Notch audible** : Mix ~50–75 %, Rate ~milieu, Dpth à fond → le « whoosh »
  du notch qui se déplace dans le médium doit être **nettement audible**.
  Plus le Mix monte, plus le notch est profond.
- **Rate (MT.1.4.6)** : potard Rate → le sweep passe de **quasi-statique
  (bas) à wobble rapide ~8 Hz (haut)** : l'effet doit être clairement
  perceptible sur toute la plage.
- **Oscillo** : avec un **sinus ~1 kHz** sur IN 0, le notch qui passe doit
  **creuser l'amplitude** de façon périodique (le « whoosh » visible).
- **Sweep** : Mix ~75 %, Rate ~milieu, Dpth à fond → balayage du notch dans la
  bande médium (~380 Hz..3,3 kHz).
- **Profondeur** : Dpth = 0 → notch statique ; Dpth max → balayage complet.
- **CV** : IN 1 = LFO module → le sweep suit la vitesse du LFO externe.
- **Stabilité** : Dpth + Rate à fond → pas de grésillement / auto-oscillation.

## Améliorations à prévoir (passe son)

- **Nombre de stades** : 4 (défaut, « whoosh » de notches larges) ; 8 = plus
  fin/dense.
- **Plage du notch** : 380 Hz..3,3 kHz ; élargir encore vers le grave si besoin
  (élargir la plage `θ` du tableau vers le bas).
- **Rayon** : 0,9 ; monter vers 0,95 pour un notch plus profond mais plus étroit.
- **LFO de forme** : le triangle est linéaire ; un sinus serait plus « doux ».
