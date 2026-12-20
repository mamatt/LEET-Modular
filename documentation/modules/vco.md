# VCO — oscillateur (mode 1)

Oscillateur principal du module : la hauteur suit le **CV note** de l'entrée
**IN 0** (1 V/oct), réglée par les pots **Note** (fin) et **Octv** (+8 octaves),
et **IN 1 module** la sortie selon le sous-mode (AM, FM, duty, morph, détune,
fold). 12 sous-modes = 4 formes de base (sinus, carré, saw, triangle) ×
{AM, FM} + les variantes propres (pw, morph, unisson 3x, wavefold).

- Code DSP : `src/modules/module_vco.cpp` / `.h` (classe `module_vco`)
- Appel audio : `src/main.cpp` (case `modeVCO`, 1 seul appel `vco.process`,
  44,4 kHz)
- LUT de fréquence : `src/res/frequency.cpp` (`freq[2113]`, uint32_t Q16),
  **générée** par `firmware/tools/generateLUT.py` (régénérer, ne pas éditer)
- Couleur du mode : `vcoColor` `#0E11C7` (bleu foncé)
- Sous-modes : `sine, sine fm, square, square fm, square pw, square 3x,
  saw, saw fm, saw 3x, triangle, tri morph, saw fold`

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
| sine fm / square fm / saw fm | **FM interne** : index du modulateur (0 V = aucun, +5 V = max) |
| square pw | duty cycle, **0 V = 50 %**, ±5 V = 0..100 % |
| tri morph | forme, **unipolaire** : triangle (0 V) → saw (+5 V) |
| square 3x / saw 3x | largeur de détune de l'unisson 3 oscillateurs (0 V = aucun, +5 V ≈ ±25 cents) |
| saw fold | wavefold, 0 V = scie plain, +5 V = ×8 |

## Comportement

### Cœur d'oscillation (fixed-point, commun aux 12 sous-modes)

```
step = getPhase(cv, octave, fine)          // LUT log, Q16, 1 période = 2^32
phase += step ; wrap 32 bits
sortie = forme(phase >> 16)                // 1088..3008 (±4,7 V)
```

- **Accumulateurs de phase entiers Q16** (32 bits, 1 période = 2³²). Le
  `step` provient de la **LUT logarithmique** `freq[2113]` (CV −3 V..+8 V)
  → 1 V/octave exact, quelle que soit la forme. L'accumulateur float a été
  remplacé : il tournait en soft-float (pas de FPU) et son arrondi
  non uniforme ajoutait un jitter de phase écoutable en bruit large bande
  dans la bande passe du VCF. L'accumulation entière est exacte : pour un
  CV donné, la sortie est bit-propre.
- **sinus** : table Q15 de 256 échantillons (partagée avec le LFO,
  `sintab.inc`) + interpolation linéaire 8 bits, en remplacement du
  polynôme float A&S.
- `getPhase` : `sum = cv + p_octave − 384 + p_note`, **borné 0..65535** avant
  la LUT (l'ancien wrap implicite `int → uint16_t` envoyait le CV très bas sur
  le clamp **haute** fréquence au lieu du clamp bas — corrigé).
- `phaseTrig` = front montant de la phase (détection 32768) : utilisé par
  l'oscilloscope (trig) et par les modes LFO/Env/Cal.
- **Le niveau est toujours 1088..3008 par construction** : l'AM est une
  combinaison convexe, la FM n'échelle que le step (index × sin → step ×0.06
  à ×1.94), les 3x font une moyenne de 3 oscillateurs de poids égaux (l'ancien
  `triangle3x` pondérait l'osc central 2× à cause d'une précédence `>>` —
  corrigé), et le fold rebondit la scie dans ±960.

### Les formes

- **square** : comparateur `phase > pw` ; `pw = 32768` = 50 %. Mode pw :
  `pw = 32768 + (IN1 − 2048) × Levl × 17 >> 11` → **0 V = 50 %**, ±5 V =
  0..100 %, borné à 1..65534 (jamais de DC). L'ancien mapping `IN1 × Levl >> 8`
  mettait tout le duty sur le CV et Levl = 0 = carré constant à −4,7 V.
