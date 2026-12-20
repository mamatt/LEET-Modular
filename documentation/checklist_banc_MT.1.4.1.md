# Check-list banc — MT.1.4.1 (carte de test, avant flash de flotte)

> Objectif : valider **tout ce qui n'a jamais été testé au banc** (5 commits)
> sur **une seule carte** (la carte de test, actuellement en MT.1.4.0 /
> `88ec237`), pour que la flotte soit flashée **une seule fois** au HEAD final.
>
> Rappels : 2048 LSB = 0 V, 192 LSB/V, 0 dBFS = 1920 LSB = 10 V crête.
> Sortie des modules de la chaîne : bornée 1088..3008 (±5 V).
> Mapping OUT (vérifié C2) : jack faceplate « OUT 0 » (jack 7) = DAC1,
> « OUT 1 » (jack 8) = DAC0.
>
> Cocher `[x]` au fil. Un point KO → arrêt, remontée, correction, re-flash
> de la carte de test, re-validation depuis ce point.

## 0bis. Re-flash MT.1.4.2 (carte #7) — 3 fixes à re-valider

La carte #7 (testée en MT.1.4.1 : chorus + VCF OK) est re-flashée en
**MT.1.4.2** pour 3 fixes diagnostiqués au banc :

- [ ] Boot : l'écran affiche **`FW: MT.1.4.2`**
- [ ] **Delay** : entrée forte (VCO ±5 V) + **Mix à fond** → plus de
  saturation / craquements en aval (la sortie est bornée à ±5 V, pas à
  ±10,7 V). Le « ring »/la traîne restent, mais le module suivant (VCA) ne
  « crunch » plus.
- [ ] **Phaser** : Mix ~50–75 %, Rate milieu, Dpth à fond → le « whoosh » du
  notch est **nettement audible** (avant : mix convexe = aucun notch à fond
  de Mix, « effet imperceptible »). Plus le Mix monte, plus le notch est
  profond.
- [ ] **VCA** : gain bas (mais > 0) → plus de plancher de bruit de dither
  (gain = 0 = silence exact). Le repisse signalé venait de la carte #2
  bugguée, pas du firmware.

## 0ter. Re-flash MT.1.4.3 (carte #7) — cohérence des potards niveau/mix

Après validation de MT.1.4.2, re-flash en **MT.1.4.3** : le potard « Mix »/
niveau du Delay et du Noise est déplacé sur **LR** (bleu), comme tous les
autres modules. Aucun changement DSP, juste la position du potard.

- [ ] Boot : l'écran affiche **`FW: MT.1.4.3`**
- [ ] **Delay** : le potard **Mix** (LR bleu) = mix sec/mouillé, le potard
  **Leng** (LL jaune) = durée → les deux tournent dans le sens attendu
  (horaire = plus de mix / écho plus long).
- [ ] **Noise** : le potard **Levl** (LR bleu) = niveau → horaire = plus fort.
- [ ] Cross-check cohérence : sur Chorus, Phaser, VCO, LFO, VCA, Noise, Delay
  → le potard « niveau/mix » est bien le **même potard physique (LR bleu)**.
