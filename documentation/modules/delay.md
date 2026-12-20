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
| Mix | potard **Mix** (bleu LR, `anAvg[3]`) | part de répétition / feedback |
| Leng | potard **Leng** (jaune LL, `anAvg[4]`) | durée de l'écho, ~10 ms → ~92 ms |
| Sortie | **OUT 0 + OUT 1** | identiques (mono dupliqué) |

> Potard **rose UR** : **non utilisé** en mode Delay (étiquette vide).

## Comportement

### Ligne de retard (buffer circulaire)

- Buffer **4096 échantillons** (8 Ko), centré sur 2048 (0 V).
- Le potard **Leng** fixe la distance entre le point d'écriture et le point de
  lecture : `delayTime = 450 + Leng'·(4095 − 450) >> 12` → **~10 ms à ~92 ms**.
- Le potard **Leng** est sur le canal **LL** (`anAvg[4]`) ; après les
  inversions par canal de l'ADC, les trois potards partagent la même
  direction logicielle (sens horaire = croissant) → la valeur brute est
  utilisée **directement** : **sens horaire = écho plus long**.
  *Bug MT.1.4.x* : un `(4095 − length)` « flip » historique (de l'époque où
  Leng était sur un canal inversé) double-inversait le potard sur le LL —
  « au minimum la length est maximum » au banc. Retiré en MT.1.4.5.