- **saw / reverse-saw / triangle** : rampe `morphRamp(phase, shape)` :
  `shape = 0` → reverse-saw, `32768` → triangle, `65535` → saw. Le mode
  **tri morph** (v2, MT.1.4.5) envoie `shape = 32768 + (IN1' × 16)`,
  **unipolaire** : `IN1' = clamp(IN1 − 2048, 0, 2047)` → **0 V = triangle,
  +5 V = saw**. Levl = **niveau de sortie** (comme les modes AM), pas la
  plage du morph. *Bug MT.1.4.x* : le morph v1 était **bipolaire**
  (0 V = triangle, −5 V = reverse-saw) et la plage était échelle par Levl —
  avec un CV Eurorack standard **0→+5 V** seule la moitié triangle→saw était
  accessible, et un Levl modéré éteignait le CV (« le CV ne change rien » au
  banc). Le reverse-saw est une scie en contre-phase (même timbre), rien
  n'est perdu. Jack IN 1 non branché = flotte ~0 V = triangle propre
  (deadzone ±0,33 V).
- **3x (unison)** : 3 accumulateurs `phase1/2/3` centrés sur `step` avec
  `±d`, où **`d = step × dist >> 16`** et `dist = max(0, (IN1 − 2048) × Levl >> 12)`.
  Le détune est donc **proportionnel au step** : ≈ **±25 cents, indépendant
  de la fréquence**, 0 V = aucun détune. L'ancien `d = dist × 65536` absolu
  atteignait ±330 cents à 440 Hz et faisait **tourner les oscillateurs externes
  en sens inverse** sur les notes graves — corrigé (`d < step` toujours).
  `square 3x` : 3 carrés ±320 autour de 2048. `saw 3x` : moyenne de 3 rampes.
- **saw fold (wavefold)** : la scie centrée Q10 est multipliée par `k`
  (1 = scie plain, 8 = fold dense type ST-606) puis **rebondie** entre
  ±A (réflexion entre les bornes, forme fermée sans boucle — même principe
  que la primitive `fold()` legacy du LFO). `k = 1 + (IN1 − 2048) × Levl × 8 >> 22`
  (0 V → k = 1). Plus `k` est grand, plus le spectre est dense et agressif.

### AM / FM (uniformes sur les formes)

```
AM :  g = (IN1 × Levl) >> 12              // Q12, 0..4095
      sortie = 2048 + (w × g) >> 12       // w = forme − 2048  →  1088..3008

FM :  phaseFM += step                     // modulateur 1:1 interne
      index = max(0, (IN1 − 2048) × Levl >> 10)   // 0..~3840
      modA  = index × sin(phaseFM) >> 15
      step' = step × (4096 + modA) >> 12  // step ×0.06 à ×1.94
```

- La FM est **interne** : un modulateur sinus 1:1 (portant) propre
  (`phaseFM`, table `sintab.inc`). IN 1 règle l'**index** (0 V = aucun,
  +5 V = max) : le timbre balaye de la cloche/orgue (index bas, quelques
  harmoniques) au métal/claquement (index haut, harmoniques denses, la
  fréquence instantanée court de 0.06× à 1.94× du porté). Levl scale
  l'index. C'est le comportement « DX7 » musical.
- L'ancienne « FM » échelle le step par le CV (`step × (1 + m/4096)`,
  ±100 %) : à −5 V l'oscillateur s'arrêtait (pas d'index, pas de timbre) —
  c'était un wobble de hauteur (doppler), pas une FM de timbre.

### LUT de fréquence (fix d'octave)

`generateLUT.py` calculait `xStep = 2 × periodLength × f / FS`, mais la
période réelle de l'oscillateur vaut 65 536 unités (pas 2×65 536) → **le VCO
sonnait une octave au-dessus de la note encodée**. Le facteur 2 a été retiré
et la LUT régénérée (0 V ≈ 65 Hz). Conséquences :

- Le VCO entier a **descendu d'une octave** par rapport à l'avant.
- L'affichage `Freq : XXHz` (line 1 de l'écran) suit la période : aujourd'hui
  `phaseC × 44400 >> 32` (1 période = 2³²), avant `phaseC × 44400 / (2×65536)`
  compensée pour l'ancien facteur 2 de la LUT.
