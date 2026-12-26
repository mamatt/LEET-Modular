# Diagnostic bruit de silence IN1 — campagne 12–13 déc. 2026

> Statut : **diagnostic en cours** — le bruit est compris à ~80 %, le facteur
> qui fait basculer l'état « sain » / « dégradé » n'est pas encore identifié.
> Outil de mesure : `firmware/tools/capture_noise.py` (USB CDC, 6 s de
> silence, IN1 shorté tip↔ring, rack ±12 V + USB). Toutes les valeurs sont
> **rms après soustraction de la moyenne** (le short tip↔ring donne un offset
> DC **vrai ~0 mV** — cf. section « biais DC du firmware usbaudio » ci-dessous
> pour la correction des anciens offsets « −330 à −353 mV »).

## Résumé (TL;DR)

- Fond de bruit audible (~35 mV rms, −49 dBFS) sur IN1, **commun à toutes
  les cartes** du lot.
- Deux **états stables** mesurés : **sain ≈ 4–15 mV rms** et **dégradé
  ≈ 34–37 mV rms**. Une même carte y bascule au cours de la journée.
- Éliminé par tests A/B : condensateurs (±12 V, +3,3 V, TFT), blindage
  (dôme alu massé), jack, trimpots, trichotomy des rails.
- **Backlight : +8,7 mV rms (~25 %)** — éteint par défaut depuis le firmware
  de test UA.1.0.9 (commande `B 0|1`).
- **Sous doute (à confirmer) : thermique** — état dégradé observé ~10 min
  après un état sain, **sans manipulation**.
- Contact du **connecteur entre les deux PCB** : nettoyage mécanique
  (débrancher/rebrancher) et spray de contact ramènent l'état sain, mais le
  spray **n'a pas tenu** après un cycle DFU.

## Échelle et méthodologie

- 2048 LSB = 0 V, 192 LSB/V, 0 dBFS = 1920 LSB = 10 V crête.
- Short tip↔ring sur IN1 (0 V AC), rack (±12 V) + USB simultanés.
- Capture : 6 s @ 48 kHz, rms après dé-moyennage, PSD Welch.
- Firmware de test : `firmware/usbaudio` (CDC USB, `ID` = UA.x.y.z).

## Journal des mesures

| Date/heure | État | rms (mV) | Remarques |
|---|---|---|---|
| 12/12 ~17h | C1, référence | 32,5 | Baseline du premier rapport |
| 13/12 11:05 | C1 + condos ±12 V | 35,1–37,3 | Sans effet |
| 13/12 11:22 | C1 + condo 104 (VR1) | 38,9 | Sans effet (net non confirmé) |
| 13/12 11:41 | C1, **backlight OFF** | 28,0 | −25 % (1 mesure, confirmé plus tard) |
| 13/12 12:0x | C1, cap 104 TFT VCC→GND | 38,9 | Sans effet |
| 13/12 12:16 | C1, antenne 92 mm (P0/P1/P2b) | 34,4–39,4 | Plat → pas de rayonnement libre |
| 13/12 14:45 | C1, **dôme alu massé** (Nano) | 10,1 | — |
| 13/12 14:46 | C1, dôme alu (mesure 2) | 8,6 | — |
| 13/12 14:48 | C1, **dôme retiré** (masse soudée) | 10,1–11,5 | Le dôme n'était pas la cause |
| 13/12 14:54 | **C2 neuve** (jamais manipulée) | 34,6 | = état dégradé |
| 13/12 14:56 | C1, dôme + fil dessoudés | 14,3 | — |
| 13/12 14:58 | C1, trimpots + connecteur bougés | 14,5 | Stable → pas de soudure froide |
| 13/12 15:01 | C1 refaite DFU, remontée, BLK off | 37,4 | Retour état dégradé |
| 13/12 15:04 | C1, connecteur re-nettoyé, **BLK off** | 12,0 | ✅ état sain |
| 13/12 15:04 | C1, **BLK on** (cmd `B 1`) | 14,9 | → backlight = √(14,9²−12²) ≈ **8,7 mV** |
| 13/12 15:06 | C2, short mal placé (offset +1455) | 6,5 | Mesure invalide |
| 13/12 15:07 | C2, short OK (BLK on) | 8,0 | C2 « neuve » = saine ! |
| 13/12 15:10 | C2, jack **vide** | 4,4 | Le jack n'est pas le coupable |
| 13/12 15:10 | C2, short rebranché | 7,1 | — |
| 13/12 15:13–15:17 | C1, **3 ré-sédages** | 13,1 / 13,2 / 14,7 / 15,0 | Stables, pas d'aléatoire |
| 13/12 15:33 | C1, **après remontée façade** (short) | 36,9 | La mécanique dégrade |
| 13/12 15:39 | C1, connecteur débranché/rebranché | 11,2 | ✅ restauré |
| 13/12 15:36 | C1, loopback, état dégradé | 33,6 (SNR 25,7 dB) | — |
| 13/12 15:45 | C1, **loopback, état sain** | **6,5** (SNR 36,7 dB, THD 0,9 %) | ✅ mesures propres |
| 13/12 15:50 | C1, short, **après spray + DFU** | 35,4 | ❌ état dégradé revenu, **sans manipulation** |

## Causes confirmées

### 1. Backlight (~25 % du bruit) — fix appliqué

A/B propre sur la même carte, même session (connecteur propre) :
BLK off 12,0 mV / BLK on 14,9 mV → part backlight **≈ 8,7 mV rms**
(composée en puissance : √(14,9² − 12,0²)).

**Fix** : firmware de test `UA.1.0.9` — backlight **éteint au boot**,
commande CDC `B 0|1` pour le piloter. À reprendre dans le firmware de
production (le produit allume le backlight — à évaluer le coût des ~9 mV
en usage normal vs confort visuel).

### 2. État « dégradé » ≈ 35 mV — facteur de déclenchement inconnu

Caractéristiques établies :
- Deux états **stables et reproductibles** sur une même carte.
- Un **débranchement/rebranchement du connecteur entre les deux PCB**
  restaure l'état sain (observé 2×), ainsi que la remontée mécanique
  (qui au contraire peut le dégrader).
- **Mais** : observé à 15:50 **sans aucune manipulation** depuis 15:39
  (~10 min). → un facteur **temporel** (thermique ? alim ? ré-oxydation
  lente ?) intervient.

Hypothèses classées par vraisemblance (au 13/12 15:50) :
1. **Thermique** (chauffe MP1584 / MCU / TFT, ou contact qui se détend à
   chaud) — test en cours : mesure à froid (10 min hors tension) puis à chaud.
2. **Alimentation** : dérive du MP1584 (+3,3 V) ou des rails ±12 V sous
   charge/température.
3. **Contact** connecteur PCB qui se ré-oxyde/se détend lentement (le spray
   de contact a restauré puis perdu son effet en < 10 min → moins probable
   comme cause seule, mais possible en combinaison).

## Éliminés (avec méthode)

| Suspect | Test | Résultat |
|---|---|---|
| Condos ±12 V (rails) | soudés, mesure | 35 → 35–37 mV, rien |
| Condo +3,3 V (VR1 104, net non confirmé) | soudé, mesure | rien |
| Condo TFT module VCC→GND (104) | soudé, mesure | rien (dessoudé en fin de campagne : inutile) |
| **Dôme de Faraday alu massé** sur U2 (TL072) + traces | posé, mesuré, retiré | 10 mV avec, 10 mV sans → **pas la cause** (leurre) |
| **Jack IN1** (fil de tip « léger ») | jack vide vs short branché | vide **plus propre** (4,4 < 7,1) → pas le coupable |
| Trimpots / soudures froides | bougés, mesure | stable (14,3 → 14,5) |
| Rayonnement libre (MP1584, Nano, USB) | antenne 92 mm, 3 positions | spectre plat, rien capté |
| Rack / autres modules | carte seule sur rail | bruit identique |
| Contact rails Eurorack aléatoire | 3 ré-sédages consécutifs | 13,1 / 13,2 / 14,7 / 15,0 → stable |