- [ ] **VCF** : un **CV manuel** sur IN 1 → le cutoff balaye **nettement**
  (±5 V = ±4 octaves). Avant MT.1.4.3 le CV ne déplaçait que ±0,25 octave
  (« peu d'influence »).
- [ ] **Env** : la release (potard Rels) est nettement plus longue
  (max ~3 s au lieu de 369 ms avant).
- [ ] **Phaser (rework biquad)** : Mix ~50–75 %, Rate milieu, Dpth à fond →
  le « whoosh » du notch est **nettement audible dans le médium** (avant :
  notch à 1,7–9,5 kHz, « presque pas perceptible »). Avec un **sinus ~1 kHz**
  sur IN 0, l'oscillo doit montrer un **creux d'amplitude périodique** quand
  le notch passe.
- [ ] **Delay (dé-métallisé)** : la traîne est **plus sombre/chaude** (échos
  assombris à ~1,2 kHz) → moins de « métallique »/ringant que sur MT.1.4.2.
  Le « ring »/la traîne restent, mais les aigus du peigne sont tués.

## 0quater. Re-flash MT.1.4.4 (phaser 8 stades) — whoosh plus prononcé

- [ ] Boot : l'écran affiche **`FW: MT.1.4.4`**
- [ ] **Phaser (8 stades)** : le whoosh est **plus prononcé** qu'en MT.1.4.3
  (7 notches au lieu de 3, peigne plus dense) — même médium, même whoosh
  visible à l'oscillo sur un sinus ~1 kHz.

## 0quinquies. Re-flash MT.1.4.5 — VCO tri morph, Delay Leng, Delay sombre

- [ ] Boot : l'écran affiche **`FW: MT.1.4.5`**
- [ ] **VCO tri morph** : CV **0→+5 V** sur IN 1 → le morph **complet**
  triangle → saw (le CV standard couvre toute la plage, avant : moitié de
  plage). Levl (bleu) = **niveau de sortie** (avant : plage du morph).
  IN 1 non branché = triangle propre (pas de morph flottant).
- [ ] **Delay Leng** : le potard **jaune (LL)** tourne dans le sens attendu —
  **horaire = écho plus long** (avant : inversé, « au minimum la length est
  maximum »). Le CV sur IN 1 garde son sens (+5 V = plus long).
- [ ] **Delay (plus sombre)** : la traîne est **encore plus sombre/chaude**
  qu'en MT.1.4.3 (échos assombris à ~630 Hz au lieu de ~1,2 kHz) — le «
  métallique » restant devrait être parti, style « tape ».
- [ ] **LFO tri morph** : CV **0→+5 V** sur IN 1 → morph **complet**
  triangle → saw (comme le VCO tri morph).
- [ ] **LFO 3x** : CV **0→+5 V** sur IN 1 → 0 V = **unison** (atteignable),
  +5 V = battement max (avant : 0 V = mi-largeur, unison inaccessible).
- [x] **Delay Leng** : validé banc #6 (20/12) — « le length c'est bien dans
  les bons sens ».

## 0sexies. Re-flash MT.1.4.6 — Phaser v3 (whoosh prononcé + Rate efficace)

- [x] Boot : l'écran affiche **`FW: MT.1.4.6`**
- [x] **Phaser (whoosh)** : validé banc #6 (20/12) — « le whoosh est bien
  audible ». Le notch balaie le médium, bien plus prononcé qu'en MT.1.4.5.
- [x] **Phaser Rate** : validé banc #6 (20/12) — « cette fois le phaser
  c'est bon ». Le potard Rate pilote la vitesse du sweep (0..~8 Hz).
  *(Bug corrigé : erreur d'échelle 65 536× sur la phase du sweep — le sweep
  tournait une fois toutes les 22 à 226 h.)*
- [x] **Phaser stabilité** : pas de grésillement (joué à Dpth + Mix élevés).
- [x] **Ordre des modes** : Noise (rnd) déplacé juste avant Cal →
  `… Delay, Phaser, Chorus, Noise, Cal` (on ne tombe plus dessus en naviguant).
- Note : le **souffle** du phaser (plus fort quand le Mix monte) est le ×2 de
  la somme sec+mouillé — attendu, pas un bug (un vrai phaser fait pareil).
- Note : le **Rate chorus** semble mort si IN 1 n'est pas branché (le LFO ne
  module que la width, pilotée par le CV IN 1) — comportement attendu.

## 0. Flash de la carte de test

- [ ] Carte en DFU (USB + bouton), `pio run -t upload` depuis `firmware/generic/`
- [ ] Boot : l'écran d'accueil affiche **`FW: MT.1.4.1`** (et `HW: 1.0`)
  - si `MT.1.4.0` → le flash n'a pas pris, recommencer le DFU
- [ ] Boot normal, menu navigable, pas de gel écran

## 1. Bruit — Chorus / Delay / Phaser (priorité, `c349c69`)

C'est le fix bruit principal. Méthode : signal 1 kHz ~1 V sur IN 0, **IN 1
débranché** (jack flottant = le cas qui faisait du bruit), écouter + scope.

