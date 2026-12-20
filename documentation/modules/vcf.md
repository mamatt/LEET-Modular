# VCF — Voltage Controlled Filter (mode 3)

Filtre passe-bas résonant piloté en tension : le signal audio **IN 0** est
filtré, la fréquence de coupure est pilotée par le potard **Cutf** (+ wobble
dont l'intensité est réglée par le potard **Wobl**), la résonance par le
potard **Reso**. Implémenté comme un **biquad entier à placement de pôles**
(RBJ), 100 % math fixe — la puce n'a pas de FPU et l'ancien code flottant
gelait l'écran.

- Code DSP : `src/modules/module_vcf.cpp` / `.h` (classe `module_vcf`)
- Appel audio : `src/main.cpp` (case `modeVCF`, fonction `OnTimer`, 44,4 kHz)
- Couleur du mode : `vcfColor` `#61ff79` (vert clair)
- Tables générées : `src/modules/vcf_*.inc` + `sintab.inc` (voir
  `firmware/tools/vcf_tables.py`, `vcf_pole.py`)

## Sous-modes

| ID | Libellé | Topologie |
|----|---------|-----------|
| 0 | `2 poles` | un biquad résonant (classique), sans drive |
| 1 | `4 poles moog` | deux biquads en cascade + *slope drive* Moog |
| 2 | `test` | passage brut (passthrough, dev) |

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| Audio | **IN 0** (`anRaw[0]`, brut) | signal à filtrer, 0 V = 2048 |
| CV cutoff | **IN 1** (`anRaw[1]`, brut) | module le cutoff : 0 V = valeur du potard, ±5 V = ±4 octaves |
| Cutoff | potard **Cutf** (`anAvg[4]`) | fréquence de coupure, 8 octaves |
| Reso | potard **Reso** (`anAvg[3]`) | résonance (Q) + fréquence du wobble |
| Wobl | potard **Wobl** (`anAvg[2]`) | intensité du wobble, 0 = aucun |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

> Le routage des 3 pots (rose UR / jaune LL / bleu LR) vers `anAvg[2..4]` est
> celui de `main.cpp` ; la doc VCA détaille l'inversion hardware des pots.
> Seule la plage/le sens de chaque pot compte ici.

## Comportement

### Placement de pôles (stabilité garantie)

Le biquad place ses pôles **directement** à `r·e^{±jω₀}` :

```
u  = sin(ω₀) / (2Q)                // 0 <= u < 1
r  = 1 - u                         // module du pôle (RBJ, pic ≈ Q)
a1 = 2·r·cos(ω₀)      a2 = r²       // pôles complexes (sin > 0)
b0 = (1 - a1 + a2)/4      b1 = 2·b0 // zéros en z = -1
```

Comme `|pôle| = r < 1` **par construction** (et les pôles restent complexes
car `sin(ω₀) > 0`), le filtre est **inconditionnellement stable** — pas
d'auto-oscillation, pas de divergence, quelle que soit la valeur de `Q`.
L'ancien code posait `q = reso/512` (jusqu'à 8× de feedback) avec
`fb = q + q/(1-cut)`, qui divergeait quand `cut → 1`.

### Résonance (potard Reso)

```
Q  = 0.7071 + (res8 / 255) × 7.293        // 2 pôles, res8 = reso >> 4
Q' = max(0.5, Q / 2)  par section         // 4 pôles (cascade)
```

- **Pic de gain ≈ Q** : ~18 dB à fond de Reso en 2 pôles, ~24 dB en 4 pôles.
- La fréquence à **-3 dB** suit `fc` ; le **gain DC = 1** (pas de boost à bas
  freq).
- À fond de Reso le filtre **ring** (résonance soutenue) mais reste stable
  (les échos décroissent, `r < 1`).

### Cutoff (potard Cutf) + wobble

- **8 octaves**, 30 Hz → 7,5 kHz, table de 256 entrées **espaceées en log**
  (l'octave grave est fine, l'aigu est grossier — naturel pour un cutoff).
