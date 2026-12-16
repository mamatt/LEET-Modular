# Calibration — mise en service (mode 8)

Mode de **mise en service / diagnostic** du module (pas de son musical) :
tensions de référence, contrôles d'entrée (passage triangle / pass-thru),
tonalité de référence (A4 440 Hz), balayages manuels, **calibration des
potards** (re-calage de l'échelle des zones mortes) et **auto-calibration I/O
par carte** (offsets + gains de la page de compensation, sans PC). 17 sous-modes.

- Code DSP : `src/modules/module_cal.cpp` / `.h` (classe `module_cal`)
- Appel audio : `src/main.cpp` (case `modeCalibrate`, 1 seul appel
  `cal.process`, 44,4 kHz)
- Couleur du mode : `calColor` `#ff00ff` (violet, = `main2Color`)
- Sous-modes : `out -10V, out 0V, out 3V3, out 10V, in1 to out1, in2 to out1,
  pass thru, square 440Hz, manual sine, manual CV, pot cal UR, pot cal LR,
  pot cal LL, in rms, in1 short, out0 cal, out1 cal`

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| CV in 0 | **IN 0** (`anRaw[0]`) | comparé à la sortie (in1 to out1, pass thru) |
| CV in 1 | **IN 1** (`anRaw[1]`) | comparé à la sortie (in2 to out1, pass thru) |
| Pot UR | rose (`anAvg[2]`) | balayage fréquence (manual sine) / cible « pot cal UR » |
| Pot LR | bleu (`anAvg[3]`) | forme/niveau du triangle (in→out) / cible « pot cal LR » |
| Pot LL | jaune (`anAvg[4]`) | OUT 0 (manual CV) / cible « pot cal LL » |
| Sortie | **OUT 0 + OUT 1** | tensions de référence / tonalités (mono sauf pass-thru & manual CV) |
| Bouton encodeur | — | **capture min/max** dans les sous-modes « pot cal XX » |

## Comportement

### Tensions de référence (out −10 V / 0 V / +3,3 V / +10 V)

```
code DAC = 3840 × (V + 10) / 20 + 128
  -10 V -> 128      0 V -> 2048      +3,3 V -> 2682      +10 V -> 3968
```
Les deux sorties sont forcées sur la même valeur ; à mesurer au multimètre
(DC). La sortie DAC est un DAC 12 bits 0..4095 ≈ −10..+10 V (20 V / 3840 LSB
autour de 2048 = 0 V).

### Contrôles d'entrée

- **in1 to out1 / in2 to out1** : sortie = triangle ~296 Hz (step durci
  `vco.phaseC = 450`, amplitude pilotée par le pot LR : `anAvg[3] << 4`).
  Brancher **OUT 0 sur IN 0** (resp. IN 1) et comparer les deux tracés au
  scope : ils doivent correspondre (gain 1, pas d'inversion, pas de
  décalage).
- **pass thru** : `DAC0 = ADC0`, `DAC1 = ADC1` — mesure du bruit propre et
  du crosstalk IN→OUT (sortie mono : chaque entrée sort sur sa sortie).

### Tonalité de référence (square 440 Hz)

```
vco.phaseC = 650   // f = step × 44400 / 65536 -> 650 = 440,4 Hz (A4, midi 69)
sortie = vco.square(phaseC, 50 %)
```
- **Fix du rework** : l'ancienne valeur `1299` donnait ~882 Hz (un octave au-
  dessus du label « 440 Hz ») ; la constante est recalée sur la formule
  `f = step × 44400 / 65536`. À vérifier au fréquence-mètre.

### Balayages manuels

- **manual sine** : le pot UR balaye la fréquence en échelle **log LUT**
  (`vco.ad2phase((potUR >> 1) + 1472)`), 1472..3520 ≈ −3 V..+6 V de note →
  balayage de ~65 Hz à ~17 kHz.
- **manual CV** : `OUT 0 = pot LL`, `OUT 1 = pot LR` (0..4095 ≈ −10..+10 V)
  — régler une tension DC de test sans générateur externe.

### Calibration des potards (pot cal UR / LR / LL)

Les potards ont des **zones mortes mécaniques** (butées != 0/4095, course
utile raccourcie) — l'échelle 0..100 % est donc faussée sans re-calage.
Trois sous-modes, un par pot :

