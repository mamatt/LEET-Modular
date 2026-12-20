# Noise — générateur de bruit blanc (mode 7)

Générateur de **bruit blanc** pilotable en CV : le niveau est fixé par le
potard **Levl** et **amplitude-modulé par IN 0** (porte / VCA), et **IN 1
assombrit le bruit** (lowpass un pôle, blanc → sombre ~110 Hz). Implémenté en
entier pur : LFSR 32 bits, pas de division, pas de float.

- Code DSP : `src/modules/module_noise.cpp` / `.h` (classe `module_noise`)
- Appel audio : `src/main.cpp` (case `modeNoise`, fonction `OnTimer`, 44,4 kHz)
- Couleur du mode : `noiseColor` `#00ffff` (cyan)
- Sous-modes : aucun (1 seul, « white noise »)

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| Gate / AM | **IN 0** (`anRaw[0]`, brut) | amplitude du bruit : −5 V = muet, 0 V = moitié, +5 V = max |
| Niveau | potard **Levl** (bleu LR, `anAvg[3]`) | niveau du bruit 0..max |
| CV sombre | **IN 1** (`anRaw[1]`, brut) | assombrit le bruit : 0 V = blanc, +5 V ≈ 110 Hz |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

> Potards **rose UR** et **jaune LL** : **non utilisés** en mode Noise.

## Comportement

### Générateur (LFSR 32 bits)

```
LowBit = Rnd & 1
Rnd    = (Rnd >> 1) ^ (LowBit ? 0x80000057 : 0)
sortie = 2048 ± volume        // 2 niveaux, centré sur 0 V
```

- LFSR de Galois (shift droit, taps 31/6/0), période ~2³²−1 échantillons
  (~16 min à 44,4 kHz) — pas de motif audible.
- Sortie **2 niveaux** (`2048 ± volume`) : c'est du bruit blanc au sens
  statistique (les bits sont aléatoires), rendu « crépitant » typique du PRNG.

### Amplitude (IN 0 × potard Levl)

```
vol = (IN0 × Levl) >> 13          // 0..4095
vol = min(vol, 2047)              // borné : sortie jamais hors plage DAC
```

- **IN 0** est l'amplitude en CV : −5 V → muet, 0 V → moitié du potard,
  +5 V → max. Un gate carré sur IN 0 = rafales de bruit.
- Le potard **Levl** divise linéairement l'amplitude.
- **Le bornage à 2047 est le fix de clipping** : l'ancien code laissait
  `vol` monter à 4095, donc `2048 + 4095 = 6143` > 4095 → le bruit
  **dépassait la plage DAC** (wrap-around, distorsion dure) dès IN 0 > 0 V
  avec Levl haut.

### Assombrissement (IN 1 → lowpass un pôle)

```
t    = max(0, IN1 − 2048)         // 0..2047 (CV négatif = aucun effet)
coef = clamp(4096 − 2·t, 64, 4096)
lp  += (sortie − lp) × coef >> 12 // one-pole, alpha = coef/4096
```

- **0 V (ou moins) sur IN 1** → `coef = 4096` → passage brut (blanc).
- **+5 V** → `coef = 64` → α = 0,0156 → **−3 dB ≈ 110 Hz** (bruit sombre,
  « vent » / « rumble »).
- Le CV est unipolaire : il n'assombrit que vers le positif, comme un potard
  de résonance inversé. Le lissage du CV n'est pas nécessaire (le one-pole
  interne lisse déjà la sortie).
- Même famille numérique que le lowpass in-loop du Delay (1 mul + 1 shift par
  échantillon, pas de division, pas de soft-float).

## Formule complète (1 échantillon)

```
vol   = min( (IN0 × Levl) >> 13, 2047 )
bruit = 2048 ± vol                        // LFSR
t     = max(0, IN1 − 2048)
coef  = clamp(4096 − 2t, 64, 4096)
lp   += (bruit − lp) × coef >> 12
sortie = lp                               // borné 1..4095 par construction
```

`lp` est initialisé à 2048 (DC) au démarrage → pas de transitoire à la mise
sous tension.

## Numérique

- `vol` : `4095 × 4095 >> 13` ≤ 4095, borne à 2047 → `2048 ± 2047` =
  **1..4095**, jamais hors plage DAC (pas de clip, pas de wrap).
- `lp` : `|bruit − lp| ≤ 4095`, `coef ≤ 4096` → produit ≤ 16,8 M, tient dans
  un int32. `lp` reste borné 1..4095 (combinaison convexe).
- Coût : ~15 instructions/échantillon en plus du LFSR (~1 %) du budget ISR
  (2430 cycles/échantillon).

## Repérage écran

- Logo Noise en haut, couleur `#00ffff`.
- Ligne sous-menu : « white noise » (unique).
- Étiquettes des pots (bas d'écran) :
  - rose (UR) : (vide, non utilisé)
  - jaune (LL) : `Levl`
  - bleu (LR) : (vide, non utilisé)
- Oscilloscope : canal 0 = IN 1 (le CV d'assombrissement), canal 1 = sortie
  bruit ×2.
- Valeurs affichées en bas : potentioms + `In 0` / `In 1` (brut, en LSB).

## Connaissances

1. **IN 0 n'est pas une entrée audio ici** : le bruit est la source, IN 0 est
   une **commande d'amplitude** (porte). Sans CV sur IN 0 (entrée flottante),
   le niveau du bruit suit le niveau de repos du jack — brancher un CV DC ou
   un gate pour un comportement déterministe.
2. **Bruit 2 niveaux** : la sortie n'est pas un bruit « gaussien » multi-niveaux
   mais un signal aléatoire à 2 niveaux (±vol). C'est le rendu classique d'un
   PRNG ; le lowpass d'IN 1 le rend plus doux.
3. **Sens du potard Levl** : canal 4 (jaune LL), **non inversé** en hardware
   (`adc::updateAVG`) → sens horaire = plus fort.

## Test / mesure

- **Clip** : IN 0 = +5 V, Levl = max → l'oscilloscope doit montrer un bruit
  plein écartement **sans plateau** (avant le fix : plat à ±4095).
- **Porte** : IN 0 = gate carré 0/5 V → rafales de bruit nettes, pas de clac
  (le one-pole d'assombrissement lisse les fronts quand IN 1 > 0 V).
- **Assombrissement** : IN 1 de 0 V à +5 V → le bruit passe de blanc à
  « vent » grave ; à +5 V le contenu aigu est quasi nul (spectre coupé ~110 Hz).

## Améliorations à prévoir (suite)

- **Bruit rose / brun** : sous-modes supplémentaires (intégrateur + LP pour du
  pink, double intégration pour du brown) — utile pour textures et percussions.
- **Lissage du gate IN 0** : un one-pole sur l'amplitude (comme le VCA) pour
  éviter les clacs sur des gates très secs.
- **Trigger** : mode « burst » déclenché par front de IN 0 (noise hit
  percussif) au lieu de l'AM continue.
