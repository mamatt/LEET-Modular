# Documentation des modules — LEET-Modular

Documente le comportement de chaque mode du firmware générique
(`firmware/generic`), vu par l'utilisateur (pannel + CV) et par le code.

Le firmware est versionné dans `firmware/generic` ; les références de code
pointent vers la branche `rework`.

## Panneau frontal

Disposition (source : `hardware/pcb/3D-print/front-integrated2.stl`) :

```
┌────────────────────────────────────┐
│            Écran TFT 240×240       │
├────────────────────────────────────┤
│  (encodeur)              [● rose]  │   ← ligne 1 : encodeur à gauche,
│                                    │     potard rose à droite (UR)
│      [● jaune]          [● bleu]   │   ← ligne 2 : potard jaune (LL)
│                                    │     et potard bleu (LR)
│  (IN 0)      (IN 1)                │   ← 2 jacks d'entrée
│  (OUT 0)     (OUT 1)               │   ← 2 jacks de sortie (tout en bas)
└────────────────────────────────────┘
```

## Couleurs des potards

Les couleurs des potards physiques sont reprises dans l'affichage de l'écran
(`res/colors.h`) pour relier visuellement chaque pot à son étiquette :

| Potard | Position | Couleur | Couleur écran | Canal ADC | Variable |
|--------|----------|---------|---------------|-----------|----------|
| 1 | haut-droit (UR) | rose | `potUpperRightColor` `#ff3399` | ch6 (PA6) | `anAvg[2]` |
| 2 | bas-gauche (LL) | jaune | `potLowerLeftColor` `#ffcc33` | ch8 (PB0) | `anAvg[4]` |
| 3 | bas-droit (LR) | bleu | `potLowerRightColor` `#0099ff` | ch7 (PA7) | `anAvg[3]` |

Chaque module affiche ses 3 étiquettes de pots sous le logo :
`potsName[0]` = rose (UR), `potsName[1]` = jaune (LL), `potsName[2]` = bleu (LR).

⚠️ Attention : une étiquette sur l'écran ne garantit pas que le pot correspondant
est câblé au paramètre affiché — se référer à la doc de chaque module pour le
routage réel (cf. « Connaissances » dans `vca.md`).

## Entrées / sorties

| Connecteur | Signal | Pin | Canal | Variable |
|------------|--------|-----|-------|----------|
| IN 0 | CV/audi entrée 0 | PA0 | ADC ch0 | `anRaw[0]` |
| IN 1 | CV/audi entrée 1 | PA3 | ADC ch3 | `anRaw[1]` |
| OUT 0 | CV/audi sortie 0 | PA4 | DAC0 | — |
| OUT 1 | CV/audi sortie 1 | PA5 | DAC1 | — |

Électronique d'entrée/sortie : ±10 V, 0 V au milieu. Conversion 12 bits :

| Tension | Valeur ADC/DAC |
|---------|----------------|
| −10 V | 128 |
| 0 V | 2048 |
| +3,3 V | 2682 |
| +5 V | 3008 |
| +10 V | 3968 |

(192 LSB / volt ; valeurs de référence issues du mode Calibration, cf. `main.cpp`.)

⚠️ Les 2 DAC sont **inversés** par un op-amp externe : le firmware écrit
`4095 − valeur` (`drivers/dac.cpp`). Ne pas « corriger » cette inversion
logiciellement sans toucher au hardware.

## Encodeur

- **Rotation** : précédent / suivant (mode principal ou sous-mode, selon la
  sélection).
- **Appui (clic)** : bascule sélection **Main / Sub** (le petit mot à gauche
  du sous-menu indique « Main » ou « Sub »). Déclenché au **relâchement** du
  bouton.
- **Appui long (≥ 5 s)** : sauvegarde manuelle de la configuration (voir
  « Configuration persistante »). Une barre de progression (4 px sous le
  bandeau du sous-menu) apparaît après 1 s de maintien et se remplit sur les
  4 s suivantes ; à 100 % la séquence de sauvegarde démarre. La zone morte de
  1 s évite que les clics de navigation n'affichent la barre.

## Modes principaux

`modeVCO`..`modeCalibrate` (`res/modes.h`) :

> **Cal en tête** : c'est le mode à faire **en premier** à la mise en service
> (calibration des potards), même s'il est **toujours dernier** dans le menu.