```
bouton (encodeur) :
  1er appui -> capture min   (pot en butée basse)
  2e appui  -> capture max   (pot en butée haute)
  3e appui  -> relance la séquence
```

- La capture se fait sur la valeur **brute post inversion hardware, pré
  rescale** (`adc::anPotRaw[3]`) — jamais sur la valeur déjà rescalée
  (pas de double échelle).
- Le rescale est appliqué **dans `adc::updateAVG`** (canal 2..4), donc
  **tous les modes** voient le pot re-calé :
  ```
  v' = (v − min) × 4095 / (max − min)        // borné 0..4095
  ```
  Identité quand non calibré (min 0 / max 4095) ou dégenerate (span < 128).
- **Garde-fous** : capture `max ≤ min + 128` → rejet, retour à l'échelle
  d'origine (identité) ; le bouton est **détourné** dans ces sous-modes
  (pas de bascule Main/Sub du menu).
- **Écran dédié** (`cal.drawCal`) : le scope est **désactivé** dans ces
  sous-modes et la zone scope (y 86..165, effacée à chaque frame) est
  reprise par un affichage de calibration, couleur du pot :
  ```
  UR - set min            (état : set min / set max / OK)
  raw  2048  out  1543    (valeur brute courante + valeur rescalée)
  [====|========]         (barre 0..4095 : plage min..max en couleur,
                           marqueur blanc = position courante)
  min  0123  max  4095    (valeurs capturées)
  push at low detent      (instruction : low / high / restart)
  ```

#### Persistance (MT.1.0.0)

L'état `module_cal::potCal` (min/max × 3 pots) est **persisté en flash**
avec le reste de la configuration (mode + sous-mode) : sauvegarde manuelle
par appui long ≥ 5 s sur l'encodeur, restauration au boot
(voir « Configuration persistante (flash) » dans le README des docs).
Seul le `state` (étape de capture) n'est **pas** persisté : l'UI de
calibration repart toujours à « set min ». Layout flash v2
(`lib/config.h`) : 7 mots, 2 mots de plus que v1 (potcal min/max packés 2 ×
uint16 par mot), `CFG_VERSION = 2`, checksum étendu aux 6 mots.

### Auto-calibration I/O par carte (in1 short / out0 cal / out1 cal)

