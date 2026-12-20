# LFO — basses fréquences (mode 4)

Oscillateur lent de modulation : la **fréquence** suit le CV de l'entrée
**IN 0** (1 V/oct), réglée par les pots **Rate** (fin) et **Octv** (+8
octaves), **IN 1 module** le comportement selon le sous-mode (FM, duty,
morph, détune, reset, slew), et le pot **Levl** règle le **niveau de
sortie**. 10 sous-modes = 4 formes de base (sinus, carré, saw, triangle)
+ duty cycle, tri morph, unisson 3x, sync, clock, random.

- Code DSP : `src/modules/module_lfo.cpp` / `.h` (classe `module_lfo`)
- Appel audio : `src/main.cpp` (case `modeLFO`, 1 seul appel
  `lfo.process`, 44,4 kHz)
- Rate : réutilise **uniquement** `vco.getPhase()` (LUT log note→step),
  les formes sont un **cœur entier propre** (plus de primitives VCO)
- Couleur du mode : `lfoColor` `#F0E802` (jaune)
- Sous-modes : `sine, square, saw, triangle, square duty, tri morph,
  3x unison, sync, clock, random`

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| CV rate | **IN 0** (`anAvg[0]`) | fréquence, 1 V/oct (~0,2 Hz à 0 V, ~130 Hz max) |
| CV mod | **IN 1** (`anRaw[1]`, brut) | rôle selon le sous-mode (voir tableau ci-dessous) |
| Rate | potard rose UR (`anAvg[2]`) | fréquence fine ±~1 octave, dead-zone sur les ~12 % bas |
| Octv | potard jaune LL (`anAvg[4]`) | +0..8 octaves de fréquence |
| Levl | potard bleu LR (`anAvg[3]`) | **niveau de sortie 0..100 %** (+ largeur de pulse en mode clock) |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

| Sous-mode | IN 1 fait |
|-----------|-----------|
| sine / square / saw / triangle | **FM** du rate ±100 %, **0 V = aucune mod** (profondeur aussi échelle par Levl) |
| square duty | duty cycle 0..100 % |
| tri morph | forme, **unipolaire** : triangle (0 V) → saw (+5 V) |
| 3x unison | largeur de détune de l'unisson de 3 sinus, **unipolaire** : 0 V = unison, +5 V = max |
| sync | **reset** : front montant (passage au-dessus de 0 V) → phase remise à 0 (sortie triangle) |
| clock | (non utilisé — la largeur de pulse est sur le pot Levl) |
| random | **slew** du sample & hold : 0 V = instantané, +5 V = le plus lent |

## Comportement

### Cœur de rate (entier, commun aux 10 sous-modes)

```
stepQ16 = getPhase(cv, octave, fine) × 512     // Q16, 1 float par échantillon
ph += stepQ16 ;  wrap à 2^32 (1 période)       // uint32, aucun float
p = ph >> 16                                   // phase 0..65535 pour les formes
phaseTrig = wrap                               // 1 par période (trigger scope + S&H)
```

- Le rate vient de la **LUT logarithmique du VCO** (`vco.getPhase`,
  `freq[2113]`), divisée par **128** (le `/512` historique remontait à
  l'ancienne LUT ; après le fix d'octave le LFO sonnait ~21 s/cycle à 0 V,
  trop lent). La conversion reste 1 lecture float hors du chemin chaud ;
  l'accumulateur de phase est **entier Q16** (pas de soft-float dans la
  boucle audio).
- Plage de fréquence : **~0,1 Hz (CV −3 V, oct 0, fine min) .. ~130 Hz
  (max tout)**, soit ~0,05..260 Hz avec le FM ±100 %.

### Les formes

- **sine** : table 256 entrées Q15 (`sintab.inc`, **partagée avec le VCF**)
  + interpolation linéaire 8 bits sur la phase.
- **square / saw / triangle** : dérivés de la phase par shifts
  (comparateur 32768, rampes `p × 1920 >> 16` / `p × 3840 >> 16`).
- **tri morph** : blend entier `reverse-saw ↔ triangle ↔ saw`
  (2 combinaisons convexes selon le côté de 32768), piloté par
  `IN1 × Levl >> 8`.
- **3x unison** : `sine(ph − off) + sine(ph) + sine(ph + off)` / 3,
  `off = IN1 × Levl >> 14` (déphasage, pas de 3ᵉ accumulateur).

### AM → FM + niveau

- Avant le rework, le sine avait une AM unipolaire 0..200 % + fold et le
  niveau de sortie était **fixe ±4,7 V** ; square/triangle n'avaient
  aucun IN 1. Maintenant :
  - **niveau** : pot Levl → amplitude 0..100 % (sortie centrée 2048).
  - **FM** : `m = (IN1 − 2048) × Levl >> 11` (Q12, ±100 %, 0 V = rien),
    `step' = step × (4096 + m) >> 12` — uniforme sur les 4 formes de base.

### sync / clock / random