- **Les modes qui partagent le cœur VCO sont affectés** : LFO (le rate est
  `getPhase/128` — la plage a été re-définie lors du rework du LFO, cf.
  `modules/lfo.md`) et Calibration (la constante « square 440 Hz » est
  passée de `1299` à `650` pour la nouvelle LUT, cf. `modules/calibration.md`).

## Repérage écran

- Logo VCO en haut, couleur `#0E11C7`.
- Ligne sous-menu : le nom du sous-mode (12 entrées).
- Étiquettes des pots (bas d'écran) : rose UR = `Note`, jaune LL = `Octv`,
  bleu LR = `Levl`.
- Oscilloscope : canal 0 (vert) = IN 1 (le CV de modulation), canal 1 (violet)
  = sortie oscillateur ×2, trigger = `phaseTrig`.
- Line 1 (bas) : `Freq : XXHz` (fréquence du step courant — seule en mode VCO).

## Numérique

- Le cœur est **fixed-point** (accumulateurs Q16/32 bits, sine par table
  int16 + interpolation, LUT `uint32_t` Q16). Plus de float dans le chemin
  audio. Coût ISR divisé par ~5-10 par rapport à l'ancienne version float,
  et sortie bit-propre (pas de drift float).
- Borne int32 AM : `w ≤ 960`, `g ≤ 4095` → produit ≤ 4 M, OK.
- FM : `index ≤ 3840`, `modA = index × sin >> 15` → `|modA| ≤ 3840`,
  `step' = step × (4096 ± 3840) >> 12` ∈ `step × 0.062..1.938` — le porté
  ne s'arrête jamais (sauf CV note à la limite basse de la LUT).
- `phase1..3` et `phaseFM` ne sont jamais réinitialisés entre sous-modes :
  le premier échantillon d'un unison / d'une FM peut être un peu « froid »,
  inaudible.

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
5. **Le wavefold n'utilise pas la primitive `fold()`** : `sawFold` est une
   forme fermée (réflexion en Q10, pas de boucle `do/while`) — la legacy
   `fold()` reste au LFO, signature inchangée.

## Test / mesure

- **1 V/oct** : IN 0 de −3 V à +3 V → la fréquence doit doubler à chaque
  volt (le `Freq :` de l'écran permet de le lire).
- **FM** : IN 1 = 0 V (ou −5 V) → forme plain, aucun effet ; +5 V (Levl max)
  → timbre métallique dense (la `Freq :` affichée ne change pas — c'est le
  step moyen, le timbre change).
- **pw** : IN 1 de −5 V à +5 V → le front du carré glisse de 0 à 100 %
  (symétrique à 50 % à 0 V, jamais de DC).
- **tri morph** : IN 1 = 0 V → triangle ; **+5 V → saw** (unipolaire : un CV
  0→+5 V standard couvre tout le morph). Levl = niveau de sortie.
- **3x** : IN 1 = 0 V → unisson collant ; +5 V → battement ~±25 cents
  (chorus), même largeur sur toute la plage de notes (pas d'osc inverse
  aux graves).
- **saw fold** : IN 1 = 0 V → scie plain ; +5 V → scie dense/agressive
  (spectre riche, ST-606).
- **Clamp bas** : CV très négatif + Octv à fond → fréquence mini stable
  (avant le fix : saut à la fréquence max).

## Améliorations à prévoir (suite)

- **Unison sine 3x** : seul le carré/saw ont l'unison — le sine et le
  triangle pourraient l'avoir aussi (le triangle est couvert par le morph
  mais pas par l'unison).