- **Wobble** : un LFO **0,1 → 2,5 Hz** (la fréquence croît avec Reso) module le
  cutoff. La profondeur = `vcfWobDepth[res8]` (4 → 19 pas de table, soit
  ~±0,125 → ±0,6 octave à fond de Reso) **× potard Wobl** (0 = aucun wobble,
  100 % = profondeur max). Résultat : Reso élevé = ring + wobble plus
  rapide ; le potard Wobl règle l'intensité.
- **CV** (`IN 1`) : le cutoff effectif = `potard + (CV − 2048)`, borné à
  0…4095. **0 V** = valeur du potard, **+5 V** = +4 octaves, **−5 V** = −4
  octaves (le CV de ±2048 couvre ±128 pas de table = ±4 octaves sur la plage de 8). *Bug MT.1.4.x* : un `>> 4` résiduel réduisait le CV à ±128 = ±0,25 octave, donc un potard CV manuel à peine perceptible — corrigé MT.1.4.3.

### Drive Moog (4 pôles seulement)

Un détecteur de pente sur l'entrée accentue les attaques :

```
drive = (in - inPrev) × (resN15 >> 2) >> 15     // 0 à l'état stable
x     = (in + drive) >> 1
```

Zéro en régime permanent, fort sur les flancs → le « grunt » caractéristique
d'un VCF Moog. Le sous-mode `2 poles` n'a **pas** de drive (son plus lisse).

## Numérique (validé par simulation bit-exact int32/int64)

```
coefficients  : Q23 (int32)     signal : Q15
produit par terme : int64, puis >> 23
entrées/sorties  : 12 bits (2048 = 0 V)
```

