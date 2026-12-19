# Chorus — 4 voix stéréo sur DDL partagée (mode 9)

Effet d'épaississement **stéréo** sur le signal audio **IN 0** : **4 voix**
détunées, chacune étant une lecture décalée d'une **seule** ligne de delay
partagée, balayée par un LFO sinus interne. Les LFO gauche/droite tournent en
**opposition de phase** (chorus stéréo type Juno-106) : la largeur gonfle et
se referme au rythme du LFO, l'image bouge entre les deux haut-parleurs.
Implémenté en **point fixe** (100 % entier, pas de division, pas de
soft-float), dans l'esprit des modules Phaser et Delay.

- Code DSP : `src/modules/module_chorus.cpp` / `.h` (classe `module_chorus`)
- Appel audio : `src/main.cpp` (case `modeChorus`, fonction `OnTimer`, 44,4 kHz)
- Couleur du mode : `chorusColor` `#009999` (bleu canard)
- Sous-modes : aucun (1 seul, `mode_Chorus`)
- Logo : `in-ch.png` (4 sinusoïdes parallèles + « CH » Verdana Bold Italic)

> **Ordre des modes** : le Chorus est le mode **9** ; **Cal reste le dernier
> (mode 10)** car c'est un mode de setup (`res/modes.h`).

## Connexions

| Signal | Source | Rôle |
|--------|--------|------|
| Audio | **IN 0** (`anRaw[0]`, brut) | signal à choruser, 0 V = 2048 |
| CV width | **IN 1** (`anRaw[1]`, brut) | profondeur de modulation : 0 V = aucun, +5 V = ±~5 ms |
| Rate | potard **Rate** (rose UR, `anAvg[2]`) | vitesse du LFO, 0 → ~6 Hz |
| Time | potard **Time** (jaune LL, `anAvg[4]`) | délai de base, ~5 → ~30 ms |
| Mix | potard **Mix** (bleu LR, `anAvg[3]`) | sec / mouillé (0 = bypass) |
| Sortie | **OUT 0 = L, OUT 1 = R** | **stéréo** (L et R différents si width > 0) |

## Comportement

### DDL partagée (le point clé du design)

Les 4 voix d'un chorus sont 4 copies du signal avec des délais légèrement
différents. Comme les 4 lignes reçoivent **le même** signal d'entrée, une
**seule** ligne circulaire de **2048 échantillons** (4 Ko) suffit : les 4 voix
sont simplement **4 offsets de lecture** dans le même buffer.

```
              ┌────────────── buf[2048] (histoire de IN 0) ──────────────┐
IN 0 ──write──▶ wr                                                        │
              │  read wr−(base+s0) ──▶ voix 0                              │
              │  read wr−(base+s1) ──▶ voix 1     (s0..s3 = LFO à ¼ de tour│
              │  read wr−(base+s2) ──▶ voix 2      d'écart)                │
              │  read wr−(base+s3) ──▶ voix 3                              │
              └────────────────────────────────────────────────────────────┘
```

- Buffer pré-rempli à **DC (2048)** dans le constructeur → pas de dip au
  power-on.
- Offset max = base max (1332) + width max (222) = **1554 < 2048** ✓.

### LFO sinus + 4 voix

- Phase **Q16** (`ph`, wrap 2³²), pas `rate × 141` → **0..~6 Hz**.
- Les 4 voix échantillonnent le sinus **à ¼ de tour d'écart**
  (`ph + i×2³⁰` — la phase wrap à 2³², donc ¼ de tour = 2³⁰) : elles
  dérivent l'une par rapport à l'autre (le shimmer).
- Le sinus vient de la **table Q15 à 256 entrées** (`sintab.inc`) partagée
  avec le module LFO, interpolation linéaire 8 bits.

### Stéréo (LFO antiphase)

- **Gauche** : offsets `base + s_i` · **Droit** : offsets `base − s_i`.
- Le chorus droit est donc le chorus gauche avec le LFO **décalé de demi-tour**
  (classic Juno) : quand les voix L sont retardées, les voix R sont en avance,
  et inversement → la **largeur pulse au rythme du LFO**.
- **width = 0** → `s_i = 0` → L = R strictement identiques (**mono exact**,
  bypass propre).
- **Zéro RAM supplémentaire** pour la stéréo : les deux côtés lisent le même
  buffer (2 états de lowpass en plus, 4 B).

### Wet : moyenne + lowpass + mix

```
wet  = (v0 + v1 + v2 + v3) >> 2          // moyenne : amplitude ≤ dry
wet  = LP1(wet)                          // lowpass 1er ordre, -3dB ~3,6 kHz
sortie = (sec × (4096 − mix) + wet × mix) >> 12 + 2048   // borné 0..4095
```

- La **moyenne** (>> 2) garantit que le wet n'excède jamais le sec → mix
  **convexe** → sortie bornée **par construction** : pas de clip, pas
  d'`int64`, pas de division.
- Le **lowpass** assombrit le chorus (évite le « brillant dur »), comme dans
  le Delay.
- **Mix = 0** → signal sec (bypass). **Mix = 4095** → 100 % mouillé.

## Numérique

```
signal    : 12 bits (2048 = 0 V), calcul centré sur 0 (int32)
DDL       : 2048 échantillons partagés (4 Ko), offsets 0..1554
LFO       : sinus Q16 (table 256 Q15 + interp), 0..~6 Hz, 4 voix à ¼ de tour
stéréo    : L = +s, R = −s (LFO antiphase)
wet       : moyenne >> 2, LP1 1600/4096, mix convexe >> 12
```

