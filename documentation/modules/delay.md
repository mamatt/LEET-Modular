# Delay — écho / répétition (mode 6)

Répéteur (delay line) sur le signal audio **IN 0** : une copie du signal est
réinjectée à intervalle régulier et en décroissance. Contrôle de la durée
(potard **Leng**) et du mix sec/mouillé (potard **Mix**). Implémenté en
**point fixe** (100 % entier, pas de division), ligne circulaire 4096
échantillons centrée sur 2048.

- Code DSP : `src/modules/module_delay.cpp` / `.h` (classe `module_delay`)
- Appel audio : `src/main.cpp` (case `modeDelay`, fonction `OnTimer`, 44,4 kHz)
- Couleur du mode : `delayColor` `#ff0ae2` (magenta)
- Sous-modes : aucun (1 seul, `mode_Delay`)

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| Audio | **IN 0** (`anRaw[0]`, brut) | signal à répéter, 0 V = 2048 |
| CV durée | **IN 1** (`anRaw[1]`, brut) | module la durée : 0 V = valeur du potard, ±5 V = ±~23 ms |
| Mix | potard **Mix** (jaune LL, `anAvg[4]`) | part de répétition / feedback |
| Leng | potard **Leng** (bleu LR, `anAvg[3]`) | durée de l'écho, ~10 ms → ~92 ms |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

> Potard **rose UR** : **non utilisé** en mode Delay (étiquette vide).

## Comportement

### Ligne de retard (buffer circulaire)

- Buffer **4096 échantillons** (8 Ko), centré sur 2048 (0 V).
- Le potard **Leng** fixe la distance entre le point d'écriture et le point de
  lecture : `delayTime = 450 + Leng'·(4095 − 450) >> 12` → **~10 ms à ~92 ms**.
- Le canal du potard Leng est **inversé en hardware** (`adc::updateAVG`, ch3) ;
  le code applique `(4095 − length)` pour que **sens horaire = écho plus long**,
  cohérent avec le potard Mix.
- **CV** (`IN 1`) : la durée effectrice = durée du potard + `(CV − 2048)`,
  offset borné à ±1023 (≈ ±23 ms). **0 V** = valeur du potard, **+5 V** =
  écho plus long, **−5 V** = écho plus court. L'offset est ajouté au potard
  avant la conversion en échantillons, borné pour garder `delayTime < 4096`
  (laise du buffer).

### Mix sec/mouillé + feedback (le « bruyant » corrigé)

```
wetG = min(mix, 3500)          // feedback plafonné à 0.854
dryG = 4095 - wetG
sortie = (echoFiltre × wetG + sample × dryG) >> 12
```

- **Feedback plafonné à 0,854** (< 1) : les répétitions **décroissent toujours**.
  L'ancienne version posait `feedback = mix` (jusqu'à 1,0) → à Mix plein le
  delay s'**auto-oscillait** et clippait à pleine échelle (c'est ce qui faisait
  « bruyant »). Le plafonnement élimine l'oscillation soutenue.
- Le cœur est une **combinaison convexe** (poids qui somment à 1) → la sortie
  est bornée 0..4095 **par construction** : aucun clip, aucun débordement,
  pas de `int64` ni de division dans le chemin audio.

### Lowpass dans la boucle (chaud, pas agressif)

Chaque répétition passe par un **filtre un pôle** :

```
lpState += (echo − lpState) × 1600 >> 12       // c = 0.391
```

- **−3 dB ≈ 3,6 kHz** par répétition → le spectre s'assombrit à chaque écho
  (plus de brillance aigüe, pas de « tchat-tchat » métallique).
- C'est le second levier anti-« bruyant » : le premier était le feedback
  non plafonné.

## Numérique

```
signal    : 12 bits (2048 = 0 V), buffer centré
coeffs    : point fixe (>> 12)
LP        : one-pole, c = 1600/4096 = 0.391
feedback  : plafonné 3500/4095 = 0.854
```

