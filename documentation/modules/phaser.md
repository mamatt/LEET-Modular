# Phaser — all-pass balayé (mode 8)

Effet de modulation de phase sur le signal audio **IN 0** : un réseau de
**8 all-pass du 1ᵉʳ ordre en cascade** dont le coefficient est balayé par un
LFO triangle interne. La somme sec + mouillé crée un **notch qui se déplace**
dans le spectre (le « whoosh » du phaser). Implémenté en **point fixe**
(100 % entier, pas de division, pas de soft-float), dans l'esprit du module
Delay.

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

### Réseau all-pass (8 stades)

Chaque stade est un all-pass du 1ᵉʳ ordre, coefficient `A` en Q12 (0..4095 =
0..~1,0) :

```
y = (A × (x − y[n−1]) + 4096 × x[n−1]) >> 12
```

- Pôle en `z = −A/4096`, `|pôle| < 1` → **toujours stable**.
- Un all-pass a un **gain en amplitude = 1** : il ne change que la **phase**.
  L'effet « phaser » vient de la **somme sec + mouillé** : là où le mouillé est
  à 180° du sec, les deux s'annulent → **notch**.
- Les 8 stades partagent le **même** coefficient `A` (classique : les notches
  s'étaillent par enroulement de phase, pas par désaccord des stades).

### Sweep (LFO triangle interne)

Le coefficient `A` est balayé autour d'une base par un triangle :

```
sweep = depth × PHASER_SWEEP_MAX >> 12          // 0..1536
A     = PHASER_BASE + ((tri12 − 2048) × sweep) >> 11   // BASE ± sweep
```

- `PHASER_BASE = 2048` (0,5) → notch au milieu de la bande.
- `PHASER_SWEEP_MAX = 1536` (0,375) → `A` balayé dans **0,125..0,875**.
- Le pôle reste **≤ 0,875** → les transitoires décroissent en quelques
  échantillons (pas de résonance parasite quand `A` bouge).
- **Depth = 0** → `A` constant (= base) → notch **statique** (bypassable avec
  Mix = 0). **Depth max** → sweep complet 0,125..0,875.
- Le triangle vient d'une **phase Q16** (`ph`, wrap à 2³²) :
  `step = rate × 6 >> 12` → **0..~4 Hz** sur le potard Rate.

### Position du notch

Avec 8 stades, le notch principal (phase totale = 180°) est à :

```
atan(A/4096 × tan(ω/2)) = 180° / 16 = 11,25°
```

| `A` | notch principal |
|-----|-----------------|
| 0,125 (sweep bas) | ~14 kHz |
| 0,5 (base) | ~5,3 kHz |
| 0,875 (sweep haut) | ~3,2 kHz |

→ le notch balaie la **bande médium-aiguë (~3..14 kHz)** à pleine profondeur.
Les enroulements de phase ajoutent des notches secondaires (peigne), c'est ce
qui donne la texture du phaser. *La plage exacte sera affinée à la passe son.*

### Mix sec/mouillé

```
sortie = (sec × (4096 − mix) + mouillé × mix) >> 12 + 2048   // borné 0..4095
```

- **Combinaison convexe** (poids qui somment à 1) → sortie bornée **par
  construction** : pas de clip, pas de `int64`, pas de division.
- **Mix = 0** → signal sec (bypass). **Mix = 4095** → 100 % mouillé.

## Numérique

```
signal    : 12 bits (2048 = 0 V), calcul centré sur 0 (int32)
all-pass  : 8 stades, coeff A en Q12 (0,125..0,875)
LFO       : triangle, phase Q16, 0..~4 Hz
mix       : convexe, >> 12
```

- **Aucune division, aucun soft-float** (assemblage `mul`/`mulh` uniquement).
- Budget CPU : ~50 instructions/échantillon → ~2 % du budget ISR.
- RAM : 8 stades × 2 états × 4 B + phase = **~68 octets** (négligeable).
- Flash : **~830 octets** (logo 539 B + DSP).
- Init des états à **0** (DC) via le BSS → pas de transitoire au power-on.

## Formule complète (1 échantillon)

```
step   = rate × 6 >> 12
ph    += step ;  p = ph >> 16
tri12  = (p < 32768) ? p >> 3 : (65535 − p) >> 3        // 0..4095
cvT    = in1 − 2048 ;  si |cvT| < 64 : cvT = 0          // deadzone ±0,33 V
cvSm += one-pole fractionnaire (alpha = 1/4096)         // tau ~92 ms
depth  = clamp(potDpth + cvSm, 0, 4095)
sweep  = depth × 1536 >> 12
A      = clamp(2048 + ((tri12 − 2048) × sweep) >> 11, 0, 4095)
sig    = in0 − 2048 ;  sec = sig
for i in 0..7:
    yn = (A × (sig − yp[i]) + 4096 × xp[i]) >> 12
    xp[i] = sig ;  yp[i] = yn ;  sig = yn
sortie = clamp((sec × (4096 − mix) + sig × mix) >> 12 + 2048, 0, 4095)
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
   `(BASE + X) >> 11` (A borné à ±1536 au lieu de BASE±sweep). Le compilateur
   le signale en warning ; le code met des parenthèses explicites
   `BASE + (X >> 11)`.

3. **Pôle borné à 0,875** : si `A` allait jusqu'à ~1,0 le pôle collerait à
   `z = −1` et les transitoires (quand `A` bouge avec le sweep) ne
   décroîtraient plus → « grésillement ». Le plafonnement à 0,875 évite ça.

4. **Depth additive (pot + CV)** : `IN 1` **ajoute** à la profondeur du
   potard (borné à 4095). Brancher un LFO module sur IN 1 = sweep auto à la
   vitesse du LFO externe (le « phaser qui se phasise tout seul »).
   **Anti-bruit (jack flottant)** : même traitement que Delay/Chorus —
   deadzone ±0,33 V + one-pole fractionnaire (alpha = 1/4096, tau ≈ 92 ms) :
   un jack IN 1 non branché flotte (ronflette 50 Hz + dérive) et ne module
   plus le sweep.

5. **8 stades, même coefficient** : le nombre de stades fixe la « densité »
   des notches (plus de stades = notches plus serrées / plus de peigne). Le
   réglage du nombre de stades et de la plage `A` est le premier levier de la
   passe son.

## Test / mesure

- **Bypass** : Mix = 0 → sortie = IN 0 (identique, pas de changement de ton).
- **Sweep** : Mix à fond, Rate ~milieu, Dpth à fond → le « whoosh » du notch
  qui se déplace.
- **Profondeur** : Dpth = 0 → notch statique ; Dpth max → balayage complet.
- **CV** : IN 1 = LFO module → le sweep suit la vitesse du LFO externe.
- **Stabilité** : Dpth + Rate à fond → pas de grésillement / auto-oscillation.

## Améliorations à prévoir (passe son)

- **Plage du notch** : la bande actuelle (~3..14 kHz) est un peu haute. Ajuster
  `PHASER_BASE` / `PHASER_SWEEP_MAX` (ou le nombre de stades) pour un balayage
  plus « chaud » (~200 Hz..5 kHz) si besoin.
- **Nombre de stades** : 8 est classique ; 4 = plus doux, 12 = plus « mordant ».
- **Taux max** : 4 Hz est le haut de la plage wobble ; à confirmer à l'oreille.
- **LFO de forme** : le triangle est linéaire ; un sinus serait plus « doux ».
