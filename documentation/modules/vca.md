# VCA — Voltage Controlled Attenuator (mode 2)

Atténuateur piloté en tension : le signal audio **IN 0** est multiplié par un
gain piloté par le CV **IN 1**, avec un niveau global (potard bleu) et une
sensibilité CV (potard jaune). Gain **0..1×** (atténuateur, pas
d'amplification).

- Code DSP : `src/modules/module_vca.cpp` / `.h` (classe `module_vca`)
- Appel audio : `src/main.cpp` (case `modeVCA`, fonction `OnTimer`, 44,4 kHz)
- Couleur du mode : `vcaColor` `#fc5606` (rouge-orange)
- Sous-modes : aucun (1 seul, `mode_VCA`)

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| Audio | **IN 0** (`anRaw[0]`, brut) | signal à atténuer, 0 V = 2048 |
| Contrôle | **IN 1** (`anRaw[1]`, brut) | commande de gain, 0 V = gain nul, +5 V = gain max |
| Niveau | potard **bleu LR** (`anAvg[3]`) | niveau global 0..100 % |
| Seuil | potard **jaune LL** (`anAvg[4]`) | offset de déclenchement du CV, ±~1,3 V (centre = 0 V nominal) |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

> Potard **rose UR** : **non utilisé** en mode VCA.

## Comportement

### Gain piloté (CV IN 1)

```
T      = (potJaune − 2048) >> 3               // seuil (±255 LSB ≈ ±1,3 V)
cv     = seuil_genou_doux(IN1 − 2048, T, W=240)   // voir section « Seuil »
cv     = min(cv, 960)                         // 0..+5 V
pot    = potBleu >> 2                        // 0..1023 (Q10)
cible  = cv × pot >> 6                       // Q14, max ≈ 0,94×
gain   = one-pole(cible)                     // lissé (voir ci-dessous)
```

- **0 V sur IN 1** → gain 0 (sortie muette).
- **+5 V sur IN 1** → gain maximal ≈ 0,94× (−0,55 dB), multiplié par les
  potards bleu et jaune.
- En dessous de 0 V : gain clamped à 0. Au-dessus de +5 V : gain clamped au
  max (l'excès de CV n'amplifie pas).

### Lissage anti-clac (one-pole)

Le gain effectif n'est **pas** la valeur instantanée du CV : c'est un filtre
un pôle qui suit la cible.

```
gain += (cible − gain) >> 8  +  signe(cible − gain)
```

- Constante de temps **τ = 256 échantillons ≈ 5,8 ms** @ 44,4 kHz.
- Le `+ signe(…)` garantit la convergence même quand `|cible − gain| < 256`
  (sans lui, le shift tronquerait et le gain stagnerait à ±255/16384 ≈ ±1,5 %).
- Effet musical : un front de gate (0→5 V) ouvre le VCA en ~5,8 ms exponentiel
  au lieu d'un saut instantané → **pas de claquement** sur les attaques de
  porte, ni sur les rebonds de connectique.
- Le CV d'entrée est lu **brut** (`anRaw[1]`, pas la moyenne `anAvg[1]`) : le
  one-pole interne fait tout le lissage, ce qui donne une attaque plus rapide
  et un bruit de CV résiduel atténué (~55 dB au-delà de ~28 Hz).

### Seuil de déclenchement (potard jaune LL, « Sens ») — genou doux

```
T    = (potJaune − 2048) >> 3                // seuil : ±255 LSB (≈ ±1,3 V)
cv0  = IN1 − 2048
si cv0 ≤ T        -> cv = 0                  // sous le seuil : fermé
si cv0 ≥ T + W    -> cv = cv0                // au-dessus : courbe nominale
sinon              -> cv = (cv0 − T) × (T+W) / W   // rampe du genou, W = 240
```

Le potard **jaune** décale le **point de déclenchement** du VCA : c'est
l'offset de CV en dessous duquel le VCA est entièrement fermé.

- **Centre (50 %)** = nominal : 0 V = fermé, +5 V = gain max.
- **Au-dessus du centre** : le VCA commence à ouvrir plus tard (seuil
  positif). C'est le trim prévu pour **compenser une fuite résiduelle** :
  un petit résidu de CV sur IN 1 (jamais un 0 V parfait) ouvre le VCA d'un
  peu ; un seuil juste au-dessus de ce résidu le garde fermé à 0 V.
- **En dessous du centre** : le VCA ouvre plus tôt (seuil négatif), pour
  compenser un offset de CV négatif.

Plage du seuil : ±255 LSB ≈ ±1,3 V autour du 0 V nominal.

**Genou doux (W = 240 LSB ≈ 1,25 V)** : un seuil *dur* aurait coupé la queue
de release (le bas de la courbe, entre le résidu et le seuil) et rogné le
gain max à +5 V. Avec le genou, le gain retombe à zéro au seuil puis remonte
en rampe linéaire jusqu'à se recoller à la courbe nominale à T + W : le zéro
reste tué, **+5 V atteint toujours le gain complet**, et la release ne fait
que s'atténuer très doucement juste au-dessus du seuil au lieu d'être
tranchée. Le réglage idéal : mettre **Sens juste au-dessus** du résidu de CV
(mesurable via `in rms` sur IN 1 à CV repos) — plus le seuil dépasse le
résidu, plus la fin de la release est écrêtée.

### Dither

Un bruit uniforme ±1 LSB (PRNG xorshift32) est ajouté avant la quantification
finale 12 bits. Il décorrèle l'arrondi du produit `signal × gain` et supprime
les harmoniques de quantification audibles sur les passages doux (gain faible).

### Clip final

La sortie est clampée à `0..4095` avant d'être envoyée au DAC.

## Formule complète

```
T        = (potJaune−2048)>>3                // seuil, genou doux W = 240 LSB
cv       = min( seuil_genou_doux(IN1−2048, T, 240), 960 )
gainQ14  = lissé( cv × (potBleu>>2) >> 6 )
dither   = (xorshift32() & 32767) − 16384          // ±1 LSB en Q14
sortie   = 2048 + ( (IN0 − 2048) × gainQ14 + 8192 + dither ) >> 14
sortie   = clamp(sortie, 0, 4095)
```

`+8192` = arrondi au plus proche (2¹³/2) avant le `>>14`.

## Repérage écran

- Logo VCA en haut, couleur `#fc5606`.
- Ligne sous-menu : « vca » (unique).
- Étiquettes des pots (bas d'écran) :
  - rose (UR) : absente (non utilisé en mode VCA)
  - jaune (LL) : `Sens`
  - bleu (LR) : `Gain`
- Oscilloscope : canal 0 = IN 0, canal 1 = sortie VCA.
- Valeurs affichées en bas : potentioms + `In 0` / `In 1` (brut, en LSB).

## Connaissances

1. **Le « env » n'est pas un potard** : la commande de gain vient du **CV IN 1**
   (pas d'un potard). Le routage réel des pots est :
   - **potard bleu (LR) = niveau/gain** (`anAvg[3]` → paramètre `envAmp`),
   - **potard jaune (LL) = seuil de déclenchement** (`anAvg[4]` → paramètre `sens`),
   - **potard rose (UR)** = non câblé au VCA (étiquette cachée, pas de barre).
   Les étiquettes `potsName[]` reflètent ce routage.

2. **Gain max < 1×** : le plafond est ~0,94× (−0,55 dB) par conception
   (CV borné à +5 V). Un VCA classique est un atténuateur ; si l'on veut du
   gain > 1× il faudrait élargir la plage CV et prévoir l'anti-clipping.

3. **Direction des potards** : les potards LR et UR sont **inversés en
   hardware** (routage) puis re-inversés par `adc::updateAVG` et, en
   `pcb_version == 1`, par `main.cpp` (`OnTimer`). Le double retournement rend
   le sens final dépendant de la version PCB. Si un potard semble tourné dans
   le mauvais sens, c'est là qu'il faut regarder — pas dans le DSP du VCA.

4. **Le VCA n'est jamais dans le chemin quand on change de mode** : le fade
   global du DAC (`dac.fadeQ15`) appliqué pendant l'écriture de la config flash
   s'applique à **toutes** les sorties, VCA compris.

5. **Pas d'anti-aliasing entrée** : `IN 0` est échantillonné 12 bits à 44,4 kHz
   sans filtre anti-repliement. Au-delà de ~20 kHz, le contenu d'entrée est
   replié dans la bande audible. C'est une limite hardware, pas du code VCA.

## Test / mesure

- **Bruit de fond** : mode `Calibrate → pass_thru` (IN 0 → OUT 0) pour
  mesurer le plancher de bruit de l'entrée seule ; puis en mode VCA avec
  IN 1 = 0 V, la sortie doit être silencieuse (gain 0).
- **Courbe gain** : IN 0 = sin 1 kHz amplitude fixe, balayer IN 1 de 0 V à
  +5 V → la sortie doit croître de 0 à ~−0,5 dB linéairement (en dB, pente
  constante). Le potard bleu divise linéairement la courbe.
- **Clac** : IN 1 = gate carré (0/5 V) via générateur ; écouter en sortie →
  attaque ~6 ms sans clac, même sur un signal continu.