- **Aucune division, aucun soft-float** (assemblage `mul`/`mulh` uniquement).
- Budget CPU : ~54 instructions → ~2 % du budget ISR.
- **Marges** (sim bit-exact, balayage mix × length, carré 440 Hz pleine échelle) :
  max `|sortie − 2048|` = 2012 < 2048 → **aucun clip**.
- Init du buffer à **2048** (DC) au démarrage → pas de « ploc » au power-on
  (l'ancienne ligne à zéro jouait une transitoire ~90 ms au démarrage).

## Formule complète (1 échantillon)

```
Leng'    = 4095 - length                            // compensation inversion
delayT   = 450 + (Leng' × (4095 - 450)) >> 12       // 10..92 ms
read     = (writeHead - delayT) & 4095
echoC    = buffer[read] - 2048                       // centré signé
lpState += ((echoC - lpState) × 1600) >> 12          // lowpass
echoF    = clamp(lpState + 2048, 0, 4095)
wetG     = min(mix, 3500)
dryG     = 4095 - wetG
sortie   = (echoF × wetG + sample × dryG) >> 12
buffer[writeHead] = sortie ;  writeHead = (writeHead+1) & 4095
```

## Repérage écran

- Logo Delay en haut, couleur `#ff0ae2`.
- Ligne sous-menu : « Delay » (unique).
- Étiquettes des pots (bas d'écran) :
  - rose (UR) : (vide, non utilisé)
  - jaune (LL) : `Mix`
  - bleu (LR) : `Leng`
- Oscilloscope : canal 0 = IN 0, canal 1 = sortie delay (×2).

## Connaissances

1. **Le « bruyant » = deux causes** : (a) feedback non plafonné → auto-
   oscillation + clip à Mix plein ; (b) pas de lowpass dans la boucle → échos
   brillants. Les deux sont corrigés (plafond 0.854 + LP ~3,6 kHz). Le cœur
   convexe garantit qu'on ne clippe plus.

2. **Le potard Leng est le canal ch3 (inversé hardware)** : le code compense
   avec `(4095 − length)`. Si le sens du Leng semble inversé sur un PCB,
   c'est là qu'il faut regarder (pas dans le DSP).

3. **RAM : un seul buffer** : l'ancienne version déclarait `anHistory[4096]`
   comme membre de classe **et** un `static` local identique dans la fonction
   → deux buffers de 8 Ko, dont un jamais utilisé. Consolidé en un seul membre
   (RAM totale 65 % → 40 %).

4. **Mix = feedback ET mix** : un seul potard contrôle à la fois la part de
   répétition et le feedback (classique « echo + feedback coupled »). Pour un
   feedback indépendant il faudra casser ce couplage (voir améliorations).

5. **Longueur max limitée par la RAM** : 4096 échantillons = ~92 ms. Le buffer
   est le plus gros bloc de RAM ; l'étendre coûte 2 Ko par 4096 échantillons.

## Test / mesure

- **Durée** : IN 0 = impulsion / carré court, Leng à 0 puis à 100 % →
  l'interval d'écho doit passer de ~10 ms à ~92 ms.
- **Décroissance** : impulsion, Mix ~75 % → les échos doivent **s'éteindre**
  (pas de répétition indéfinie).
- **Anti-bruit** : Mix à fond → le delay doit rester **stable** (pas de
  « grésillement » / auto-oscillation), les échos assombri par le LP.
- **Power-on** : au démarrage, pas de « ploc » transitoire (buffer init à DC).

## Améliorations à prévoir (suite)

- **Delay plus long** : à 40 % de RAM on a de la marge. Étendre le buffer
  (ex. 6144 → ~138 ms, 8192 → ~184 ms) si on veut du delay long / drum.
- **Feedback indépendant du Mix** : casser le couplage `wetG = min(mix, cap)`
  pour un potard de feedback dédié (nécessite un 4ᵉ potard ou un CV).
- **Ping-pong stéréo** : alternance des échos sur OUT 0 / OUT 1 (nécessite un
  second buffer ou un flag de parité + 2 lueurs de phase).
- **CV sur duration** : piloter la durée par une entrée CV (ping / time-stretch
  sur gate).
- **Modulation / tape-echo** : wobble de la durée (chirp) pour un rendu
  « cassette ».
