# VCO — oscillateur (mode 1)

Oscillateur principal du module : la hauteur suit le **CV note** de l'entrée
**IN 0** (1 V/oct), réglée par les pots **Note** (fin) et **Octv** (+8 octaves),
et **IN 1 module** la sortie selon le sous-mode (AM, FM, duty, morph, détune).
12 sous-modes = 4 formes de base (sinus, carré, saw, triangle) ×
{AM, FM} + les variantes propres (pw, morph, unisson 3x).

- Code DSP : `src/modules/module_vco.cpp` / `.h` (classe `module_vco`)
- Appel audio : `src/main.cpp` (case `modeVCO`, 1 seul appel `vco.process`,
  44,4 kHz)
- LUT de fréquence : `src/res/frequency.cpp` (`freq[2113]`, float),
  **généré** par `firmware/tools/generateLUT.py` (régénérer, ne pas éditer)
- Couleur du mode : `vcoColor` `#0E11C7` (bleu foncé)
- Sous-modes : `sine, sine fm, square, square fm, square pw, square 3x,
  saw, saw fm, saw 3x, triangle, tri morph, tri 3x`

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| CV note | **IN 0** (`anAvg[0]`) | hauteur, 1 V/oct (≈ 24 Hz à 0 V, +2 V ≈ 65 Hz E1) |
| CV mod | **IN 1** (`anRaw[1]`, brut) | rôle selon le sous-mode (voir tableau ci-dessous) |
| Note | potard rose UR (`anAvg[2]`) | accord fin ±~1 octave, dead-zone sur les ~12 % bas |
| Octv | potard jaune LL (`anAvg[4]`) | +0..8 octaves (pas de 1 octave) |
| Levl | potard bleu LR (`anAvg[3]`) | profondeur de la modulation IN 1 |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

| Sous-mode | IN 1 fait |
|-----------|-----------|
| sine / square / saw / triangle | **AM** 0..100 % (−5 V = 0, 0 V = moitié, +5 V = max) |
| sine fm / square fm / saw fm | **FM** ±100 % de la fréquence, **0 V = aucune mod** |
| square pw | duty cycle 0..100 % |
| tri morph | forme : reverse-saw (−5 V) → triangle (0 V) → saw (+5 V) |
| square 3x / saw 3x / tri 3x | largeur de détune de l'unisson de 3 oscillateurs |

## Comportement

### Cœur d'oscillation (float, common aux 12 sous-modes)

```
step = getPhase(cv, octave, fine)          // LUT log, unités de phase/échantillon
phase += step ; wrap à 65536 (dans les 2 sens)
sortie = forme(phase)                       // 1088..3008 (±4,7 V)
```

- **Accumulateur de phase en float**, 1 période = 65 536 unités. Le `step`
  provient de la **LUT logarithmique** `freq[2113]` (CV −3 V..+8 V) →
  1 V/octave exact, quelle que soit la forme.
- `getPhase` : `sum = cv + p_octave − 384 + p_note`, **borné 0..65535** avant
  la LUT (l'ancien wrap implicite `int → uint16_t` envoyait le CV très bas sur
  le clamp **haute** fréquence au lieu du clamp bas — corrigé).
- `phaseTrig` = front montant de la phase (détection 32768) : utilisé par
  l'oscilloscope (trig) et par les modes LFO/Env/Cal.
- **Le niveau est toujours 1088..3008 par construction** : l'AM est une
  combinaison convexe, la FM n'échelle que le step, les 3x font une moyenne
  de 3 oscillateurs de poids égaux.

### Les formes