| Logo | ID | Mode | Doc |
|------|----|------|-----|
| ![](../firmware/tools/in-cal.png) | 10 | Calibrate — mise en service (tensions de référence, tonalités, calibration potards) — **toujours dernier** dans le menu (setup) | [modules/calibration.md](modules/calibration.md) |
| ![](../firmware/tools/in-vco.png) | 1 | VCO — oscillateur (sin/carré/saw/triangle, AM/FM/pw/morph/3x) | [modules/vco.md](modules/vco.md) |
| ![](../firmware/tools/in-vca.png) | 2 | VCA — atténuateur piloté en tension | [modules/vca.md](modules/vca.md) |
| ![](../firmware/tools/in-vcf.png) | 3 | VCF — filtre résonant (2/4 pôles) | [modules/vcf.md](modules/vcf.md) |
| ![](../firmware/tools/in-lfo.png) | 4 | LFO — basses fréquences (10 sous-modes : sine/square/saw/triangle FM, duty, morph, 3x, sync, clock, random) | [modules/lfo.md](modules/lfo.md) |
| ![](../firmware/tools/in-env.png) | 5 | Env — enveloppe AD(S)R (gate + A/D/R linéaires, sustain fixe, OUT 1 = env × CV) | [modules/env.md](modules/env.md) |
| ![](../firmware/tools/in-dly.png) | 6 | Delay — écho / répétition | [modules/delay.md](modules/delay.md) |
| ![](../firmware/tools/in-phs.png) | 7 | Phaser — all-pass balayé (4 stades biquad, notch mobile, sweep LFO interne) | [modules/phaser.md](modules/phaser.md) |
| ![](../firmware/tools/in-ch.png) | 8 | Chorus — 4 voix stéréo sur DDL partagée (LFO sinus, L/R antiphase) | [modules/chorus.md](modules/chorus.md) |
| ![](../firmware/tools/in-rnd.png) | 9 | Noise — générateur de bruit blanc (gate + assombrissement CV) | [modules/noise.md](modules/noise.md) |

## Configuration persistante (flash)

Le module mémorise sa configuration (mode + sous-mode + calibration des 3
potards) dans la **dernière page flash** (`lib/config.h`, layout v2).

### Contenu persisté

| Donnée | Source | Note |
|--------|--------|------|
| Mode principal | `Menu.mainMode` | validé au boot (sinon défaut) |
| Sous-mode | `Menu.subMode` | borné au max du mode (sinon 0) |
| Cal. potards min/max (×3) | `module_cal::potCal` | `state` **pas** persistée (reprise à 0 = « take min ») |

### Sauvegarde : **manuelle** (pas d'auto-save)

- **Déclencheur** : appui long sur l'encodeur ≥ 5 s (`encoder.cpp`,
  `LONG_PRESS_SAMPLES`). L'ISR audio drape `saveRequested`, c'est la **boucle
  écran** qui exécute la séquence (jamais l'ISR).
- **Séquence** (`main.cpp`) :
  1. `uiLocked` : encodeur masqué + écran figé.
  2. Fond de l'audio vers 0 V (`DACS.fadeTargetQ15 = 0`, ~6 ms) — **indispensable** : l'effacement de page bloque le CPU sur les accès flash (dizaines de ms, pas de fetch de code).
  3. `config::save()` : `fmc_unlock` → `fmc_page_erase` → `fmc_word_program` × 7 → `fmc_lock`.
  4. Fond de l'audio vers unity.
  5. Message « CONFIG SAVED » 2 s (bande noire + texte), UI réenclenchée.
  6. Redessin complet (`drawSkel` + `drawPotsName` + `drawSubmode`) : la
     bande du message recouvrait le cadre scope (tracé une seule fois par
     `drawSkel`), un simple effacement à la noire l'aurait laissé cassé.
- **Feedback** : barre de progression 4 px sous le bandeau sous-menu, zone
  morte 1 s (les clics ne l'affichent pas), remplie sur les 4 s restantes.

### Restauration au boot

`config::load()` (début de `main()`) : lit les 7 mots, vérifie **magic +
version + checksum** (somme tournante). Si invalide (page jamais écrite, ou
coupure de courant en pleine effacement → page à `0xFF`) : valeurs par
defaut. Sinon : `mainMode` borné à `modeVCO..maxMode`, `subMode` borné au
max du mode, `potCal.min/max` copiés, `potCal.state` remis à 0.

> Le checksum est calculé sur les 6 mots précédents (magic compris). Une
> coupure en plein `fmc_word_program` laisse un mot corrompu → checksum en
> défaut → valeurs par défaut. La page n'est jamais partiellement lisible.

### Page flash (layout v2, 7 mots)

Adresse `0x0801FC00`, **dernière page 1 Ko** du flash 128 Ko (taille de page
`0x400`, pas 512 B). Le layout v1 (4 mots, mode seul, auto-save) est rejeté
par le check de version.

## Arborescence du code (rappel)

```
firmware/generic/src/
├── main.cpp          # init hardware, OnTimer() (audio 44,4 kHz), boucle écran
├── drivers/          # adc, dac, display, encoder, spi, SysTick, timer
├── lib/              # menu, scope, config (flash)
├── modules/          # module_vco, module_vca, module_vcf, ... (1 classe / bloc)
└── res/              # modes.h, colors.h, images.h, font.h, frequency.cpp
```

Chaque module expose : `subMenuText[]` (libellés des sous-modes),
`potsName[3]` (étiquettes des pots), un logo `<name>Image[]` et une couleur
`<name>Color`, câblés dans `main.cpp` à l'entrée de chaque mode.
