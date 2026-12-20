# Env — Enveloppe AD(S)R (mode 5)

Générateur d'enveloppe : un gate sur **IN 0** déclenche Attaque →
Décroissance → Sustain (fixe ~50 %) → Release. Transitions **linéaires**,
sortie **0..+5 V** (2048..3008 LSB). Le sustain peut être sauté (sous-mode
ADR, percussions).

- Code DSP : `src/modules/module_env.cpp` / `.h` (classe `module_env`,
  `int_adsr()`)
- Appel audio : `src/main.cpp` (case `modeEnv`, fonction `OnTimer`, 44,4 kHz)
- Couleur du mode : `envColor` `#00ff00` (vert)
- Sous-modes : `ADSR` (`mode_ADSR`) et `ADR` (`mode_ADR`)

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| Gate | **IN 0** (`anRaw[0]`, brut) | trig, seuil 2528 LSB (≈ +2,3 V), debounce 8 échantillons |
| Gain | **IN 1** (`anRaw[1]`, brut) | amplification de la sortie OUT 1 (voir ci-dessous) |
| Attaque | potard **rose UR** (`anAvg[2] << 1`) | 0..8190 échantillons ≈ 0..184 ms |
| Décroissance | potard **jaune LL** (`anAvg[4] << 1`) | 0..8190 échantillons ≈ 0..184 ms |
| Release | potard **bleu LR** (`(uint32)anAvg[3] << 5`) | 0..131040 échantillons ≈ 0..2,95 s |
| Sortie | **OUT 0** = enveloppe, **OUT 1** = enveloppe × CV | mono dupliqué seulement en OUT 0 |

> Les 3 potards sont utilisés en mode Env (`potsName =
> {"Atck","Dcay","Rels"}`).

## DSP

```
niveaux : 0 V = 2048, pic = 3008 (+5 V), sustain = 2528 (≈ +2,3 V)

Attaque      : 2048 -> 3008  linéaire sur pot_a échantillons
Décroissance : 3008 -> 2528  linéaire sur pot_d échantillons
Sustain      : 2528          tant que le gate est haut (ADSR uniquement)
Release      : 2528 -> 2048  linéaire sur pot_r échantillons
```

- **Gate** : front montant au-dessus de 2528 confirmé 8 échantillons
  (~0,18 ms, anti-rebond) → nouvelle enveloppe. Front descendant confirmé →
  passage en release.
- **ADR** : après la décroissance, on passe directement en release
  (`noSustain = 1`), la courbe finit à 0 V.
- **Durées** : comptées en échantillons à 44,4 kHz (pas en ms), donc
  indépendantes de la fréquence d'échantillonnage affichée nulle part :
  le potard à fond vaut 8190 (A/D) ou 131040 (R) échantillons — la release
   est en uint32 (x32) pour aller jusqu'à ~3 s.

### Sortie OUT 1 : enveloppe × CV IN 1

```
OUT1 = 2048 + (env − 2048) × (IN1 − 2048) >> 9
     = 0 V + amplitude_env × IN1 / 2,5 V
```

- IN 1 = 0 V → OUT 1 muet (0 V).
- IN 1 = +2,5 V → 100 % de l'enveloppe.
- IN 1 = +5 V → 200 % (clamped par le DAC à +10 V).
- IN 1 négatif → sortie inversée/négative (clamped à −10 V).

## Repérage écran

- Logo Env en haut (vert), sous-modes « ADSR » / « ADR ».
- **L'oscilloscope est remplacé par la courbe de l'enveloppe**
  (`needScope = 0`) : `draw()` dessine dans la zone du scope
  (cadre y 86..165) la forme A/D/S/R avec ses 4 marqueurs :
  - A : `aColor` (rose), D : `dColor` (jaune), S : `sColor` (gris),
    R : `rColor` (bleu) — même code couleur que les potards.
  - Le tracé est centré s'il tient dans la largeur utile (x 1..235) ;
    sinon il est **réduit uniformément** (largeur + hauteur du sustain)
    pour rester dans le cadre (les cercles de rayon 4 ne doivent jamais
    toucher le bord : `drawCircle()`/`fillCircle()` du driver refusent de
    dessiner un cercle qui déborde de l'écran).
  - Le tracé n'est redessiné que quand un potard bouge (géométrie mise en
    cache `a/d/s/r` + `sh`) ; `reset()` force un redraw à l'entrée du
    mode (le `drawSkel()` de `main.cpp` a effacé l'écran).
- **Carré de trig** en haut à droite (220, 88, 10×10), visible quand
  `gate > 2682` (≈ 3,3 V) : jaune/vert alterné à chaque trigger
  (`xorGate`), placé pour ne jamais toucher le cadre (y ≥ 88).
- Lecture des pots : barres génériques de `main.cpp` (Atck rose, Dcay
  jaune, Rels bleu) + IN 0 / IN 1 (vert).

## Connaissances

1. **Le gate n'est pas symétrique au sustain** : le seuil de déclenchement
   est 2528 (≈ +2,3 V) mais le carré de trig s'allume à 2682 (≈ 3,3 V) —
   deux seuils différents par conception (le trig visualisé correspond à
   un gate « 3V3 » standard).
2. **Sustain fixe à 2528** : pas de potard de sustain (3 potards déjà
   pris par A/D/R). 2528 ≈ +2,3 V, soit ~47 % de la plage 0..+5 V.
3. **Transitions linéaires** : l'ADSR est exponentiel dans la plupart des
   synths ; ici les segments sont des rampes droites. `int_adsr()` le
   signale en commentaire (« could be exponential by altering functions
   below ») — la porte d'entrée pour le changer.
4. **Le CV IN 1 peut amplifier** (jusqu'à 2×) : c'est un multiplicateur,
   pas un atténuateur. Le clamp DAC gère la saturation.
5. **Le VCA est le mode par défaut** (`defaultMain`) : la sortie d'une
   enveloppe branchée sur IN 1 du VCA donne la chaîne classique
   ENV → VCA.

## Test / mesure

- **Déclenchement** : IN 0 = gate 5 V carré ; OUT 0 sur oscillo → montée
  linéaire jusqu'à +5 V, palier ~2,3 V (ADSR) ou retour à 0 V (ADR),
  release à la fin du gate.
- **Durées** : potards à fond → A ≈ 184 ms, D ≈ 184 ms, R ≈ 2,95 s à
  l'oscillo (mesure des rampes). *Note* : la release est en `uint32`
  (pot_r x32) pour dépasser la limite uint16 (~1,48 s) — allongée MT.1.4.3
  car elle était trop courte (max 369 ms avant).
- **CV** : IN 1 = +2,5 V constante → OUT 1 = OUT 0 ; IN 1 = 0 V → OUT 1
  plat à 0 V ; IN 1 = −2,5 V → OUT 1 = −OUT 0 (autour de 0 V).