### Chorus
- [ ] **IN 1 débranché** : chorus stable, **pas de warble** lent (déviation de
  largeur qui oscille). Avant : warble audible (bandes latérales -12 dB,
  c'est le « bcp de bruit » signalé). Après : -31,8 dB.
- [ ] **LFO sur IN 1** (mode LFO → IN 1 du chorus) : la modulation de largeur
  **fonctionne toujours** (pas de régression du lissage)
- [ ] Shimmer **plus large et plus riche** que l'ancien : les 4 voix étaient
  en fait en phase 0 (bug ¼ de cycle) → l'ancien son était une seule copie
  décalée. Le nouveau doit sonner visiblement plus « chorale ».

### Delay
- [ ] **IN 1 débranché** : la traînée (tails) **ne warble pas** (le temps de
  délai ne « flotte » plus). Avant : -4,3 dB de bandes latérales.
- [ ] CV/LFO sur IN 1 : le temps de délai reste modulable.

### Phaser
- [ ] **IN 1 débranché** : pas de variation lente de profondeur (depth
  stable).
- [ ] CV/LFO sur IN 1 : modulation conservée.

### Mesure (optionnel mais recommandé)
- [ ] `capture_noise.py` (venv `.venv-audio`) : silence, IN 1 shorté
  tip↔ring → fond de bruit dans la plage « sain » **4–15 mV rms**
  (cf. `documentation/diagnostic_bruit_C1_2026-12-13.md`)

## 2. VCO (`d6683c1`)

À l'oreille + scope. Signal VCO seul sur OUT, IN 1 piloté à 0 V puis ±5 V.

### FM (IN 1 = index) — sous-modes *_fm seulement
- [ ] IN 1 = **0 V** (Levl n'importe quoi) : son **identique** à la forme
  de base (sine/square/saw), aucune FM. C'est le cas « pas de modulation ».
- [ ] IN 1 = +5 V, Levl max : FM max (index ~3840, ×~1,9 le step) → timbre
  métallique/métal, pas une modulation de volume
- [ ] IN 1 négatif : index nul → retour à la forme de base
- [ ] Pas de drift de fréquence, pas d'instabilité (modulateur 1:1 en phase)
- [ ] **Ne pas tester la FM sur les sous-modes non-_fm** (sine/square/saw/
  triangle simples) : là IN 1 = **AM** (0..100 %), pas de FM. Ce n'est pas
  un bug, c'est le design (12 sous-modes, la FM est un sous-mode dédié).

### PWM (IN 1 = largeur, sous-mode square pw) — Levl max
- [ ] IN 1 = **0 V** : carré **50 %** (vérifiable scope : demi-période)
- [ ] IN 1 = +5 V : ~100 % (quasi plein, jamais 100 % absolu → pas de DC)
- [ ] IN 1 = −5 V : ~0 % (quasi vide, jamais 0 % absolu)
- [ ] Levl = 0 : retour au 50 % fixe (l'échelle ±100 % est fermée)

### 3x unison (musical) — sous-modes square 3x / saw 3x
- [ ] IN 1 = **0 V** : les 3 oscillateurs **à l'unisson** (pas de dérive),
  son net
- [ ] IN 1 = +5 V, Levl max : accord épais **±25 cents**, **toujours devant**
  le fondamental (jamais un oscillateur extérieur qui « recule » — c'était le
  bug : l'ancien détune absolu faisait tourner les oscillateurs en reverse à
  basse fréquence)
- [ ] Même caractère à **65 Hz et à 440 Hz** (le détune est en cents,
  fraction du step → indépendant de la fréquence)
- [ ] IN 1 négatif : retour à l'unison (dist = 0)

### Saw fold (remplace le tri 3x)
- [ ] Menu : 12 entrées, « saw 3x » (fold) **à la place** de « tri 3x »
- [ ] IN 1 = 0 V : scie normale (fold ×1)
- [ ] IN 1 = +5 V : fold ×8 → scie très dense, timbre sombre/rich

### Menu
- [ ] 12 sous-modes, navigation OK, logos/couleurs corrects

## 3. VCF (`06932a0`)

Chaîne : VCO fort (±5 V) → VCF. Scope sur OUT.

### Saturation (le point que tu avais entendu)
- [ ] **Reso max, cutoff sur le signal** (le VCO passe bien) : le « ring »
  est présent mais la sortie **ne clippe plus au rail DAC**
  - scope : sortie bornée **1088..3008**, jamais à 0/4095
  - avant : sortie plate à 0/4095 (±10,7 V), surcharge de l'étage suivant
- [ ] **Reso faible** : niveau **inchangé** vs avant (cas sans boost
  bit-identique — comparer à l'oreille avec l'ancienne carte de test si dispo)
- [ ] Module en aval (VCA) : ne « crunch » plus (l'entrée VCA est conçue ±5 V)

### Potard Wobl (nouveau, rose UR)
- [ ] **Wobl = 0** : **aucun wobble**, cutoff parfaitement stable
  (scope : pas d'ondulation de la coupure)
- [ ] **Wobl = 100 %** : wobble max = comportement d'avant (±0,56 octave à
  2,5 Hz à fond de Reso) — « le trop prononcé » que tu avais signalé
- [ ] **Wobl = 50 %** : wobble environ moitié
- [ ] Étiquette « Wobl » affichée sur le potard rose à l'écran
- [ ] Wobl 0 + Reso élevé : le ring reste (seul le wobble est coupé)

### Sous-modes
- [ ] 2 pôles et 4 pôles moog : le ring est propre, pas d'auto-oscillation
  (Reso max = ring stable)
- [ ] test : passage brut OK

## 4. VCA (`88ec237` + `5ca5fdc`)

### Sens = seuil de déclenchement CV (genou doux)
- [ ] CV IN 1 = **0 V** : VCA **fermé** (pas de fuite de signal — c'était le
  bruit de fuite signalé)
- [ ] CV = +5 V : VCA **ouvert à fond**
- [ ] **Genou doux** : la montée autour de 0 V est progressive, pas de coupure
  dure de la fin de release (écouter la release d'un Env → VCA : la queue est
  complète, pas « coupée »)
- [ ] Potard Sens tourne : le seuil de déclenchement se déplace (±~1,3 V)

### Gain / anti-click
- [ ] Gain (potard) : 0 = silencieux, 100 % = unit gain
- [ ] Pas de click sur un gate d'Env (le gain est lissé τ=256)

## 5. Scope (`37246a5`)

- [ ] Canal 0 (entrée) tracé **vert** (correspond à la couleur d'entrée)
- [ ] Canal 1 (sortie) : couleur inchangée
- [ ] Affichage correct sur les 2 canaux

## 6. Régression générale

- [ ] **Tous les modes** passent sans gel écran (VCO/VCF/VCA/LFO/Env/Delay/
  Noise/Cal)
- [ ] **LFO** : tous les sous-modes (sine/square/saw/tri/fm/duty/morph/3x/
  sync/clock/random) OK
- [ ] **Cal** : 11 sous-modes, écran anti-scintillement OK (MT.1.3.1)
- [ ] **in rms** (mode Cal) : valeur cohérente, pas de régression
- [ ] Boot/reboot propres, pas de freeze
- [ ] Encodeur + pots + push : tous réactifs

## 7. Décision

- [ ] **Tout OK** → passer au flash de la flotte (§8)
- [ ] **Point KO** → documenter, corriger sur `main`, re-bumper la version
  (MT.1.4.2), re-flasher **la carte de test seulement**, re-valider depuis ce point

## 8. Flash de la flotte (une seule fois, après validation complète)

Pour chaque carte **C1..C6**, dans l'ordre :

1. [ ] DFU, `pio run -t upload` (MT.1.4.1)
2. [ ] Boot : **`FW: MT.1.4.1`** à l'écran
3. [ ] `in rms` → plage « sain » 4–15 mV rms (sinon : carte en état dégradé,
   noter)
4. [ ] **Réglage trimpots** selon `documentation/modules/calibration.md`
   (les trimpots sont la référence unique — la stack de compo logicielle est
   supprimée, les pages comp existantes sont **ignorées**, pas besoin de les
   effacer)
5. [ ] Vérification finale : sorties 0 V / 5 V, `in rms`, bruit
6. [ ] **Rapport PDF** par carte (réf carte dans le nom de fichier), captures
   dans `firmware/tools/reports/`

> C5 : toujours soupçonnée défectueuse — re-tester **après** le réglage
> trimpots (cf. journal).