- **sine** : polynôme d'Abramowitz & Stegun (5 mul float par échantillon).
- **square** : comparateur `phase > pw` ; `pw = 32768` = 50 %, mode pw :
  `pw = IN1 × Levl >> 8` → **0..100 %** (l'ancien code plafonnait à 25 %).
- **saw / reverse-saw / triangle** : rampe `morphRamp(phase, shape)` :
  `shape = 0` → reverse-saw, `32768` → triangle, `65535` → saw. Le mode
  **tri morph** envoie `shape = IN1 × Levl >> 8` sur toute la plage
  (l'ancien « triangle saw » ne couvrait que la moitié
  reverse-saw → triangle).
- **3x (unison)** : 3 accumulateurs `phase1/2/3` centrés sur `step` avec
  `±dist` (`dist = IN1 × Levl >> 17`). Si `dist > step` (notes très graves),
  le décalage négatif **wrap dans le sens inverse** (l'oscille inverse, pas de
  dérive). `square 3x` : 3 carrés ±320 autour de 2048. `saw 3x` / `tri 3x` :
  moyenne de 3 rampes (l'ancien `triangle3x` pondérait l'osc central 2× à
  cause d'une précedence `>>` — corrigé).

### AM / FM (uniformes sur les formes)

```
AM :  g = (IN1 × Levl) >> 12              // Q12, 0..4095
      sortie = 2048 + (w × g) >> 12       // w = forme − 2048  →  1088..3008

FM :  m = (IN1 − 2048) × Levl >> 11       // Q12, −4096..+4095
      step' = step × (1 + m/4096)         // ±100 %, 0 V = aucune mod
      (step' < 0 → 0 : oscillateur arrêté à −100 %)
```

- Avant le rework les 3 formes n'avaient **pas le même centrage ni le même
  gain** (FM sine centrée −1024, FM square/triangle non centrées et à
  échelles différentes, AM square sans `<<2`) : « 0 V » ne voulait pas dire
  « pas de modulation » de la même façon selon la forme. Maintenant c'est
  uniforme partout.

### LUT de fréquence (fix d'octave)

`generateLUT.py` calculait `xStep = 2 × periodLength × f / FS`, mais la
période réelle de l'oscillateur vaut 65 536 unités (pas 2×65 536) → **le VCO
sonnait une octave au-dessus de la note encodée**. Le facteur 2 a été retiré
et la LUT régénérée (0 V ≈ 65 Hz). Conséquences :

- Le VCO entier a **descendu d'une octave** par rapport à l'avant.
- L'affichage `Freq : XXHz` (line 1 de l'écran) utilisait la formule
  compensée `phaseC × 44400 / (2×65536)` : elle a été corrigée en
  `phaseC × 44400 / 65536` (sinon il affichait 2× moins que la réalité).
- **Les modes qui partagent le cœur VCO sont affectés** : LFO (le rate est
  `getPhase/128` — la plage a été re-définie lors du rework du LFO, cf.
  `modules/lfo.md`) et Calibration (les constantes durcies
  `phaseC = 450 / 1299` restent calées sur l'ancienne LUT — à corriger au
  passage du mode Cal, cf. Améliorations).

## Repérage écran

- Logo VCO en haut, couleur `#0E11C7`.
- Ligne sous-menu : le nom du sous-mode (12 entrées).
- Étiquettes des pots (bas d'écran) : rose UR = `Note`, jaune LL = `Octv`,
  bleu LR = `Levl`.
- Oscilloscope : canal 0 (cyan) = IN 1 (le CV de modulation), canal 1 (violet)
  = sortie oscillateur ×2, trigger = `phaseTrig`.
- Line 1 (bas) : `Freq : XXHz` (fréquence du step courant — seule en mode VCO).

## Numérique

- Le cœur est **encore en float** (accumulateurs de phase, polynôme sin,
  LUT float 8,4 Ko de flash). C'est le module le plus coûteux par échantillon
  du firmware (soft-float sur RV32IMAC sans FPU) — le rewrite fixed-point est
  reporté (voir Améliorations).
- Borne int32 AM : `w ≤ 960`, `g ≤ 4095` → produit ≤ 4 M, OK.
- `phase1..3` ne sont jamais réinitialisés entre sous-modes (hérité) : le
  premier échantillon d'un unison peut être un peu « froid », inaudible.

## Connaissances

1. **Le VCO prête ses primitives aux autres modes** : `sine()`, `square()`,
   `triangle()`, `fold()`, `ad2phase()`, `getPhase()`, `phaseC`, `phaseTrig`
   sont **publics** et utilisés par l'**Env** (triangle de dessin) et la
   **Calibration** (tones de référence). Le **LFO** ne réutilise plus que
   `getPhase()` pour son rate (ses formes sont un cœur entier propre, cf.
   `modules/lfo.md`). Toute signature changée casse ces modes — les garder
   stables.
2. **L'AM n'est pas un VCA** : elle multiplie l'oscillateur lui-même
   (sortie 0..100 % de l'amplitude), pas un signal externe.
3. **0 V sur IN 0 ≈ 24 Hz**, pas 65 Hz : `getPhase` applique un offset
   `−384` (2 octaves) au CV brut. 65 Hz (E1) tombe à +2 V.
4. **Sens des pots** : rose UR (`anAvg[2]`) non inversé ; jaune LL
   (`anAvg[4]`) non inversé ; bleu LR (`anAvg[3]`) **inversé en hardware**
   (`adc::updateAVG`, pcb_version 1) — horaire = plus de profondeur.

## Test / mesure

- **1 V/oct** : IN 0 de −3 V à +3 V → la fréquence doit doubler à chaque
  volt (le `Freq :` de l'écran permet de le lire).
- **FM** : IN 1 = 0 V → aucun effet ; +5 V (Levl max) → fréquence doublée ;
  −5 V → fréquence divisée par 2.
- **pw** : IN 1 de −5 V à +5 V → le front du carré glisse de 0 à 100 %
  (symétrique à 50 % à 0 V).
- **tri morph** : IN 1 = 0 V → triangle parfait ; ±5 V → saw / reverse-saw.
- **3x** : IN 1 = 0 V → unisson collant ; +5 V → battement large (chorus).
- **Clamp bas** : CV très négatif + Octv à fond → fréquence mini stable
  (avant le fix : saut à la fréquence max).

## Améliorations à prévoir (suite)

- **Phase C — rewrite fixed-point** (le vrai gain perf) : phase 16/32 bits,
  sine par LUT int16 + interpolation (le VCF a déjà un `sinTab256` Q15
  réutilisable), saw/triangle par rampe Bresenham, LUT en float conservée
  pour la conversion note→step (1 fois par échantillon, hors du chemin
  chaud). Divise le coût ISR par ~5-10 et élimine le drift float.
- **Calibration** : constantes `phaseC = 450` (≈ 303 Hz) et `1299` (≈ 882 Hz,
  étiquetée « 440 Hz » à l'ancienne LUT) à recalibrer sur la nouvelle LUT
  (440 Hz ≈ 650).
- **Unison sine 3x** : seul le carré/saw/triangle ont l'unison — le sine
  pourrait l'avoir aussi.