- **Aucune division, aucun soft-float, aucun appel de bibliothèque** dans le
  chemin audio (vérifié dans l'assembleur : uniquement `mul`/`mulh`).
- Budget CPU : `r4pole1` ≈ 151 instructions, `r2pole1` ≈ 112 → ~8 % du budget
  ISR (2430 cycles/échantillon @ 44,4 kHz).
- **Marges de débordement** (carré 440 Hz pleine échelle, balayage complet de
  l'espace des pots, 2048 configurations) :
  - 2 pôles : état interne max ~280 k → marge ×7700 sur int32.
  - 4 pôles : état interne max ~18 M → marge ×120 sur int32.
  - Aucun débordement trouvé.
- **Clip sortie** : `vcfOut12` clamp la sortie sur **±960 LSB**
  (1088..3008, le plafond de la chaîne, comme tous les autres modules) avant
  le DAC. L'ancien clamp ±2047 (rail DAC, ±10,7 V) surchargeait l'étage
  d'entrée du module suivant dès Reso > moitié avec un signal ±5 V (pic de
  gain ≈ Q ≈ 8×) : saturation mesurée, sortie plate à 0/4095.

## Formule complète (1 échantillon, 2 pôles)

```
in15  = (sample - 2048) << 3                    // Q15, 1 bit de garde
idx   = wobble( cutoff>>4, res8, wobl8 )        // + clamp 0..255
      // idx : index de la table de cutoff (modulé par le LFO,
      //       profondeur × potard Wobl)
u     = (sinW0[idx] × inv2Q2[res8]) >> 23
r     = 2^23 - u                                // = 1 - u, Q23
a1    = (r × (cosW0[idx] << 1)) >> 23            // 2 r cos
a2    = (r × r) >> 23                            // r²
b0    = (2^23 - a1 + a2) >> 2                    // (1 - a1 + a2)/4
b1    = b0 << 1                                  // 2 b0
x     = in15 >> 1
y     = (b0·x >> 23) + d1
d1    = (b1·x >> 23) + (a1·y >> 23) + d2
d2    = (b0·x >> 23) - (a2·y >> 23)
out   = clamp(y >> 2, -960, 960) + 2048          // plafond chaîne 1088..3008
```

Le 4 pôles cascade la même section deux fois (deux jeux d'états `d1,d2` /
`d1b,d2b`) et ajoute le drive en entrée.

## Repérage écran

- Logo VCF en haut, couleur `#61ff79`.
- Ligne sous-menu : `2 poles` / `4 poles moog` / `test`.
- Étiquettes des pots (bas d'écran) : `Wobl` (rose UR), `Cutf` (jaune LL),
  `Reso` (bleu LR).
- Oscilloscope : canal 0 = IN 0, canal 1 = sortie VCF.

## Connaissances

1. **Pourquoi tout est en entier** : la GD32VF103 est un RV32IMAC **sans FPU**.
   Chaque op flottant = appel de bibliothèque ; à 44,4 kHz dans l'ISR, l'ancien
   code flottant affamait la boucle écran (freeze). Le biquad ici est 100 %
   entier (Q23/Q15, `mul`/`mulh`), ce qui a résolu le freeze.

2. **Stabilité par construction** : ne pas « simplifier » les coefficients en
   arrondissant les pôles — l'ancien bug venait d'un arrondi Q15/Q23 qui
   plaçait le pôle **hors** du cercle unitaire (cutoff grave + Q élevé).
   Le placement `r = sqrt(1 - sin(ω₀)/(2Q))` évite ça.

3. **`res8 = reso >> 4`** : la table `vcfInv2Q*` et `vcfWobDepth` sont indexées
   sur les 8 bits hauts du potard 12 bits (256 entrées). Résolution de résonance
   volontairement grossière (lisse le bruit du potard).

4. **Wobble réglable** : la profondeur (4 → 19 pas de `vcf_wobdepth.inc` ×
   potard Wobl) a été jugée « trop prononcée » à fond de Reso → le potard
   rose (Wobl, `anAvg[2]`) règle l'intensité de 0 à 100 %. La forme de la
   table reste un choix musical (`vcf_wobdepth.inc`).

5. **Sous-modes persistés** : la valeur `Menu.subMode` sauvegardée (quand la
   persistance sera remise) doit rester < `vcfSubMenuMax` (3) ; un ancien
   sous-mode hors plage retombe sur le défaut (géré par le check de
   `main.cpp`).

## Test / mesure

- **Bande passante** : IN 0 = sin 1 kHz amplitude fixe, balayer Cutf de 0 à 100 %
  → le -3 dB doit suivre de ~30 Hz à ~7,5 kHz (8 octaves).
- **Résonance** : Reso à fond, cutoff fixé → pic ≈ 18 dB (2 pôles) / ~24 dB
  (4 pôles) qui ring puis décroît (stabilité : il ne doit **pas** s'auto-
  osciller indéfiniment).
- **Wobble** : Wobl = 0 → aucun wobble (cutoff pile à la valeur du potard) ;
  Wobl max + Reso élevé, cutoff médian → le cutoff doit « onduleer »
  (0,1 → 2,5 Hz).
- **Plafond de sortie** : Reso max + signal fort (VCO ±5 V, cutoff sur le
  signal) → la sortie doit rester dans 1088..3008 (le pic résonant clippe au
  plafond de la chaîne), **jamais** au rail DAC 0/4095 (±10,7 V).
- **Drive Moog** : 4 pôles, Reso élevé, IN 0 = carré → « grunt » accentué sur
  les attaques, absent en régime permanent.
- **Écran** : le mode VCF doit se dessiner sans freeze (LED verte qui clignote
  régulièrement) — c'était le bug d'origine.

## Améliorations à prévoir (suite)

- **Clip sortie doux** : `vcfOut12` clippe dur au plafond de la chaîne
  (±960 LSB). Si l'overdrive (Reso max + signal fort) est trop agressif,
  ajouter un genou doux (soft-clip) à la place du clip dur.
- **CV sur cutoff** : fait (`IN 1`, ±5 V = ±4 octaves) + lissé (one-pole
  tau = 256, tue le jitter du jack flottant). À prévoir : une sensibilité
  réglable.