**CV** (`IN 1`) : la durée effectrice = durée du potard + `(CV − 2048)`,
  offset borné à ±1023 (≈ ±23 ms), puis **deadzone ±64 LSB (±0,33 V)** et
  **one-pole fractionnaire alpha = 1/4096 (tau ≈ 92 ms)**. Un jack IN 1 non
  branché flotte (ronflette 50 Hz + dérive lente) ; à ±23 ms/±5 V un hum de
  0,5 V ferait vaciller la durée de ±15 ms → warble audible de l'écho à 50 Hz
  (le one-pole « tau 256 » précédent était en fait un slew-rate de 1 LSB/échantillon
  et suivait le 50 Hz à pleine amplitude). Le deadzone + le lissage lent
  donnent −29 dB à 50 Hz ; un LFO propre sur le time suit encore bien
  (jusqu'à ~10 Hz ; un mouvement manuel se met en place en ~0,3 s).
  **0 V** = valeur du potard, **+5 V** = écho plus long, **−5 V** = écho plus
  court. L'offset est ajouté au potard en **arithmétique signée** puis borné
  0..4095 (la v1 ajoutait le CV en `uint32` : un CV négatif « wrapait » sur
  une valeur énorme et la durée sautait au maximum). La somme potard+CV est
  à son tour **lissée one-pole (tau = 64 échantillons ≈ 1,4 ms)** : le potard
  Leng (moyenne bloc `anAvg`) fait des pas de 1 LSB quelques fois par seconde
  ; sans lissage, le point de lecture saute d'un échantillon et l'écho buzz
  à la fréquence des pas (surtout audible avec un LFO fort sur le time).

### Mix sec/mouillé + feedback (v3 : sec à l'unité, écho croissant)

```
fb    = min(mix, 3500)                   // feedback plafonné à 0.854
wline = clamp(w + (fb × echoFiltre >> 12), ±2047)   // x + fb·echo (303)
wet   = min(mix, 2048)                   // wet plafonné à 0.5
sortie = clamp(w + (wet × echoFiltre >> 12), ±960)  // PLAFOND CHAÎNE 1088..3008
buffer[writeHead] = wline + 2048
```

- **Sec à l'unité** : `sortie = x + wet·echo`. Le signal d'entrée est
  **toujours** présent à son niveau d'origine — le potard Mix n'ajoute que
  des répétitions. (La v1 faisait un mix sec/mouillé convexe : à fond de Mix
  le sec n'était plus qu'à 14,5 % → « le niveau descend énormément ». La v2
  gardait le sec à l'unité mais normalisait le wet par `(1−fb)` : plus on
  montait le Mix, **moins** l'écho discret était audible — « le delay ne
  semble pas bien visible ».)
- **Écho = Mix, croissant** : le 1er écho vaut ≈ `wet` de l'entrée
  (−16 dB à Mix 12,5 % → −6 dB à Mix ≥ 50 %) et la traîne dure plus
  longtemps quand le Mix monte (feedback plus fort) : comportement
  classique 303/606.
- **Feedback plafonné à 0,854** (< 1) : la traîne **décroît toujours**
  (pas d'auto-oscillation).
- **Wet plafonné à 0,5 + sortie au plafond de la chaîne** : la sortie est
  clampée à **±960 LSB (1088..3008, ±5 V)**, comme tous les autres modules —
  **pas** au rail DAC (±2048 = ±10,7 V). Avant, le sec à l'unité + l'écho en
  plus poussait la sortie à **−8,8…+6,4 V** à fond de Mix (mesuré, 2,7× le
  plafond de la chaîne) : l'étage d'entrée du module suivant (conçu ±5 V, et
  le VCA est un atténuateur gain ≤ 1) surchargeait et crushait → la
  « saturation + craquements à fond de mix » entendue au banc. Désormais la
  traîne clippe au niveau de bus standard au lieu de surcharger la chaîne
  (Mix = 0 reste **bit-identique** : une entrée ±5 V occupe déjà tout le
  plafond).
- Note : le delay à feedback est un **peigne résonant** : le niveau d'une
  note soutenue varie avec la longueur (le phase du peigne change) — c'est
  le comportement d'un 303, pas un bug.

### Lowpass dans la boucle (assombri, style « tape »)

Chaque répétition passe par un **filtre un pôle** :

```
lpState += (echo − lpState) × 400 >> 12        // c = 0.098
```

- **−3 dB ≈ 630 Hz** par répétition → le spectre s'assombrit nettement à
  chaque écho (les aigus du peigne de feedback sont tués).
- *Bug MT.1.4.x* : le LP était à **3,6 kHz** (coef 1600) — trop clair, les
  échos gardaient leurs aigus → peigne brillant/ringant = « **métallique** »
  entendu au banc. Passé à ~1,2 kHz (coef 700) en MT.1.4.3 : « beaucoup
  mieux mais encore un peu métallique » → assombri à ~630 Hz (coef 400) en
  MT.1.4.5 : le contenu HF de l'écho chute encore d'environ 25 % (0,126 →
  0,084, sim bit-exact sur la traîne seule), la traîne devient « tape ».
- C'est le second levier anti-« bruyant » : le premier était le feedback
  non plafonné.

## Numérique

```
signal    : 12 bits (2048 = 0 V), buffer centré
coeffs    : point fixe (>> 12)
LP        : one-pole, c = 400/4096 = 0.098  (-3 dB ~ 630 Hz)
feedback  : plafonné 3500/4096 = 0.854
wet       : min(Mix, 2048) = 0.5
```

- **Aucune division, aucun soft-float, aucun `int64`** : les produits
  `fb·echo ≤ 3500·2048` et `wet·echo ≤ 2048·2048` tiennent en int32.
- **Marges** (sim bit-exact, balayage mix × length) :
  - sortie **toujours** dans 1088..3008 (±5 V) sur tout l'espace du Mix,
    quelle que soit l'entrée ±5 V (le clip, s'il y a, est au plafond de la
    chaîne, pas au rail DAC).
  - la **ligne interne** (`wline`) sature à ±2047 (écrasement 303 musical)
    avant la sortie ; c'est elle qui donne le caractère à Mix élevé.
- Init du buffer à **2048** (DC) au démarrage → pas de « ploc » au power-on
  (l'ancienne ligne à zéro jouait une transitoire ~90 ms au démarrage).

## Formule complète (1 échantillon)

```
cvT      = clamp(cv - 2048, −1023, 1023)            // CV durée, borné
cvSm    += lissage one-pole (tau = 256 echantillons)
Leng'    = clamp(length + cvSm, 0, 4095)            // ARITHMETIQUE SIGNEE (CW = plus long)
delayT   = 450 + (Leng' × (4095 − 450)) >> 12       // 10..92 ms
read     = (writeHead − delayT) & 4095
echoC    = buffer[read] − 2048                       // centré signé
lpState += ((echoC − lpState) × 400) >> 12           // lowpass (-3dB ~630 Hz)
echoF    = clamp(lpState, −2048, 2048)
w        = sample − 2048
fb       = min(mix, 3500)                          // feedback ≤ 0.854
wline    = clamp(w + (fb × echoF >> 12), ±2047)    // x + fb·echo (303)
wet      = min(mix, 2048)                          // wet ≤ 0.5
sortie   = clamp(w + (wet × echoF >> 12), ±960)    // x + wet·echo, PLAFOND CHAÎNE
buffer[writeHead] = wline + 2048 ;  writeHead = (writeHead+1) & 4095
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

1. **Le « bruyant » = trois causes** : (a) feedback non plafonné → auto-
   oscillation + clip à Mix plein ; (b) pas de lowpass dans la boucle → échos
   brillants ; (c) **v1 : le wet mix ÉTAIT le feedback** → boucle quasi à
   l'unité, dont le gain en régime permanent dépend de la **phase** de la
   boucle (= longueur de delay × fréquence) : le niveau oscillait de −10 dB à
   0 dB quand on tournait le Leng (« inexploitable » à certaines longueurs),
   et le sec n'était plus qu'à 14,5 % à fond de Mix (« niveau qui descend »).
   La v2 a découplé wet/feedback (sec à l'unité), mais son wet normalisé
   `(1−fb)·2.5` rendait l'écho **invisible** à Mix élevé (« le delay ne
   semble pas bien visible ») : la v3 remet un wet croissant = min(Mix, 0.5)
   et une écriture de ligne `x + fb·echo` (saturation 303 si entrée chaude).

2. **Le potard Leng est sur LL (`anAvg[4]`), non inversé** : la valeur brute
   est utilisée **directement** (sens horaire = plus long). Le `(4095 −
   length)` historique double-inversait le potard sur ce canal (MT.1.4.5 :
   retiré). Si le sens d'un potard semble inversé, vérifier d'abord les
   inversions par canal de `adc.cpp` (ch2/ch3 inversés hardware).

3. **RAM : un seul buffer** : l'ancienne version déclarait `anHistory[4096]`
   comme membre de classe **et** un `static` local identique dans la fonction
   → deux buffers de 8 Ko, dont un jamais utilisé. Consolidé en un seul membre
   (RAM totale 65 % → 40 %).

4. **Mix = feedback ET wet (v3)** : un seul potard contrôle à la fois le
   feedback de la boucle (plafonné 0,854) et le wet (plafonné 0,5). Le
   feedback plafonné garde la boucle stable (décroissance garantie). La
   **sortie** est clampée au **plafond de la chaîne ±960 LSB** (pas au rail
   DAC ±2048) : c'est le vrai garde-fou anti-surcharge de l'étage suivant
   (le wet 0,5 seul ne suffisait pas — sec à l'unité + écho dépassait ±5 V à
   fond de Mix). À Mix élevé et entrée chaude, c'est la **ligne** qui sature
   en premier (écrasement 303, musical) puis la sortie clippe au plafond de
   la chaîne. Pour un feedback indépendant il faudra casser ce couplage
   (voir améliorations).

5. **Longueur max limitée par la RAM** : 4096 échantillons = ~92 ms. Le buffer
   est le plus gros bloc de RAM ; l'étendre coûte 2 Ko par 4096 échantillons.

## Test / mesure

- **Durée** : IN 0 = impulsion / carré court, Leng à 0 puis à 100 % →
  l'interval d'écho doit passer de ~10 ms à ~92 ms.
- **Mix ne casse pas le sec** : à fond de Mix, le signal d'origine doit être
  toujours audible à son niveau (la v1 le ramenait à 14,5 %).
- **Écho visible et croissant** : impulsion / note courte, Mix de 0 à 100 % →
  le 1er écho doit **grossir** régulièrement (la v2 le faisait s'estomper).
- **Décroissance** : impulsion, Mix ~75 % → les échos doivent **s'éteindre**
  (pas de répétition indéfinie).
- **Anti-bruit** : Mix à fond → le delay doit rester **stable** (pas de
  « grésillement » / auto-oscillation), les échos assombri par le LP.
- **Plafond de sortie** : entrée forte (VCO ±5 V) + Mix à fond → la sortie
  doit rester dans **1088..3008 (±5 V)**, jamais au rail DAC (±10,7 V). Le
  module en aval (VCA) ne doit plus « cruncher » (c'était la saturation +
  craquements entendue au banc, corrigée MT.1.4.2).
- **CV négatif** : IN 1 = −5 V → la durée raccourcit (la v1 sautait à la
  durée max, wrap uint32).
- **Power-on** : au démarrage, pas de « ploc » transitoire (buffer init à DC).

## Améliorations à prévoir (suite)

- **Delay plus long** : à 40 % de RAM on a de la marge. Étendre le buffer
  (ex. 6144 → ~138 ms, 8192 → ~184 ms) si on veut du delay long / drum.
- **Feedback indépendant du Mix** : casser le couplage `wetG = min(mix, cap)`
  pour un potard de feedback dédié (nécessite un 4ᵉ potard ou un CV).
- **Ping-pong stéréo** : alternance des échos sur OUT 0 / OUT 1 (nécessite un
  second buffer ou un flag de parité + 2 lueurs de phase).
- **Modulation / tape-echo** : wobble de la durée (chirp) pour un rendu
  « cassette ».