Écrit la **page de compensation par carte** (`calpage`, flash `0x0801F800`)
**directement depuis le firmware de production** — plus besoin du firmware de
test `usbaudio` ni du PC pour calibrer une carte. Trois sous-modes guidés,
toutes les mesures sont **brutes** (la compo entrée est forcée off pendant ces
sous-modes, `scActive`, pour qu'une carte déjà calibrée ne se biaise pas elle-même) :

| Sous-mode | Câblage | Mesure (fenêtres 1 s, IN1 raw) |
|-----------|---------|-------------------------------|
| **in1 short** | short tip↔ring sur IN 1 | DC de IN 1 → `in1Off` (offset d'entrée) |
| **out0 cal** | câble **OUT 0 → IN 1** | fenêtre 0 V (offset) puis +1 V (gain) → `out1Off`, `out1Gain` (DAC1) |
| **out1 cal** | câble **OUT 1 → IN 1** | idem → `out0Off`, `out0Gain` (DAC0) |

> **Mapping matériel (vérifié C2, 16/12)** : le jack faceplate **« OUT 0 »**
> (7) est câblé au **DAC1** du firmware, et **« OUT 1 »** (8) au **DAC0**.
> Les sous-modes suivent le libellé faceplate (ce que voit l'utilisateur) ;
> le DAC piloté et le slot de page sont l'inverse de l'index. Les entrées
> ne sont pas affectées (IN 0/IN 1 faceplate = in0/in1 firmware).

**Déroulé** (l'écran affiche les instructions de câblage de l'étape en cours,
MT.1.3.2) :
1. `in1 short` : écran `unplug any cable` / `short IN1 (tip-ring)` → fenêtre
   1 s → `IN offset ±X mV`, `in1Ok`.
2. `out0 cal` : écran `cable OUT0 -> IN1` / `remove IN1 short first` →
   fenêtre 0 V (1 s) puis +1 V (1 s) → offset + gain round-trip. `out0Ok`.
3. `out1 cal` : idem avec `cable OUT1 -> IN1` (déplacer seulement l'extrémité
   OUT du câble). Quand les **trois** sont capturés, l'écran affiche
   `push: WRITE page`.
4. **Push** sur `out1 cal` → le main loop fait le write flash (fade audio off,
   erase + program, read-back, fade on) et affiche `COMP SAVED (OK)`.

**Avertissement live** : pendant la fenêtre +1 V, si après 0,5 s le niveau ne
s'est pas déplacé d'~1 V par rapport à la moyenne 0 V (câble sur le mauvais
jack, short pas retiré, câble HS), l'écran affiche `no +1V: check cable!`
immédiatement — sans attendre la fin de la paire de 2 s.

**Calculs :**
- Offset OUT : `outXOff = w(0V) − in1Off` (le DC lu à 0 V inclut l'offset de
  IN 1, qu'on retire). La page stocke `−outXOff`.
- Gain OUT : le DAC passe de 0 V (2048) à +1 V (2240, 192 LSB). `delta =
  w(+1V) − w(0V) = gain_round_trip × 192`. La page stocke
  `gain_q14 = 16384 × 192 / delta` (= 1/gain mesuré, même convention que la
  commande `W` de usbaudio).
- **IN 0 = copie de IN 1** (IN 0 = PA0 = USB D+, pin compromis, non mesuré).
- Gain d'entrée = 1,0 (16384) : seul l'offset d'entrée est corrigé, le gain
  round-trip est absorbé par la correction OUT (convention de la campagne).

**Garde-fous :**
- `delta < 128` (~0,66 V) → pas de câble / sortie morte : **auto-retry** de la
  paire de fenêtres, écran `no signal - check cable`.
- Gain borné à 32767 (int16).
- Le bouton encodeur est **détourné** dans ces sous-modes : pendant une
  fenêtre, push = **relancer la fenêtre** (facultatif — la fenêtre qui échoue
  se relance toute seule, `no signal`/`no +1V`), l'écran l'indique
  (« window (push: retry) »). Le **seul push obligatoire** est
  `push: WRITE page`, affiché quand les 3 mesures sont capturées.
- L'écriture flash est **séquentielle** dans le main loop (pas dans l'ISR) :
  fade off → `calp.save()` (erase + 7 mots + read-back) → fade on, même
  séquence que la sauvegarde config.

> **Note** : ce self-cal remplace le flux usbaudio pour la calibration courante
> (offsets + gains). Le firmware de test `usbaudio` reste utile pour la
> caractérisation fine (THD/SNR/planéité) et le contre-check indépendant.

## Numérique

- Tout en 16/32 bits entiers ; le seul float du mode reste le cœur VCO
  (triangles/carrés/sinus de test via les primitives `vco.*` partagées,
  inchangées).
- Le rescale pot est 1 mul 1 div par pot **toutes les 256 échantillons**
  (~173 Hz) dans `adc::updateAVG`, pas dans le chemin audio chaud — coût
  négligeable.
- La division est entière (pas de soft-float) ; `span` est borné ≥ 128 par
  le garde-fou, donc pas de division par un petit nombre pathologique.

## Repérage écran

- Logo Calibration en haut, couleur `#ff00ff`.
- Ligne sous-menu : nom du sous-mode (17 entrées).
- Étiquettes des pots : vides (le mode lit les pots directement).
- Oscilloscope : dépend du sous-mode (sortie de référence, triangle,
  pass-thru). **Désactivé** dans les sous-modes « pot cal XX », « in rms » et
  « in1 short / out0 cal / out1 cal » : la zone scope est reprise par l'écran
  de calibration dédié (cf. Comportement).

## Connaissances

1. **Le bouton encodeur change de rôle** dans les sous-modes « pot cal XX »
   : il capture au lieu de basculer Main/Sub (`main.cpp`, handler `'S'`
   dans `OnTimer`). En dehors, comportement normal.
2. **La calibration agit sur `anAvg[2..4]` pour TOUS les modes** — calibrer
   le pot UR (Note du VCO / Rate du LFO) re-cale aussi son sens d'accord
   fin. La dead-zone logicielle du VCO (`module_vco::deadzone`, ~12 % bas du
   pot Note) s'applique **par-dessus** le rescale : c'est intentionnel
   (marge de sécurité autour du 0 V de note), mais elle reste après
   calibration.
3. **`anPotRaw[3]`** (adc.h) : moyenne post inversion hardware, **pré
   rescale** — c'est LA source de vérité pour la capture et pour l'écran
   de calibration (barre + `raw`). Ne pas la confondre avec `anAvg[2..4]` (post rescale).
4. **Les tensions de référence ne sont pas "parfaites"** : elles supposent
   ±10 V exacts à 128/3968 ; la mesure réelle dépend du régulateur et de
   la charge (le module n'est pas un étalonné). C'est une vérification de
   plausibilité, pas une étalonnage certifié.
 5. **Le self-cal mesure en RAW** (`scActive` force la compo entrée off dans
    l'ISR, `main.cpp`), même sur une carte qui a déjà une page valide : sinon
    l'offset déjà appliqué se réinjecterait dans la mesure. L'écriture de la
    page passe par le main loop (fade + `calp.save()`), jamais l'ISR (l'erase
    flash stalle le CPU des dizaines de ms).
 6. **La page du self-cal est identique** à celle que la commande `W` de
    `usbaudio` écrit (mêmes 7 mots, même checksum) : les deux voies sont
    interchangeables, et un `R` usbaudio permet de lire/contrôler la page
    écrite par le self-cal.
 7. **Anti-scintillement (MT.1.3.1)** : les écrans `in rms` / self-cal sont
    dessinés à chaque tour de boucle écran. L'ancienne version effaçait toute
    la zone 240×100 et redessinait toutes les lignes à chaque passage
    (scintillement). Maintenant : la zone est effacée **une fois** par
    (re)entrée (`scInvalidate`, au changement de sous-mode), et chaque ligne
    n'est réécrite que si son texte ou sa couleur a changé (`scRow`, cache
    par ligne). Les lignes sont padées à largeur fixe : chaque réécriture
    couvre la même bande (le fond de cellule est écrit par `putChar`), donc
    pas de queue fantôme et pas de clear par ligne. Conséquence : chaque état
    doit toucher les 5 lignes ("" = ligne vide), sinon une ligne inutilisée
    resterait affichée.

## Test / mesure

- **Références** : multimètre DC sur OUT 0/1 ≈ −10 / 0 / +3,3 / +10 V
  (tolérance du rack).
- **in→out** : OUT 0 → IN 0, scope = deux triangles superposés identiques.
- **pass thru** : gén 5 V sine sur IN 0 → sortie = même sine (bruit < ±10 LSB
  à l'œil, crosstalk IN 0→OUT 1 quasi nul).
- **square 440 Hz** : fréquence-mètre ≈ 440 Hz (±1 %).
- **pot cal** :
  - non calibré : pot UR à fond = 4095 (si butée = 4095) — sinon valeur
    brute ≠ 0/4095, c'est le signe de la zone morte.
  - capture min/max → dans le VCO, pot UR au minimum = note la plus basse
    atteinte, au maximum = +1 octave plus haut que l'échelle brute (l'échelle
    0..100 % est entière).
   - en « pot cal UR » : la barre montre la plage capturée en couleur et le
     marqueur blanc suit le pot ; une fois calibré, `out` colle à 0/4095 aux
     butées alors que `raw` reste la valeur brute.
- **self-cal** (une carte neuve ; l'alim rack est la condition d'usage) :
   1. `in1 short` : short IN 1 → `IN offset ±X mV` (attendu ~0 sur une carte
      saine, quelques dizaines de mV max).
   2. `out0 cal` : câble OUT 0 → IN 1 → gain ~0,87–0,90 (1,13–1,16 après
      correction), offset OUT de quelques mV.
   3. `out1 cal` : câble OUT 1 → IN 1 → idem → `push: WRITE page`.
   4. Push → `COMP SAVED (OK)`. Contrôle : `in rms` avec le short IN 1 → la
      ligne **DC « on »** doit être ~0 mV (la compo centre IN 1 sur 0 V).
   - Pas de câble OUT → IN 1 : la fenêtre refuse (`no signal - check cable`)
     et se relance automatiquement.