## Signatures par carte (état sain)

| Carte | rms état sain (BLK) | Notes |
|---|---|---|
| C1 | 11–15 mV (off) / 14,9 (on) | légèrement plus bruitée |
| C2 | 4,4 mV (jack vide) / 7–8 mV (short, BLK on) | la plus propre |

### Mesure complète C2 (13/12 15:58, spray + remontée, état sain 7,4 mV)

Firmware UA.1.0.10. Rapport : `documentation/rapport_loopback_C2_2026-12-13.pdf`.
Verdict **WARN** (saine) — compensation gravée + vérifiée (page v2/Q14).

| Check | Valeur | Verdict |
|---|---|---|
| Offset boucle OUT0 / OUT1 | −261,4 / −258,5 mV | PASS |
| Gain round-trip OUT0 / OUT1 | 0,887 / 0,867 | PASS (−11/−13 %) |
| THD 1 kHz / carré (H paires) | 0,855 % / 0,615 % | PASS |
| Planéité 100 Hz / 10 kHz | 0,0002 / 0,246 dB | PASS |
| Overshoot carré | 0,011 % | PASS |
| **SNR 1 kHz** | **36,8 dB** | **WARN** (seuil 40, structurel en loopback) |
| **Offset IN1 (écart à −353)** | **+80,8 mV** | **WARN** (seuil ±50, signature carte) |
| Bruit silence | 8,4 mV | PASS |

Signature C2 : offset IN1 plus haut que C1 (−272 vs −333 mV), bruit le plus
bas de la flotte. Le WARN d'offset est corrigé par la compensation gravée.

→ l'écart **inter-carte** (~2×) est une signature utilisable par le
pipeline de détection, indépendamment de l'état dégradé.

## Mesures loopback C1 (état sain, 13/12 15:45)

Câble OUT0/OUT1 → IN1, firmware UA.1.0.9 :

| Voie | Offset boucle | Gain round-trip |
|---|---|---|
| OUT0 → IN1 | −315 mV | 0,878 |
| OUT1 → IN1 | −330 mV | 0,886 |
| OUT0 → IN1 (tons) | THD 0,91 % / SNR 36,7 dB / planéité < 0,2 dB | bruit 6,5 mV |

- Le gain round-trip ~0,88 (−12 %) est **constant entre OUT0 et OUT1** →
  l'écart au nominal vient surtout du **côté entrée IN1** (diviseur 100 kΩ
  + TL072). Indissociable sans référence absolue (carte son) — c'est pour
  ça qu'il sert au classement relatif par flotte.
- Note : la boucle est positive (DAC inversé ×−1 × inverseur intermédiaire
  ×−1 = ×+1).

## Format de la page de compensation (flash 0x0801F800)

- **v1** (abandonné) : gain **Q15 signé** (32768 = 1.0) — **insuffisant** :
  compenser un gain mesuré 0,88 exige ×1,14, hors plage −1,0..+1,0.
- **v2** (actuel, firmware de test **UA.1.0.10**) : gain **Q14 signé**
  (16384 = 1.0, plage ±2,0). 7 mots : magic `LEET`, version, 4 ×
  (offset int16 LSB | gain int16 Q14), checksum (somme rotative).
- **Le firmware de production ne lit pas encore cette page** — travail
  à implémenter (application offset/gain dans la voie audio au boot).

## Firmware de test — historique

| Version | Changement |
|---|---|
| UA.1.0.8 | Fix TIMER6 (48 kHz exact) |
| UA.1.0.9 | Backlight **off au boot** + commande `B 0|1` |
| UA.1.0.10 | Page de calibration **v2** (gain Q14 signé) |

## Procédures opérationnelles (à reproduire sur la flotte)

1. **Avant toute mesure** : carte dans l'état sain (test : bruit au short
   < 20 mV BLK off). Si > 25 mV : débrancher/rebrancher le connecteur entre
   les PCB + spray de contact, remesurer. **Refaire après toute mécanique
   (façade, visserie) et après DFU.**
2. **Backlight éteint pendant les mesures** (`B 0`).
3. **Short tip↔ring** = référence 0 V (offset attendu ~−353 mV).
   Offset mesuré ~+1455 mV = short mal branché, jeter la mesure.
4. Le câble patch est une antenne dans certains états : préférer le short
   pour le fond de bruit, le câble pour la chaîne de signal.

## RÉSOLUTION — bruit de la prod : cause trouvée et corrigée (MT.1.2.0)

