# Réglage des trimpots — page de procédure

**Cette procédure est LE réglage principal du module** : les 8 trimpots
(offset + gain par sortie, offset + atténuation par entrée) rendent les
niveaux réels conformes à ±10 V / 192 LSB-V. Aucune compensation logicielle
par carte — le firmware ne corrige plus rien (retirée en **MT.1.4.0**), il
fournit juste les références et l'écran pour suivre le réglage.

> Procédure adaptée de la page officielle de Johan von Konow
> (<https://vonkonow.com/leet-modular/>, section *Tuning*), alignée sur les
> sous-modes réels du firmware MT.1.4.x.

## Ce qu'il faut

| Outil | Rôle |
|-------|------|
| Multimètre (DC) | régler les **sorties** (0 V / +10 V / −10 V) |
| Câbles patch | sortie → entrée (réglage des entrées) |
| Alim Eurorack ±12 V | la carte se règle **dans le rack** (le régulateur compte) |
| Oxyde / tournevis pour trimpots multi-tours | les 8 trimpots sont en fond de course |

Rappels :

- Le module est à **température ambiante** pour le réglage (les trimpots
  dérivent un peu avec la température).
- **Toujours finir par l'atténuation d'entrée** avant de lui envoyer un gros
  signal : une entrée non atténuée peut dépasser la plage de l'ADC
  (−12…+12 V sans diodes de clamp) et le griller.
- **Attention au mapping des sorties** (vérifié C2, 16/12) : le jack
  faceplate **« OUT 0 »** (jack 7) est câblé au **DAC1**, le jack
  **« OUT 1 »** (jack 8) au **DAC0**. Les sous-modes de référence pilotent
  **les deux** sorties à la fois, donc ce mapping ne change rien à la
  procédure de sorties — mais si un seul jack est faux, c'est lui le fautif.

## Étape 1 — Réglage des sorties (4 trimpots)

À faire **sortie par sortie**, l'autre peut rester branchée sur le multimètre
ou non. Chaque sortie a **2 trimpots** : **offset** et **gain**.

1. Câble patch sur la sortie à régler, **multimètre DC** sur l'autre extrémité.
2. Mode **Calibrate** (encodeur), sous-mode **`out 0V`** — les deux sorties
   sont forcées à 0 V (2048 LSB).
3. Tourner le trimpot **offset** de cette sortie jusqu'à **0,00 V** au
   multimètre.
4. Sous-mode **`out 10V`** (3968 LSB) → tourner le trimpot **gain** jusqu'à
   **+10,00 V**.
5. Sous-mode **`out -10V`** (128 LSB) → noter la lecture. Elle ne sera pas
   exactement −10 V. Si elle lit par exemple **−8 V** :
   - remettre l'**offset** au milieu : cible = (10 + 8) / 2 = **−9 V** ;
   - retoucher le **gain** (sous `out 10V` ou `out -10V`) jusqu'à −10 V.
6. Repasser sous `out 10V` et **itérer** gain/offset tant que les deux
   extrêmes ne sont pas bons (et 0 V toujours bon).
7. Répéter pour la **seconde sortie**.

Lecture de contrôle rapide : `in rms` (short tip↔ring sur IN 1) après
réglage → la ligne **IN1 DC** doit être **≤ ±30 mV** (0 V exact = trimpots
parfaits ; c'est la DC du short, donc le vrai 0 V de la carte).

## Étape 2 — Réglage des entrées (4 trimpots)

À faire **entrée par entrée** (IN 0 puis IN 1). Chaque entrée a **2
trimpots** : **offset** et **atténuation**. L'écran de l'oscilloscope est le
référentiel : deux triangles, il faut qu'ils se superposent parfaitement.

1. Sous-mode **`in1 to out1`** (pour IN 0) : l'écran montre **deux triangles**
   (~306 Hz) — la sortie (les deux OUT à l'identique) et IN 0. Amplitude
   pilotée par le **potard bleu (LR)**.
2. Câble patch **OUT 0 → IN 0**.
3. Tourner le trimpot **offset** d'IN 0 jusqu'à ce que le **milieu** des deux
   triangles se superpose (même ligne de repos).
4. Tourner le trimpot **atténuation** d'IN 0 jusqu'à ce que la **hauteur**
   des deux triangles se superpose.
5. L'offset est **affecté par l'atténuation** : **itérer** les deux trimpots
   jusqu'à ce qu'un triangle **recouvre complètement** l'autre sur toute la
   course.
6. Sous-mode **`in2 to out1`** (pour IN 1) : même opération, câble
   **OUT 0 → IN 1**.

Vérification finale d'entrée :

- `in rms` **sans câble** : les deux lignes **rms** doivent être **< 20 mV**
  (bruit propre, carte au calme) et les **DC** ≤ ±30 mV.
- `pass thru` : câble OUT 0 → IN 0, les deux tracés doivent être identiques
  (gain 1, pas d'inversion, pas de décalage résiduel).

## Réglage « après fuite » — le VCA

Le **seuil de déclenchement** du VCA (potard **jaune LL, « Sens »**)
compense une fuite résiduelle : si le VCA laisse passer un peu de signal
avec le CV à 0 V, c'est qu'un résidu de CV (jamais un 0 V parfait) ouvre le
VCA d'un peu — monter légèrement **Sens** (au-dessus du centre) repousse le
point de déclenchement au-dessus de ce résidu : le VCA reste fermé à 0 V et
s'ouvre normalement au-delà.

- Centre (50 %) = nominal : 0 V = fermé, +5 V = gain max.
- Plage : ±255 LSB ≈ ±1,3 V (en dessous du centre : le VCA ouvre plus tôt,
  pour compenser un offset de CV négatif).
- Contrôle : `in rms` avec le CV à 0 V donne la DC résiduelle ; le seuil
  doit être **juste au-dessus** de cette DC.
- **Genou doux** (rampe de 240 LSB ≈ 1,25 V au-dessus du seuil) : le gain
  max à +5 V est conservé et la queue de release n'est pas tranchée —
  c'est pourquoi le seuil doit être *juste* au-dessus du résidu : plus il
  dépasse, plus la fin de la release est écrêtée.

## Sous-modes du mode Calibrate (rappel)

| Sous-mode | Rôle |
|-----------|------|
| `out -10V` / `out 0V` / `out 3V3` / `out 10V` | références DC sur **les deux** sorties (multimètre) |
| `in1 to out1` | triangle sortie + IN 0 : réglage offset/atténuation **IN 0** (câble OUT 0 → IN 0) |
| `in2 to out1` | triangle sortie + IN 1 : réglage offset/atténuation **IN 1** (câble OUT 0 → IN 1) |
| `pass thru` | DAC = ADC : vérification finale (bruit, crosstalk, superposition) |
| `square 440Hz` | tonalité de référence (fréquence-mètre ≈ 440 Hz) |
| `manual sine` | balayage fréquence (pot rose UR, échelle log LUT) |
| `manual CV` | OUT 0 = pot jaune, OUT 1 = pot bleu : tension DC de test sans générateur |
| `in rms` | **RMS + DC de IN 0 / IN 1** sur fenêtre 1 s — le contrôle après réglage |

Notes code :

- Code du mode : `src/modules/module_cal.cpp` / `.h` ; appel audio dans
  `src/main.cpp` (case `modeCalibrate`, 44,4 kHz).
- Références DAC : `code = 3840 × (V + 10) / 20 + 128` → 128 / 2048 / 2682 /
  3968 pour −10 / 0 / +3,3 / +10 V. 192 LSB = 1 V, 2048 = 0 V, sortie en
  amplification inverseuse (le firmware fait `4095 − code`).
- `in rms` : la zone scope (y 80..179) est reprise par un écran dédié
  (anti-scintillement : la zone n'est effacée qu'une fois par entrée, chaque
  ligne est réécrite seulement quand elle change).

## Historique

- **MT.1.4.0** : suppression de toute la compensation logicielle par carte
  (self-cal I/O, page `calpage` dans generic, calibration des potards) et de
  l'offset DC du VCA (remplacé par **Sens**, sensibilité CV). Le réglage
  trimpots est la seule référence. Le firmware de test `usbaudio` garde sa
  copie de la page comp (`0x0801F800`) pour la caractérisation fine.
- **MT.1.3.x** : self-cal intégré (page de comp écrite depuis le firmware de
  production) — abandonné, voir `documentation/diagnostic_bruit_C1_2026-12-13.md`.
