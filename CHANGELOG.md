# Changelog

Convention de versionnage :

- `VK.*` — firmware d'origine de Johan von Konow ([vonkonow.com](https://vonkonow.com/wordpress/leet-modular/))
- `MT.X.Y.Z` — versions Matthieu Le Corre (ce repo)

Le numéro est affiché à l'écran de chargement (`FW: X.Y.Z`) avec la version
du hardware (`HW: 1.0` = PCB rev1, `pcb_version 1`).

## MT.1.0.0 — persistance config *(à sortir, en validation carte)*

### Ajout

- **Configuration persistante (flash, layout v2)**
  - Sauvegarde **manuelle** : appui long sur l'encodeur ≥ 5 s → message
    « CONFIG SAVED » (2 s, UI bloquée pendant l'effacement/programmation).
  - Restaurée au boot : mode principal + sous-mode + calibration des 3
    potards (min/max).
  - Page flash 1 Ko @ `0x0801FC00`, 7 mots + checksum (somme tournante) ;
    mode / sous-mode validés au chargement, sinon valeurs par défaut.
  - Pas d'auto-save : la config n'est écrite qu'à la demande.
- **Écran de chargement** : version firmware `FW:` + version hardware `HW:`
  (avant : numéro seul, sans préfixe).

### Modifié

- L'auto-save du mode principal (introduit dans MT.0.1.0) est remplacé par
  la sauvegarde manuelle ci-dessus.

## MT.0.1.0 — base « rework » *(main, `b0fe963`)*

### Nouvelles fonctionnalités

- **LFO** : rework complet — 10 sous-modes (cœur entier), level, FM,
  sync/clock/random.
- **VCO** : rewrite — 12 sous-modes, fix LUT d'octave.
- **Calibration** : rework en classe, écran dédié, calibration des 3
    potards (min/max en RAM, flash prévu → MT.1.0.0), fix A4.
- **VCF** : rewrite en biquad résonant fixed-point, cutoff piloté par CV (IN 1).
- **Delay** : feedback plafonné + LP dans la boucle (moins harsh), Leng
  fonctionnel, time piloté par CV (IN 1).
- **VCA** : lissage anti-click du gain, gain Q14, potards Gain/Offt
  fonctionnels, dither.
- **Noise** : fix clip DAC, CV d'assombrissement (IN 1).
- **Mode principal persisté au boot** (auto-save flash, remplacé par la
  sauvegarde manuelle en MT.1.0.0).

### Améliorations / corrections

- **Affichage** : barres de valeur, VCA Offt → jaune, Env dans le cadre.
- **Build** : reproductible (SDK/toolchain localisés), `platformio.ini`
  nettoyé (env commun + `build_src_filter`).
- **Docs** : user guide FR/EN (PDF avec faceplate rendue), documentation
  par module (`documentation/modules/`).

## VK.0.9.0 — version originale *(tag `VK.0.9.0`, `7ec0bc3`)*

- Firmware d'origine de Johan von Konow (import 2022, dernier commit
  `7ec0bc3` avant tout modification locale) : VCO, VCF, VCA, LFO, Env,
  Delay, Noise + calibration.

## En développement *(branche `modules`, non inclus dans MT.1.0.0)*

- **Phaser** (mode 8, all-pass 8 stades balayé) et **Chorus** (mode 9,
  4 voix stéréo) — Cal repositionné toujours en dernier (mode 10).
- **VCO** : cœur 100 % fixed-point (phase Q16, LUT uint32).
- **VCF** : placement de pôles linéaire (RBJ), lissage CV 1-pôle.
- **Delay v3** : topologie 303/606 (line + feedback, echo LP dans la boucle).
- **DAC** : déclenchement matériel par TIMER6 TRGO (fini le trigger software).
- Affichage : labels IN 0 / IN 1 sémantiques par mode.
- `tools/flash_rack.py` : flash en chaîne d'un rack de cartes en DFU.