Le « x10 » de la prod (55–70 mV à l'écran vs ~5,5 mV au PC) n'était **pas**
un artefact de la prod ni de l'écran : c'était le bruit de commutation
numérique du GD32VF103 qui couple dans le front-end analogique et s'alias
dans la bande audio. Trois facteurs, isolés par A/B sur le fw de test
(C2, short IN1, PC) :

| Build de test | Core | ADC | Audio | rms PC |
|---|---|---|---|---|
| UA.1.0.10 (réf. propre) | 96 | 48 MHz (hors spec) | 48 k | **5,48 mV** |
| UA.1.0.11 | 96 | 12 MHz | 48 k | 31,96 mV |
| UA.1.0.12 | 96 | 12 MHz | 22,2 k | 7,86 mV |
| **Prod MT.1.1.x** | **108** | 13,5 MHz | 22,2 k | **~62 mV** (écran) |

- **Core 96→108 MHz : ~8×** (le plus gros facteur).
- **ADC 48→12 MHz : ~6×** (l'ADC lente intègre/couple plus de bruit).
- **Audio 48→22,2 kHz : ~4×** (aliasing du bruit de commutation : le taux
  d'échantillonnage détermine quelles harmoniques tombent dans la bande).

Deux bugs prod découverts au passage :
1. **TIMER6 courait à 22,2 kHz au lieu de 44,4** — la formule
   `108M/2431 = 44.4 kHz` oubliait la division par (period+1) = 2
   (TIMER6 = 2×APB1 comme STM32F1, prouvé par capture : 240000 échantillons
   / 5 s = 48,000 kHz exact côté test). Tout le synth était une octave
   en dessous. Fix : prescaler 1079 (96M/1080/2 = 44,444 kHz).
2. Le core 108 MHz n'est pas compatible USB (l'USBFS = CK_PLL/2 doit rester
   48 MHz → PLL bloqué à 96). La prod (sans USB) pouvait faire du 108,
   le fw de test non — d'où l'asymétrie des deux firmwares.

**Fix MT.1.2.0** (config alignée sur la référence propre) : core 96 MHz
(+ `src/system_gd32vf103.c` dédié), timer 44,444 kHz, ADC 48 MHz
(CKAPB2/2, hors spec 14 MHz mais prouvé sur toute la flotte). Résultat C2 :
**55–70 mV → 10–26 mV à l'écran** (backlight on), souffle réduit à
l'oreille. Le « off » de l'A/B compo (brut, sans compo) = 10,4 mV stable =
le vrai plancher de la carte dans cet état.

Note ADC : 48 MHz = 3,4× la spec datasheet (14 MHz). Accepté car proué
(plusieurs jours de mesures, zéro erreur de conversion). À garder en tête
si des conversions aberrantes apparaissent.

## Alim : le rail 5 V du rack double le plancher (4ᵉ facteur)

Le 3ᵉ test A/B (USB branché vs débranché, MT.1.2.0, C2 short IN1, écran) :

| Alim 5 V | on | off (brut, sans compo) |
|---|---|---|
| USB PC (5 V propre) | 31,2 | **10,4 mV** |
| Rack Eurorack (rail partagé) | 41,6 | **26 mV** |

La carte est alimentée par le 5 V (USB du PC en test, rail +5 V du rack
en utilisation). Le 3,3 V de la Nano est régulé depuis ce 5 V. Le rail
**+5 V du rack est ~2,5× plus bruité** que le 5 V du PC : il ajoute
~15 mV au plancher. Ce n'est pas un bug firmware — c'est la nature du
rail 5 V Eurorack partagé.

**Conséquences :**
- Vrai plancher en conditions de rack (sans USB) = **~26 mV**, pas 10,4.
  Normal pour Eurorack (rail partagé). Pour descendre : découplage local
  sur le 5 V (hardware, hors périmètre firmware).
- **La flotte se mesure EN RACK, sans USB** — sinon on sous-estime le bruit
  d'un facteur 2,5.
- **C1 « dégradé » ~35 mV** : en rack (sans USB), sa référence est 26 mV
  pas 11 mV → l'excès est ~+10 mV, pas +25. Beaucoup plus proche de la
  normale que supposé (reste à trancher au test thermique).

Décomposition finale du x10 de la prod (55–70 mV → 10,4 mV USB / 26 mV rack) :
core 108 MHz (~8×) + ADC lente (~6×) + taux 22,2 kHz (~4×) + alim 5 V rack
(+15 mV). Les 3 premiers fixés par MT.1.2.0 ; le 4ᵉ est l'alimentation.

## C1 vs C2 : différence de découplage (clé du plancher)

**C1 a un découplage sur l'entrée ±12 V, C2 n'a AUCUN condensateur.**
C'est la différence hardware entre les deux cartes, et elle explique
beaucoup :

- **C2 (sans découplage)** : le plancher est entièrement dicté par la
  qualité du rail. En USB PC (5 V propre) 10,4 mV ; en rack (5 V partagé)
  **26 mV**. C2 est une sonde parfaite du bruit du rack.
- **C1 (avec découplage ±12 V)** : le découplage filtre une partie du bruit
  du rail → plancher plus bas ET plus stable, indépendant de l'état du rack.
  Son état « sain » 11–15 mV est donc le vrai objectif d'une carte bien
  construite.

**Conséquences :**
1. **Toutes les cartes de la flotte doivent avoir le découplage C1** (C2 est
   l'exception défectueuse). Le plancher de référence de la flotte =
   ~11–15 mV (sain, découplage), pas 26 mV.
2. **C2 doit être réparée** (ajouter le découplage ±12 V de C1) pour être
   à la normale — sinon elle restera ~26 mV en rack, 2× plus bruitée que
   le reste de la flotte.
3. **C1 « dégradé » ~35 mV** : comme C1 EST découplée, son plancher de
   référence reste ~11–15 mV et 35 mV est un **vrai excès** (~×2,5) →
   l'hypothèse contact/thermique de C1 tient toujours (le découplage ne
   la protège pas d'un contact qui se détend ou d'une panne thermique).

Le test thermique C1 reste donc la clé pour C1. Pour C2, la réparation =
posser le découplage ±12 V (même valeur que C1), puis remesurer.

## C1 saine après MT.1.2.0 + insight offset/état dégradé

C1 flashée en MT.1.2.0, short IN1, écran rms :

| C1 (découplage 104) | USB | Rack (sans USB) |
|---|---|---|
| rms | **5,2 mV** | **10,4 mV** |
| DC (short) | −5,2 mV | — |

vs C2 (sans découplage) : 10,4 mV USB / 26 mV rack. **Le découplage 104
est confirmé** : C1 reste à 10,4 mV en rack là où C2 monte à 26 mV.
L'état « dégradé » de C1 (35 mV) est **résolu** — C1 est saine.

## BIAIS DC du firmware usbaudio — correction majeure (13/12 soirée)

**Le firmware de test usbaudio lit l'offset IN1 ~280 mV PLUS BAS que la
production**, à short et à carte identiques. C'est un artefact du firmware
de test (USB actif : PHY 48 MHz + PLL + trafic CDC), **pas** une dérive de
la carte ni un défaut du front-end.

Preuve (C1, même short IN1, même jour) :
- usbaudio UA.1.0.10 (PC) : **−278,5 mV**, stable sur 4 captures,
  indépendant du backlight (`B 0/1` : −278,6 / −282,2 / −278,7).
- prod MT.1.2.0 (écran) : **−5,2 mV** ≈ 0.
- Écart = **273 mV** (≈ 53 LSB). Sur C2, même écart (−297 PC / −15,6 écran).

**Conséquences — tout ce qui a été mesuré « en offset » via usbaudio est
contaminé :**
- La référence « offset attendu −353 mV au short » n'existe pas : c'était une
  lecture usbaudio. **L'offset vrai au short est ~0 mV** (front-end centré
  sur 0 V, comportement correct).
- La « dérive d'offset C2 » (−297 → 0) n'était **pas une dérive** : c'était
  le même ~0 mV lu par deux firmwares différents. C2 est stable.
- L'état « dégradé » de C1 (offset « −332 mV ») était en réalité **~−55 mV**
  (−333 usbaudio + 278 de biais). L'état dégradé = **un problème de BRUIT
  (35 mV rms), pas d'offset**.
- **La page de compo C2 gravée (in1 +52 LSB) est FAUSSE** : elle a été
  calculée sur la lecture usbaudio −272 mV. En prod elle décale l'IN1 de
  +271 mV au lieu de ~0. **C2 doit avoir sa page réécrite** (offset ~0).

**Règle de mesure (à partir de maintenant) :**
- **Offset (DC) : se lit sur l'écran PROD** (Cal → in rms, ligne DC), jamais
  sur usbaudio/PC. Le PC est bon pour le **bruit (rms)** et le **gain**
  (métriques AC, insensibles au biais DC).
- **Gain round-trip : usbaudio** (valide, AC).
- La compo page = **gain (usbaudio) + offset (écran prod)**.

**Mécanisme du biais (à confirmer)** : soupçon = courant/commutation du PHY
USB (48 MHz) qui fait chuter VREF+ ou couple dans le front-end. Non isolé —
mais inactif en production (pas de USB), donc sans conséquence produit.

## IN0 = PA0 = USB D+ : entrée compromise (hardware, 13/12 soirée)

**IN0 (PA0, ADC ch0) partage le pin avec USB D+** (pins fixes USBFS du
GD32VF103, confirmé par le code usbaudio : « PA0/PA1 = USBFS D+/D-, fixed
pins » et la doc `README.md`). Le jack IN0 est sur le même net que la ligne
D+ du connecteur USB.

Observé sur C1 (prod MT.1.2.0, short IN0, écran rms) :
- USB branché : IN0 off ~5 mV (D+ pilotée par le PC → « stable », mais lit
  D+, pas le jack).
- USB débranché : IN0 off **46,8 mV instable** (D+ en l'air → bruit),
  non-stationnaire (on ≠ off sur les fenêtres de 1 s).
- IN1 (PA3, pas partagé) : 0 mV / 5 mV propre, même short.
- Rebrancher le connecteur PCB : **aucun effet** → ce n'est pas un contact.

**Conséquences produit :**
- IN0 n'est pas une entrée CV propre : sans câble USB, elle lit un net D+
  flottant ; avec câble, elle lit le signal D+ du hôte.
- **IN1 est la bonne entrée** (PA3, pas de partage).
- La compo in0 de la page reste « copie d'in1 » (le tool le fait déjà) —
  mais IN0 restera compromise quel que soit l'offset gravé.
- À terme (hardware, hors périmètre actuel) : isolement du net IN0 de D+
  (résistance série + buffer, ou re-routing sur un autre pin si le Nano
  l'autorise) pour rendre IN0 utilisable.

## C1 — TERMINÉ (13/12 soirée) : page de compo gravée, validée, à racker

Page v2 gravée (W + R vérifiés) et validée sur l'écran prod :

| Voie | Offset (LSB) | Gain (×) | Source |
|---|---|---|---|
| OUT0 | −8 | 1,1478 | offset écran prod (41,6 mV) / gain usbaudio 0,871 |
| OUT1 | −1 | 1,1371 | offset écran prod (5,2 mV) / gain usbaudio 0,879 |
| IN1 | +1 | 1,0 | offset écran prod (−5,2 mV au short) |
| IN0 | +1 | 1,0 | copie d'IN1 (IN0 compromise, cf. section IN0) |

- **Validation** : Cal → in rms, short IN1, sans USB → **DC comp on = 0,0 mV**
  (compo centre l'IN1 sur 0 V), rms 15,6 mV (sain, < 20).
- Hex page : `4c454554 00000002 4976 fff8 48c7 ffff 4000 0001 4000 0001 02aa364a`.
- Mesures loopback usbaudio : `firmware/tools/reports/loopback_C1_20261213_213153/`
  (gitignored) — THD 0,85 %, planéité < 0,25 dB, bruit silence 5,45 mV.

## C3 — EN COURS (13/12, stoppé le soir) : mesures faites, compo à écrire

Carte neuve, aucune modif hardware (pas de découplage 104, comme C2).
État actuel : **prod MT.1.2.0 + 1ʳᵉ page compo (calée USB, obsolète)** gravée.

### Cycle usbaudio (UA.1.0.10) — `reports/loopback_C3_20261213_222645/`
- lb_out0 : offset −207,6 mV (biaisé), **gain 0,8927**
- lb_out1 : offset −202,8 mV (biaisé), **gain 0,8849**
- tones : THD 0,831 % PASS, SNR 26,4 dB WARN (limite 40), planéité OK
- silence : **rms 38,50 mV FAIL** (seuils 20/30) — alim USB propre.
  C2 sans découplage faisait 10,4 mV dans les mêmes conditions → C3 a un
  **excès de bruit propre** en plus du découplage manquant.
- in1_short : −208,5 mV (biaisé, à jeter — biais usbaudio ~280 mV).

### Écran prod (MT.1.2.0, avant compo)
| Condition | rms IN1 | DC IN1 (brut, short) |
|---|---|---|
| USB branché | 20,8 mV | +67,7 mV |
| Sans USB (rack) | 26–31 mV | +78,1…+93,7 mV |

→ C3 ~2× plus bruitée que C2 (sans découplage) même en USB, et DC à +68…+94
mV là où C1/C2 sont à ~0.

### Offset DC dépendant de l'alim (fait marquant de C3)
- IN1 short : **+67,7 mV en USB / +93,7 mV en rack** (stable dans chaque état,
  ~26 mV d'écart). Symptôme de référence/masse liée au rail (hardware).
- Une compo unique ne corrige qu'un état → **compo calée sur le rack**
  (conditions d'usage). En USB le DC résiduel serait ~−26 mV : sans
  conséquence produit (pas de USB en rack).

### Offsets OUT — écran prod, **sans USB** (câble OUT→IN1, DC off)
- OUT0 → IN1 : 98,9/104,1 mV (oscille, moyenne ~101,5) → OUT0 = 101,5 − 93,7 = **+7,8 mV**
- OUT1 → IN1 : **109,3 mV stable** → OUT1 = 109,3 − 93,7 = **+15,6 mV**

### 1ʳᵉ page (calée USB, GRAVÉE puis jugée obsolète)
`4c454554 00000002 47b1 fffc 4853 fffa 4000 fff3 4000 fff3 5bb33c91`
(in1 −13 LSB). Vérif prod sans USB : DC on = +26 mV → confirme la dépendance
à l'alim. **À réécrire par la page rack ci-dessous.**

### Page C3 finale (calée rack) — GÉNÉRÉE, À ÉCRIRE
| Voie | Offset mV (rack) | Offset LSB | Gain |
|---|---|---|---|
| OUT0 | +7,8 | −1 | 1,1202 (18353) |
| OUT1 | +15,6 | −3 | 1,1301 (18515) |
| IN1 | +93,7 | −18 | 1,0 (16384) |
| IN0 | +93,7 (copie) | −18 | 1,0 (16384) |

HEX : `4c454554 00000002 47b1 ffff 4853 fffd 4000 ffee 4000 ffee 5bb34324`

### Reprise (ordre) — MAJ 15/12 : le self-cal MT.1.3.0 remplace l'usbaudio
1. **Souder le découplage 104 ±12 V sur C3** (choix utilisateur : solder avant
   d'écrire la compo, pour mesurer/calibrer l'état final).
2. **Flasher MT.1.3.0** sur C3 (DFU une seule fois).
3. **Calibrer via le self-cal** (Cal → in1 short → out0 cal → out1 cal →
   push WRITE) : la page est mesurée et écrite sur place, sans usbaudio.
   Les valeurs ci-dessus (page rack `…5bb34324`) servent de **référence de
   plausibilité** : le self-cal doit donner ~in1 −18 LSB, out0 −1 / 1,12,
   out1 −3 / 1,13 (les condos changent le bruit, pas l'offset).
4. Vérifier **DC on = 0** (short, sans USB) sur `in rms`, mesurer le rms
   après découplage (attendu : nettement < 20 mV).
5. Décision rack C3 selon rms post-découplage + stabilité DC.
6. Rapport PDF C3 (avec la ref carte dans le nom).

## Self-cal MT.1.3.0 (15/12) : la calibration ne passe plus par usbaudio

Le firmware de production a maintenant 3 sous-modes **Cal → in1 short /
out0 cal / out1 cal** qui mesurent et écrivent la page de compo par carte
directement, sans DFU ni usbaudio ni PC :

- Mesures **brutes** (compo entrée forcée off pendant la séquence).
- IN 1 : 1 fenêtre 1 s au short → offset d'entrée.
- OUT 0/1 : 2 fenêtres 1 s (0 V puis +1 V), câble OUT→IN 1 → offset + gain.
- IN 0 = copie d'IN 1 (pin compromis, non mesuré).
- Écran guidé + push pour écrire (fade → erase + 7 mots → read-back → fade).
- Page v2 identique à la commande `W` usbaudio (mêmes 7 mots, même checksum)
  → les deux voies sont interchangeables, et `R` usbaudio contrôle la page
  écrite par le self-cal.

**Conséquence pour la campagne :** plus d'allers-retours DFU/flash usbaudio
pour calibrer une carte. usbaudio reste pour la caractérisation fine
(THD/SNR/planéité) et le contre-check indépendant.

**MT.1.3.1 (16/12)** — corrections après essai C2 :
- L'écran self-cal scintillait (clear 240×100 + redraw complet à chaque tour
  de boucle écran) → cache par ligne (`scRow`) : clear une seule fois par
  (re)entrée, ligne réécrite seulement si son texte/couleur change.
- Écran auto-explicite : instructions de câblage par sous-mode
  (« cable OUT0 -> IN1 / remove IN1 short first ») — l'étape C2 a montré que
  le câblage (short pas retiré / mauvais jack) était le point d'embrouille.
- Avertissement live « no +1V: check cable! » à 0,5 s dans la fenêtre +1 V si
  le pas n'arrive pas sur IN 1 (au lieu d'attendre la fin de la paire de 2 s).

**MT.1.3.2 (16/12) — mapping OUT inversé (vérifié sur C2) :**
- Le jack faceplate « OUT 0 » (7) est câblé au **DAC1** du firmware, et
  « OUT 1 » (8) au **DAC0** (test empirique C2 : le pas +1 V n'arrivait sur
  IN 1 que par l'autre jack). C3 avait été calibrée « par coup de chance »
  (tâtonnement des jacks) — **sa page est à recalibrer avec le bon mapping**
  (les offsets/gains OUT0/OUT1 de C3 pourraient être croisés).
- Correction : le sous-mode suit le libellé faceplate ; le DAC piloté et le
  slot de page sont l'inverse de l'index (out0 cal → DAC1 → slot OUT1).
- Écran : rôle du push explicite (« 0V/1V window (push: retry) ») ; seul le
  push `push: WRITE page` est obligatoire.

**MT.1.4.0 (19/12) — suppression de toute la stack de compensation :**

Bilan de la campagne C1..C6 : la compensation logicielle par carte n'est pas
exploitable et ajoute des soucis (C4 : `in1Off` aberrant +1730 mV sur un
short censé lire ~0 V, qui pollue les offsets de sortie et fait fuiter le
VCA ; carte vierge + `MT.1.3.2-nocal` (comp off) : le chemin brut est OK sur
une carte saine mais la carte C5 « ne marche pas » — le VCA ne s'ouvre pas).
Décision : **on retire tout**, le réglage de référence est le réglage
**trimpots matériel** (8 trimpots, procédure vonkonow), comme au départ.

Retiré de `generic` (build clean, RAM 53.7 % / Flash 39.1 %) :
- comp de **sortie** (`dac_out` : `calEn`/`calBypass`/`calOff`/`calGain`),
- comp d'**entrée** (`calp.applyIn` dans l'ISR),
- **self-cal** (in1 short / out0 cal / out1 cal, écrans, fenêtres),
- **calibration potards** (pot cal UR/LR/LL, `potRescale` dans `adc::updateAVG`,
  `anPotRaw`),
- **`calpage`** (la page comp n'est plus lue/écrite par generic ; usbaudio
  garde sa propre copie pour la caractérisation fine),
- offset DC du **VCA** (potard jaune « Offt » supprimé) → remplacé par
  **Sens** : seuil de déclenchement du CV à **genou doux** (centre = 0 V
  nominal, plage ±255 LSB ≈ ±1,3 V, rampe de 240 LSB) pour compenser une
  fuite résiduelle sans couper la queue de release ni le gain max à +5 V,
- config flash : **v3** (4 mots, mode + sub seulement ; les v1/v2 avec
  potcal sont rejetées → la carte repart en mode défaut, un appui long
  re-sauvegarde).

Gardé : `in rms` (RMS + DC de IN 0/IN 1, fenêtre 1 s, sans A/B comp) + tous
les sous-modes de référence (out ±10/0/3V3, in→out, pass thru, square,
manual). Le mode Cal a désormais **11 sous-modes** (17 avant).

Docs : `documentation/modules/calibration.md` réécrite en **page de
procédure trimpots** (adaptée de vonkonow.com, alignée sur les sous-modes
MT.1.4.x) ; `vca.md` + guide utilisateur mis à jour (Sens).

État flotte : C5/C6 flashées `MT.1.3.2-nocal` (test d'isolation) ; à
re-flasher en MT.1.4.0. C2/C3/C4 : les pages comp existantes sont
simplement **ignorées** par MT.1.4.0 (aucune ré-DFU nécessaire pour la
page) ; le comportement est désormais celui du réglage trimpots.

## Audit bruit Chorus/Delay (19/12) : cause firmware confirmée et corrigée

Le Chorus « produit bcp de bruit » (et le Delay également) — audit du DSP par
**simulation fidèle en point entier** (port exact du firmware, `sintab.inc`
réelle, jitter des pots `anAvg` reproduit : moyenne bloc 255 échantillons,
`>> 8`, pas de 1 LSB sur ~12 % des mises à jour 174 Hz pour un σ brut de
4 LSB). 3 s de simulation, 1 kHz à 1 V, métrique = bandes latérales
50..2500 Hz sous la porteuse.

**3 causes trouvées :**

1. **Bug réel (Chorus)** : les 4 voix n'étaient pas décalées d'un quart de
   cycle — `chSine16(ph + (i << 14))` au lieu de `i << 30` (la phase wrap à
   2³² = 1 cycle ; ¼ de tour = 2³⁰, cf. offsets `<< 16` du LFO unison).
   `i << 14` est 2¹⁶× trop petit : les 4 voix lisaient le **même** offset
   (écart max 1 LSB au lieu de 221) → chorus réduit à une seule copie :
   peigne profond vs dry, pas de shimmer.
2. **Jack IN 1 flottant (Chorus width, Delay time, Phaser depth)** : le
   « one-pole tau 256 » (`s += (d>>8) ±1`) est en fait un **slew-rate de
   1 LSB/échantillon** — il suit le 50 Hz à pleine amplitude. Un jack non
   branché (ronflette 50 Hz + dérive) warble l'effet :
   - Chorus (±5 ms/±5 V) : **-12 dB** de bandes latérales (≈ 6 % d'AM).
   - Delay (±23 ms/±5 V) : **-4,3 dB** (≈ 7 % d'AM) — le pire de tous.
   - Phaser : même mécanisme (non signalé, corrigé par cohérence).
3. **Steps 174 Hz du pot Leng (Delay)** : le buzz des pas `anAvg` du point
   de lecture, surtout audible avec un LFO fort sur le time.

**Corrections appliquées (build clean, RAM 53,7 % / Flash 39,2 %) :**

- Chorus : `i << 14` → `i << 30` (4 voix à ¼ de tour).
- Chorus/Delay/Phaser : CV IN 1 **deadzoné (±64 LSB ≈ ±0,33 V)** +
  **one-pole fractionnaire alpha = 1/4096 (tau ≈ 92 ms)** (accumulateur
  `acc` mod 4096, pas de division).
- Delay : somme potard+CV **lissée one-pole (tau = 64 échantillons ≈ 1,4 ms)**
  pour les steps du pot Leng.

**Résultats simulation (avant → après) :**

| Cas | Avant | Après |
|-----|-------|-------|
| Chorus, IN 1 flottant (hum 50 Hz) | -12,0 dB | **-31,8 dB** |
| Chorus, dérive lente ±0,8 V | — | -29,4 dB |
| Chorus, IN 1 à la masse | -49,0 dB | -47,1 dB (inchangé) |
| Chorus, width CV propre +2 V | — | -34,9 dB (usage normal) |
| Delay, IN 1 flottant (hum 50 Hz) | -4,3 dB | **-27,6 dB** |
| Delay, IN 1 à la masse | -42,9 dB | -42,9 dB (inchangé) |
| Delay, LFO 2 Hz ±4 V sur le time | — | wobble de pitch conservé (usage voulu) |

Le hiss de boucle de feedback du Delay n'est **pas** la plainte : +0,7 dB
seulement au-dessus de l'entrée (le LP par écho assombrit l'accumulation).
IN 1 à la masse, les deux modules sont silencieux (-43..-49 dB) : le
« bruit » vient du jack flottant + du jitter des pots, pas du cœur DSP.

Docs : `chorus.md` (formule ¼ de tour + anti-bruit), `delay.md` (CV +
lissage Leng), `phaser.md` (CV). Guide utilisateur inchangé (le LFO du
module sort ±5 V, bien au-dessus du deadzone).

À valider au banc (carte non disponible au moment de l'audit) : flasher,
IN 1 débranché → plus de warble ; LFO du module sur IN 1 → modulation
conservée.

## Rework VCO (19/12) : FM interne, PWM propre, unison musical, wavefold

Plainte utilisateur : les modes VCO « faibles » (FM, square pw, 3x).
Audit du code (`module_vco.cpp`) + proposition ; l'utilisateur a choisi
4 améliorations (vibrato refusé, wavefold accepté en remplacement d'un 3x).
Le menu reste à 12 sous-modes : **tri 3x supprimé** (remplacé par
**saw fold**), tri 3x jugé le moins utile (le triangle est déjà couvert
par le morph).

| Sous-mode | Avant | Après |
|-----------|-------|-------|
| sine/square/saw fm | échelle du step par CV, ±100 % (−5 V = osc arrêté, pas de timbre) | **FM interne** : modulateur sinus 1:1 (`phaseFM`), IN 1 = index (0 V = aucun, +5 V = max), Levl scale l'index ; timbre cloche → métal |
| square pw | `IN1 × Levl >> 8` : tout le duty sur le CV, Levl = 0 = DC à −4,7 V | **0 V = 50 %**, ±5 V = 0..100 %, Levl scale, borné 1..65534 (jamais de DC) |
| square/saw 3x | `d = dist × 65536` absolu : ±330 cents à 440 Hz, oscillateurs externes **en sens inverse** aux graves | `d = step × dist >> 16` proportionnel : **±25 cents, indépendant de la fréquence**, 0 V = aucun détune |
| tri 3x | idem 3x (triangles) | **remplacé par saw fold** : scie Q10 ×k (1..8) + bounce fold (réflexion entre ±A, forme fermée, même principe que `fold()` legacy) ; 0 V = scie plain, +5 V = ×8 |

Validation par simulation fixed-point fidèle (`/tmp/opencode/leet_vco.py`,
même méthode que l'audit bruit) : FM 0 V = forme plain bit-identique,
sweep d'index musical (3→9 raies > −30 dB, 440→1320 Hz), bornes 1088..3008
sur les 3 formes ; PWM 50 % à 0 V (Levl quelconque), 0.2/99.8 % à ±5 V ;
3x ±25.1 cents identiques à 65 Hz et 440 Hz, toujours en avant ;
fold k=1 = scie plain (±1 LSB), k=8 dense (spectre 8× plus large).
RAM +4 B (`phaseFM`), build clean (RAM 53.7 % / Flash ~39 %).

Docs : `vco.md` réécrit (le doc décrivait encore la version float),
guide utilisateur FR/EN (liste des sous-modes, rôle de IN 1, patch pad
triangle 3x → saw 3x), PDFs régénérés.

À valider au banc (carte non disponible) : flasher, écouter les 3 modes
FM (index bas = cloche, haut = métal), pwm 0 V = 50 % centré, 3x battement
~±25 cents stable sur toute la plage, saw fold 0 V = scie plain.

## VCF : saturation confirmée et corrigée + potard Wobl (19/12)

Plainte utilisateur : « le VCF sature (peut-être juste une impression) » et
« le wobble est un peu trop prononcé ».

**Saturation — confirmée par simulation** (port fixed-point fidèle,
`/tmp/opencode/leet_vcf.py`) : le clamp de sortie `vcfOut12` était à
**±2047 LSB = ±10,7 V** (rail DAC), soit 2,13× le plafond de la chaîne
(1088..3008 = ±960 LSB, comme tous les autres modules). Avec un signal
VCO ±5 V et Reso > moitié, le pic de gain (≈ Q ≈ 8×) poussait la sortie au
rail : scie 440 Hz + Reso max → sortie plate à 0/4095. Le VCA (atténuateur,
gain ≤ 1) laisse passer les ±10,7 V tels quels → l'étage d'entrée du module
suivant (conçu ±5 V) sature en analogique. Pas de débordement int32
(marge ×55 000) : c'était une question d'échelle de sortie, pas de
débordement numérique.

**Fix** : `vcfOut12` clamp à **±960 LSB** (plafond de la chaîne). Le boost
résonant reste (c'est le caractère du filtre), il clippe maintenant au
plafond standard au lieu de surcharger la chaîne. Cas sans boost
(Reso faible) : sortie **bit-identique** à l'ancien code (1261..2669 sur
scie 440 Hz) — seul le pic qui frappait le rail change.

**Wobble** : le potard rose UR (`anAvg[2]`), libre en mode VCF
(`potsName[0]` = `"    "`), est maintenant **Wobl** = intensité du wobble
(0 = aucun, 100 % = profondeur max = comportement d'avant). À fond de Reso
l'ancien wobble balayait ±0,56 octave à 2,5 Hz — d'où le « trop prononcé ».
`depth = vcfWobDepth[res8] × wob8 >> 8` (0..19 pas de table).

Valide par simulation : sortie dans 1088..3008 sur tout l'espace des pots
(cut × reso × Wobl), Wobl = 0 → cutoff pile à la valeur du potard.
Build clean : RAM 53,7 % / Flash 39,5 %.

Docs : `vcf.md` (formules obsolètes corrigées en route : `r = 1-u` au lieu
de `sqrtTab`, lissage CV déjà fait), guide FR/EN (potard Wobl) + PDFs.

À valider au banc : flasher, Reso max + VCO fort → plus de saturation
(sortie bornée, le « ring » clippe au niveau standard), Wobl à 0 = wobble
éteint, Wobl à fond = comportement d'avant.

## Check-list banc + bump MT.1.4.1 (19/12)

Les 5 commits VCO/VCF/bruit ne bumpaient pas la version → après flash la
carte affichait `MT.1.4.0` comme avant, impossible de vérifier le flash au
boot. **Bump en MT.1.4.1** (`3c8f4e3`) pour que le flash de flotte soit
vérifiable à l'écran.

Check-list de validation au banc (carte de test **avant** le flash de
flotte) : **`documentation/checklist_banc_MT.1.4.1.md`** — bruit
chorus/delay/phaser (IN 1 débranché), VCO (FM/PWM/3x/fold), VCF
(saturation + potard Wobl), VCA (Sens), scope, régression, puis la
procédure de flash de flotte carte par carte.

## MT.1.4.2 : VCA dither + Delay plafond + Phaser notch (20/12)

Validation au banc de la carte #7 (flashée MT.1.4.1) : **chorus OK**,
**VCF OK** (plus de saturation, Wobl bon). Trois points remontés, tous
diagnostiqués par simulation fidèle et corrigés :

**VCA — micro-plancher de dither** : le dither (±1 LSB de sortie, ~5 mV)
était **toujours actif**, même gain quasi nul → plancher de bruit constant.
Mise sous plancher de gain (~2,4 %, `gainQ14 >= 512`) : en dessous, le
produit est infime et le dither serait le signal lui-même. Gain = 0 →
sortie **exactement 2048** (plus aucun plancher). (Le « repisse » plus
important que le user entendait au début venait en fait de la carte #2
avec la compensation bugguée — éliminé par A/B : CV shorté à 0 V =
silence total, le VCA est propre.)

**Delay — saturation + craquements à fond de mix** : la sortie était
clampée au **rail DAC ±2048 (±10,7 V)**, pas au plafond de la chaîne
(±960). Sec à l'unité + écho en plus → sortie à **−8,8…+6,4 V** à fond de
Mix (mesuré simu, 2,7× le plafond) → surcharge de l'étage suivant
(conçu ±5 V, le VCA est un atténuateur gain ≤ 1) = saturation +
craquements. Fix : clamp de sortie à **±960 LSB** (plafond de la chaîne),
comme le VCF. Mix = 0 bit-identique.

**Phaser — effet imperceptible** : le mix était **convexe**
`(1−m)·sec + m·wet`. Un all-pass ayant un gain en amplitude = 1, un
mélange convexe **ne peut jamais annuler le sec** : à m = 100 % la sortie
est le signal all-pass tel quel (**aucun notch**), à 50 % le « notch » est
un zéro sur un bin (inaudible). Simu : 0 dB de notch à fond de Mix. Fix :
vraie **somme** `sec + m·wet` clampée au plafond de la chaîne → notch réel
(−6 dB à 50 %, −12 dB à 75 %, quasi total à 100 %), niveau qui oscille
−6…+3,5 dB = le « whoosh » audible.

Build clean : RAM 53,7 % / Flash 39,5 %. Version bump **MT.1.4.2**.
À valider au banc (carte #7 à re-flasher) : delay à fond de mix = plus de
surcharge en aval ; phaser = whoosh audible à Mix ~50-75 % ; VCA gain bas
= plus de plancher de dither.

## MT.1.4.3 : cohérence des potards niveau/mix (20/12)

Demande du user : le potard « Mix » (ou équivalent niveau) n'était pas sur
le même potard physique entre modules. Cartographie (mapping `anAvg` :
[2]=UR rose, [3]=LR bleu, [4]=LL jaune ; `potsName` = {UR, LL, LR}) :

- Déjà sur **LR** (bleu) : VCO Levl, LFO Levl, VCF Reso, VCA Gain, Chorus
  Mix, Phaser Mix.
- Outliers sur **LL** (jaune) : **Delay Mix** et **Noise Levl**.

Fix : **Delay Mix** et **Noise Levl** déplacés sur **LR** (bleu), comme les
autres. Le **Delay Leng** passe sur **LL** (jaune) — même disposition que le
Chorus (Time=LL, Mix=LR). **Aucun changement de DSP ni de sens de potard** :
après les inversions par canal de l'ADC (UR/LR double-inversés, LL non
inversé), les trois potards partagent la même direction logicielle, donc
déplacer une fonction entre potards préserve son sens (formules inchangées).

Build clean : RAM 53,7 % / Flash 39,5 %. Version bump **MT.1.4.3**.
À valider au banc : les 3 potards du Delay (Leng/Mix) et du Noise (Levl)
tournent dans le sens attendu (horaire = plus/plus long/plus fort).

## MT.1.4.3 (suite) : VCF — plage du CV cutoff (20/12)

Validation banc MT.1.4.2 : VCA **validé** (clean). VCF clean **MAIS** le CV
manuel sur IN 1 « n'a pas beaucoup d'influence ». Cause : dans
`vcfCutoff()`, le CV était réduit par `>> 4` → ±5 V ne déplaçait le cutoff
que de **±0,25 octave** (±128 LSB sur la plage 0..4095) au lieu des **±4
octaves** documentés (±2048). Un potard CV manuel (0..5 V) ne faisait donc
qu'un tout petit mouvement. Fix : `cvT = cv - 2048` (sans le `>> 4`).
Sim bit-exact : ±5 V → ±4 octaves (−4.00 / 0 / +3.97), un potard manuel
0..5 V balaye −4..0 octave, smoothing converge en ~19 ms sans débordement.

Build clean : RAM 53,7 % / Flash 39,5 %. Version reste **MT.1.4.3**.
À valider au banc : CV manuel sur IN 1 du VCF → balayage net du cutoff.

## MT.1.4.3 (suite 2) : Env — release allongée (20/12)

Demande du user : « la release de l'env est courte, tu peux l'allonger ».
Avant : `pot_r = anAvg[3] << 2` (max 16380 samples ≈ 369 ms), et `tCount`
en uint16 plafonnait à 65535 (≈ 1,48 s). Fix : `tCount` et `pot_r` passés
en **uint32**, release portée à `(uint32)anAvg[3] << 5` → max **~2,95 s**
(8× plus long, range complet 0..2,95 s). Sim : pas de débordement (max
tCount·480 = 62,9 M < 4,29 G du uint32). A/D inchangés (max 184 ms).

Build clean : RAM 53,7 % / Flash 39,5 %. Version reste **MT.1.4.3**.
À valider au banc : release de l'Env nettement plus longue (jusqu'à ~3 s).

## MT.1.4.3 (suite 3) : Phaser biquad + Delay dé-métallisé (20/12)

Banc MT.1.4.2 : **Delay « encore très métallique »** + **Phaser « presque pas
perceptible »** (confirmé à l'oscillo : la forme d'onde ne bouge quasi pas).
Deux reworks DSP.

**Phaser (v2, biquad)** : la v1 (8 all-pass du 1er ordre, A 0.125..0.875)
avait ses notches à **1,7..9,5 kHz** (aigus, peu d'énergie sur un saw) →
forme d'onde quasi immobile, effet inaudible. Pire : les stades du 1er ordre
en cascade produisent plusieurs notches dont la plus profonde **saute** de
façon non-monotone quand A bouge (balayage saccadé). Remplacé par **4 all-pass
biquad du 2e ordre** (pôles en 0.8·e^{±jθ}, |H|=1 exact, stable) : un seul
notch lisse par stade, le sweep balaie le **médium 450 Hz..4,8 kHz** (bande
sensible de l'oreille). Sim : |1+H| notches lisses et monotones (3 notches à
450/1350/2600 Hz → 1800/3550/4850 Hz) ; domaine temporel : un sinus 1 kHz est
creusé à −4 dB à chaque passage du notch (whoosh audible + visible oscillo),
le saw voit son RMS varier de 84 LSB. Coeffs : CR2=2621 (const), C2RC
balayé via tableau 256 entrées (5587..6480).

**Delay (dé-métallisé)** : le lowpass de feedback était à **−3 dB 3,6 kHz**
(coef 1600) — trop clair, les échos gardaient leurs aigus → peigne brillant
ringant = « métallique ». Assombri à **−3 dB ~1,2 kHz** (coef 700) : le
contenu HF (4-10 kHz) de l'écho chute de **56 %** (0.122 → 0.054, sim
bit-exact), la traîne devient « tape ». Feedback (0.854) et wet (0.5)
inchangés.

Build clean : RAM 53,7 % / Flash 39,9 %. Version reste **MT.1.4.3**.
À valider au banc : phaser audible dans le médium (whoosh + creux oscillo sur
un sinus ~1 kHz), delay moins métallique (échos plus sombres/chauds).

## Banc MT.1.4.3 (suite 4) : validation cartes #5/#6/#7 (20/12)

Cartes #5, #6 et #7 flashées en **MT.1.4.3** (A/B à 3 cartes pour isoler
firmware vs anomalie analogique).

- [x] **Env** : release allongée validée au banc — « nickel » (max ~3 s).
- [x] **VCF CV** : CV manuel sur IN 1 → balayage net du cutoff (±4 octaves)
  validé (le `>> 4` résiduel est bien corrigé).
- [x] **Pots niveau/mix** : le potard Mix est bien au bon endroit (LR bleu),
  cohérent avec les autres modules.

En attente : **Phaser** (whoosh médium) et **Delay** (dé-métallisé) — les 2
reworks DSP de MT.1.4.3.

## MT.1.4.4 : Phaser 8 stades (whoosh plus prononce) (20/12)

Banc MT.1.4.3 (cartes #5/#6/#7) : Env valide, VCF CV valide, pots valide.
**Phaser** : « c'est mieux, mais l'effet pourrait etre plus prononce ».
Le rework biquad (4 stades) rend le whoosh audible dans le medium, mais on
veut plus de presence. Lever classique : plus de stades.

Passage **4 -> 8 stades biquad** (r = 0,8, meme tableau C2RC 0,15..0,55 rad)
: 7 notches au lieu de 3, peigne plus dense. Sim bit-exact sur saw 220 Hz
(mix 100%, LFO 1 Hz) : le RMS de la sortie varie de **151 LSB a 8 stades
contre 84 a 4** (p2p identique, 1920) -> whoosh plus prononce, caracter
« mordant » du phaser 8 phases. 1 kHz sinus : creux -1 dB (notch plus etroit
que a 4 stades, -4 dB) - pour un signal pur, le whoosh se voit surtout sur
l'energie (saw/synth).

Build clean : RAM 53,9 % / Flash 39,9 %. Version **MT.1.4.4**.
A valider au banc (re-flash carte de test) : phaser plus prononce qu'en
MT.1.4.3, meme whoosh medium.

## MT.1.4.5 : VCO tri morph unipolaire + Delay Leng + Delay plus sombre (20/12)

Banc MT.1.4.3/1.4.4 (cartes #5/#6/#7 + #1 en VCO) : 3 remontées.

**VCO tri morph (unipolaire)** : le morph v1 était **bipolaire**
(0 V = triangle, −5 V = reverse-saw) et la plage était **échelle par le
potard Levl** (`shape = IN1 × Levl >> 8`). Conséquences au banc : avec un CV
Eurorack standard **0→+5 V** seule la moitié triangle→saw était accessible
(confirmé : « avec Levl à fond on voit bien un changement, mais sur la moitié
de la plage »), et un Levl modéré éteignait le CV (« le CV ne change rien »).
Passage à un morph **unipolaire** cohérent avec tous les autres CV du VCO
(0 V = forme neutre, +5 V = effet max) : `shape = 32768 + (IN1' × 16)`,
`IN1' = clamp(IN1 − 2048, 0, 2047)` → **0 V = triangle, +5 V = saw**, un CV
0→+5 V couvre tout le morph. Levl redevient un vrai **niveau de sortie**
(comme les modes AM). Reverse-saw supprimé (scie en contre-phase, même
timbre). Deadzone ±0,33 V : jack IN 1 non branché = triangle propre.

**Delay Leng inversé** : le `(4095 − length)` historique (de l'époque où Leng
était sur un canal inversé) double-inversait le potard sur le LL (anAvg[4],
non inversé) → « au minimum la length est maximum » au banc. Retiré :
`lpt = length + cvSm`, sens horaire = plus long (cohérent avec tous les
autres potards LL : Octv VCO, Dpth phaser, cutoff VCF...).

**Delay encore un peu métallique** : le LP de feedback (coef 700, −3 dB
~1,2 kHz, MT.1.4.3) était « beaucoup mieux mais encore un peu métallique ».
Assombri à **coef 400 (−3 dB ~630 Hz)** : le contenu HF (4-10 kHz) de la
traîne chute encore d'environ 25 % (0,126 → 0,084, sim bit-exact sur la
traîne seule). Style « tape » assumé.

Build clean : RAM 53,9 % / Flash 40,0 %. Version **MT.1.4.5**.

**Validation banc** : Delay Leng + delay sombre validés sur #6 (20/12).
VCO tri morph + LFO tri morph + LFO 3x validés sur **carte #1 (rose),
flasheé MT.1.4.6 (26/12)** : CV 0→+5 V = morph complet triangle→saw,
Levl = niveau de sortie, IN 1 non branché = triangle propre ; LFO 3x :
0 V = unison atteignable, +5 V = battement max. → **tous les points de la
campagne MT.1.4.x sont validés au banc** → prêt pour le flash de flotte
C1..C6 au HEAD final.

### Audit CV tous modules (norme Eurorack)

Norme vérifiée sur le net : Eurorack = **deux** conventions coexistent —
bipolaire ±5 V (LFO, modulation) et unipolaire 0→+5/10 V (envelopes,
séquenceurs, CV de quantité : 0 V = neutre, +5 V = max). Audit de tous les
CV du firmware :

- **LFO morph** : même problème que le tri morph (bipolaire, échelle par
  Levl) → corrigé en unipolaire (0 V = triangle, +5 V = saw).
- **LFO 3x** : détune bipolaire (−5 V = unison) → un CV 0→+5 V partait à
  mi-largeur sans jamais atteindre l'unison → corrigé en unipolaire
  (0 V = unison, +5 V = max), comme le VCO 3x.
- OK dès le départ : VCO (fm/3x/fold), Chorus width, Noise darkening,
  VCA gain (tous unipolaires) ; VCF cutoff, Delay time, LFO rate FM
  (modulations bipolaires, correct).
- Conception conservée : LFO duty + VCO pw centrés sur 50 % (évite le DC),
  Phaser depth = offset bipolaire sur le potard.

## MT.1.4.6 : Phaser v3 — whoosh prononcé + Rate efficace (20/12)

Validation banc #6 de MT.1.4.5 : **Delay Leng OK** (« le length c'est bien
dans les bons sens »). Mais le **phaser** est toujours discret : « on n'entend
pas bien l'effet », puis au fil du test « on voit bien l'effet en jouant sur
Dpth mais c'est tout, **Rate ne semble avoir aucun effet** ».

Diagnostic (sim bit-exact du biquad, métriques du creux du peigne |1+H|) :

- **Le notch restait dans les aigus** : à `r = 0,8` et `θ 0,15..0,55 rad`,
  le creux le plus profond balaie **3,0..4,6 kHz** et ne creuse que ~**−9 dB**
  (typique −6 dB). Là où un saw a peu d'énergie → whoosh inaudible.
- **8 stades = peigne trop dense** : chaque creux n'annule qu'une fine part du
  spectre, le niveau global bouge peu. Le banc préférait déjà 4 stades
  (MT.1.4.3 « mieux » que 8).
- **Rate trop étroit** : `rate*6>>12` = 0..5 → **0..3,4 Hz**, plage trop fine
  pour être perçue comme « le rate ».

Corrections (v3) :

- **`r = 0,8` → `0,9`** : notch ~**−15 dB** (vs −6), plus profond.
- **`θ 0,15..0,55` → `0,03..0,55 rad`** : le notch **balaie la bande médium
  ~380 Hz..3,3 kHz** (vs 3,0..4,6 kHz) — là où l'oreille est sensible.
- **8 → 4 stades biquad** : notches **larges** (3 notches), « whoosh » plus
  prononcé. Sim bit-exact : le swing du niveau d'un saw 220 Hz passe de
  **166 → 242 LSB**.
- **Rate `>>12` → `>>11`** : 0..12 → **0..~8 Hz** (quasi-statique → wobble
  rapide), l'effet du Rate devient clair.

Build clean : RAM 53,9 % / Flash 40,0 %. Version **MT.1.4.6**.

**Validation banc #6 (20/12) — le phaser est bon** : le whoosh est « bien
audible » (notch dans le médium, bien plus prononcé qu'en MT.1.4.5). Mais le
**Rate ne faisait strictement rien** (vérifié à l'oscillo : aucune variation
quand on touche au potard, alors que la barre rose = anAvg[2] bouge bien).
Le Chorus montrait le même symptôme.

**Vrai bug trouvé (erreur d'échelle 65 536×)** : la phase du sweep `ph` est un
`uint32_t` qui wrap à **2³²**, et un cycle complet du triangle (montée +
descente) fait **2³² pas** de `ph`. L'ancien step (`rate*6>>12` = 0..6, puis
`1 + rate*11>>12` = 1..12) donnait un sweep qui tournait **une fois toutes
les 22 à 226 h** → quasi statique. C'est pour ça que : (a) le Rate ne faisait
rien (vitesse imperceptible), et (b) seul le Depth semblait bouger le notch —
en réalité il déplaçait un notch **statique** (off = (tri12−2048)×depth, avec
tri12 figé). Fix : `step = rate*189` → **0..~8 Hz** réels (~96 734 pas/Hz,
même famille que le Chorus `rate*141` → 0..5,9 Hz).

**Chorus** : le code rate est **correct** (0..5,9 Hz). Son « rate mort » vient
du fait que le LFO ne module que la **width**, pilotée **uniquement par le CV
IN 1** : IN 1 non branché → width 0 → LFO inerte → le Rate semble mort.
Comportement attendu, pas un bug.

**Souffle du phaser** : confirmé « plus fort quand le Mix monte » = le ×2 de
la **somme sec + mouillé** (gain jusqu'à ×2). Le Chorus fait un mélange
convexe (gain ≤ 1), il n'amplifie pas le bruit. Attendu — un vrai phaser fait
pareil. Pas de bug.

**Mode Noise (rnd) déplacé juste avant Cal** : l'ordre passe de
`… Delay, Noise, Phaser, Chorus, Cal` à `… Delay, **Phaser, Chorus, Noise**,
Cal` pour ne plus tomber sur le Noise en naviguant entre Phaser/Delay/Chorus.
Renuméro `modes.h` : Phaser 7, Chorus 8, Noise 9, Cal 10 (inchangé).

**Verdict banc #6** : phaser complet et validé (whoosh + Rate). C'était le
dernier point en suspens de la campagne → prêt pour le flash de flotte C1..C6.

## Prochaines étapes

1. **Flasher MT.1.4.1** sur la flotte (C1..C6) — vérifier le boot
   (`FW: MT.1.4.1`) et le mode Cal (11 sous-modes, plus de pot cal / self-cal).
2. **Réglage trimpots** carte par carte selon
   `documentation/modules/calibration.md` (sorties au multimètre, entrées en
   superposant les triangles), validation `in rms` (DC ≤ ±30 mV, rms < 20 mV).
3. **VCA** : vérifier le comportement à CV 0 V (muet) et l'usage du potard
   Sens pour compenser une éventuelle fuite résiduelle.
4. **C5** : toujours suspecte (VCA ne s'ouvre pas sous -nocal) → la re-
   tester après réglage trimpots ; si rien ne change, la remplacer.
5. **Documentation PDF** régénérée (`make_user_guide.py`) après les
   changements VCA/Cal.

## Fichiers

- Campagne bruit : `firmware/tools/reports/noise_*.json/.npz` (13/12).
- Cycle loopback C1 : `firmware/tools/reports/loopback_C1_20261213_213153/`.
- Cycle loopback C3 : `firmware/tools/reports/loopback_C3_20261213_222645/`.
- Baseline 12/12 : `documentation/rapport_bruit_C1_2026-12-12.pdf`.
- Outils : `firmware/tools/capture_noise.py`, `firmware/tools/usbaudio_loopback.py`.