- **Aucune division, aucun soft-float.**
- CPU : ~4 lueurs table + 8 lectures buffer + 2 LP + 2 mix → ~100
  instructions/échantillon (~4 % du budget ISR).
- RAM : 4 Ko (buffer) + ~20 B d'états. **Total +4,1 Ko** (RAM 53,3 %).
- Flash : ~1,9 Ko (logo 800 B + DSP + table sinus).

## Formule complète (1 échantillon)

```
ph     += rate × 141
base    = 222 + time × 1110 >> 12                  // 5..30 ms
cvT     = in1 − 2048 ;  si cvT < 64 : cvT = 0      // deadzone ~0,33 V
cvSm  += one-pole fractionnaire (alpha = 1/4096)   // tau ~92 ms
width   = cvSm × 222 >> 12                         // 0..±5 ms
pour i = 0..3:
    s     = sin16(ph + i × 2³⁰)                    // Q15, ¼ de tour
    off   = width × s >> 15                        // ±width
    vL[i] = buf[wr − base − off]                   // centré
    vR[i] = buf[wr − base + off]
wetL    = LP1((vL0+..+vL3) >> 2)
wetR    = LP1((vR0+..+vR3) >> 2)
buf[wr] = in0 ;  wr++
sortieL = clamp((sec × (4096−mix) + wetL × mix) >> 12 + 2048, 0, 4095)
sortieR = clamp((sec × (4096−mix) + wetR × mix) >> 12 + 2048, 0, 4095)
```

## Repérage écran

- Logo Chorus en haut, couleur `#009999` (bleu canard).
- Ligne sous-menu : « Chorus » (unique).
- Étiquettes des pots (bas d'écran) :
  - rose (UR) : `Rate`
  - jaune (LL) : `Time`
  - bleu (LR) : `Mix`
- Oscilloscope : canal 0 = IN 0, canal 1 = sortie **L** (×2).

## Connaissances

1. **Une DDL, 4 voix** : un chorus = N délais du même signal. N buffers
   séparés seraient du gaspillage (16 Ko) ; 1 buffer + N offsets de lecture =
   identique pour 4 Ko. C'est ce qui a fait passer le RAM de « ~90 % »
   (estimation initiale 4×4 Ko) à 53 %.

2. **LFO antiphase = largeur pulsante** : L et R antiphase, la somme L+R
   (mono) garde les basses stables et les aiguës « respirent » — c'est ce qui
   donne la sensation de largeur. width = 0 replie le stéréo en mono exact.

3. **Moyenne des voix >> 2** : si on avait *summé* les 4 voix sans moyenne,
   le wet serait 4× le sec → clip garanti. La moyenne garde le wet ≤ dry → le
   mix convexe reste borné.

4. **Width en CV pur (IN 1)** : il n'y a pas de potard width (3 pots =
   Rate/Time/Mix). IN 1 = 0 V → chorus statique (4 voix fixes, toujours un
   léger épaississement car les voix sont à ¼ de tour). Brancher le LFO du
   module sur IN 1 = width qui « danse ».
   **Anti-bruit (jack flottant)** : un jack IN 1 non branché flotte
   (ronflette 50 Hz + dérive lente) ; à ±5 ms/±5 V, un hum de 0,5 V ferait
   vaciller la largeur et « warbler » le chorus à 50 Hz (mesuré par
   simulation : -12 dB de bandes latérales ≈ 6 % d'AM, audible). Le CV est
   donc **deadzoné (sous 0,33 V la largeur est inaudible de toute façon)**
   et suivi par un **one-pole fractionnaire alpha = 1/4096 (tau ≈ 92 ms)** :
   -32 dB à 50 Hz, et un LFO propre suit encore bien (un mouvement manuel se
   met en place en ~0,3 s). Le « one-pole tau 256 » précédent était en fait
   un slew-rate de 1 LSB/échantillon et suivait le 50 Hz à pleine amplitude.

5. **Time ≠ écho** : 5..30 ms, c'est du détuning (pas un temps d'écho
   audible). À 30 ms + width max, on frôle le « slap » — c'est la limite haute
   voulue.

## Test / mesure

- **Bypass** : Mix = 0 → OUT 0 = OUT 1 = IN 0 (identique).
- **Mono/stéréo** : width = 0 → mesurer L et R identiques (oscilloscope).
- **Stéréo** : 2 haut-parleurs, Mix à fond, width ~milieu → l'image qui
  s'élargit/rétrécit au rythme du Rate.
- **Time** : 5 ms = subtil, 20-30 ms = large/vintage.
- **Stabilité** : tout à fond → pas de clip, pas de grésillement.

## Améliorations à prévoir (passe son)

- **Plage de Time** : `CHORUS_MIN_SAMP`/`CHORUS_MAX_SAMP` (5..30 ms).
- **Width max** : `CHORUS_WIDTH_MAX` (±5 ms) — à l'oreille.
- **Lourdeur** : `CHORUS_LP_COEF` (1600/4096) pour un chorus plus sombre/clair.
- **Taux max** : 6 Hz — à confirmer (au-delà, ça devient un flanger).
- **LFO triangle** au lieu de sinus si un caractère plus « mordant » est voulu.