- **sync** : détection de front montant sur IN 1 (`in1 > 2048 &&
  lastIn1 <= 2048`) → `ph = 0`. La sortie (triangle) repart de son minimum
  à chaque clock : « S-Gate » du MINT, pour un wobble verrouillé au tempo.
- **clock** : pulse haut quand `p < wdt` (`wdt = Levl × 65536 >> 12`),
  fréquence du LFO, sortie 1088/3008 (−4,7/+4,7 V) : le module devient
  **source de clock** (séquenceur, division par l'Octv/CV).
- **random** : à chaque wrap de phase, une nouvelle valeur cible d'un
  **LFSR 14 bits** (polynôme `0x80000057`, `rnd & 0x3FFF` → Q15 ±32768),
  puis **slew exponentiel** vers la cible : `alpha = 4096 − IN1⁺ × 4094 >> 12`
  (0 V = saut instantané, +5 V = le plus lent — le « LFV » du Quadrax).
  La sortie est donc un S&H lissé à la fréquence du LFO.

## Repérage écran

- Logo LFO en haut, couleur `#F0E802`.
- Ligne sous-menu : le nom du sous-mode (10 entrées).
- Étiquettes des pots (bas d'écran) : rose UR = `Rate`, jaune LL = `Octv`,
  bleu LR = `Levl`.
- Oscilloscope : canal 0 (vert) = IN 1, canal 1 (violet) = sortie ×2,
  trigger = `phaseTrig` (1 par période du LFO).

## Numérique

- **Aucun float dans le chemin audio** : le seul float par échantillon est
  la lecture de la LUT rate (`getPhase`), héritée du VCO. Sin par table +
  interpolation, rampes par shifts, blends par combinaisons convexes,
  pas de division.
- Sortie **bornée 1088..3008 (±4,7 V) par construction** : chaque forme
  est centrée 2048 avec amplitude ≤ 960, échelle par Levl (0..4095).
  Aucun fold, aucun clamp dynamique.
- **Piège de précédence corrigé** (premier flash du rework) : en C,
  `+` lie plus fort que `>>` — `2048 + (x × level) >> 12` était compilé
  `(2048 + x × level) >> 12` (sortie centrée sur le code DAC 0 = −5 V,
  scope « offset très bas »), et l'interpolation sin
  `a + (b − a) × frac >> 8` aussi (sine 256× plus petit). Toutes les
  expressions sont explicitement parenthésées.

## Connaissances

1. **Le LFO ne réutilise plus les primitives de forme du VCO** : seul
   `getPhase()` est partagé (le rate). Les formes du VCO (sine polynôme
   float, `triangle(step, shape)`, `fold()`) ne sont plus appelées par le
   LFO — elles restent pour **Env** (triangle de dessin) et **Calibration**
   (tones de référence).
2. **Sens des pots** : rose UR (`anAvg[2]`) et jaune LL (`anAvg[4]`) non
   inversés ; bleu LR (`anAvg[3]`) **inversé en hardware**
   (`adc::updateAVG`, pcb_version 1) — horaire = plus de niveau.
3. **La FM est aussi échelle par Levl** (`m = (IN1 − 2048) × Levl >> 11`) :
   Levl à 0 = sortie à 0 V **et** FM coupée. C'est voulu (un seul pot pour
   le module) mais à garder en tête au test.
4. **`phaseTrig` du LFO** (wrap de phase) sert de trigger scope et
   déclenche le S&H random — à très basse fréquence, le scope se met à
   jour seulement au rythme des périodes (comportement normal).

## Test / mesure

- **Rate** : IN 0 = 0 V, pots au centre → ~5 s/cycle (0,2 Hz). Octv à
  fond → ~49 Hz. CV +8 V → ~130 Hz.
- **FM** : sine, IN 1 = 0 V → fréquence constante ; +5 V (Levl max) →
  doublée ; −5 V → divisée par 2.
- **duty** : square duty, IN 1 de −5 V à +5 V → front de 0 à 100 %
  (symétrique 50 % à 0 V).
- **tri morph** : IN 1 = 0 V → triangle ; **+5 V → saw** (unipolaire : un CV
  0→+5 V standard couvre tout le morph, MT.1.4.5).
- **3x** : IN 1 = 0 V → unisson collant (sine) ; +5 V → battement large
  (unipolaire : 0 V = unison atteignable avec un CV 0→+5 V, MT.1.4.5).
- **sync** : triangle, IN 1 = clock → la phase repart de 0 à chaque front
  montant ; sans clock, free-run.
- **clock** : Levl = 50 % → carré 50 % à la fréquence du LFO ; Levl min →
  pulses courts.
- **random** : IN 1 = 0 V → S&H à chaque cycle ; +5 V → transitions
  lentes (LFV).
- **Niveau** : Levl à fond → ±4,7 V ; au minimum → sortie ~0 V (pas de
  fold/clip, contrairement à l'ancienne AM 200 %).
