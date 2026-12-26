# Flotte — cartes LEET-Modular

Référence physique des cartes : numéro ↔ **couleur de la façade**, pour les
reconnaître une fois montées dans le rack.

## Couleurs des façades

| Carte | Couleur façade | Carte | Couleur façade |
|-------|----------------|-------|----------------|
| 1 | rose | 6 | vert pomme |
| 2 | noir | 7 | rose saumon |
| 3 | blanc | 8 | bleu |
| 4 | verte | 9 | gris |
| 5 | rouge | 10 | jaune |

> À mettre à jour au fil de la campagne : firmware flashé, état (validée /
> suspecte), position dans le rack, trim-pots.

## Statut (campaign MT.1.4.x, 20/12)

- **HEAD final** : `76cf85d` (MT.1.4.6).
- **Campagne MT.1.4.x : TOUS LES POINTS VALIDÉS AU BANC** (26/12) → prêt pour
  le flash de flotte.
- Carte #1 (rose) : **MT.1.4.6** — carte VCO de test, VCO tri morph + LFO
  morph/3x validés.
- Carte #6 (vert pomme) : **MT.1.4.6** — carte de test, phaser + Delay + pots
  validés au banc.
- Cartes #5 (rouge) / #7 (rose saumon) : MT.1.4.3 (à re-flasher au HEAD final).
- Flash de flotte C1..C6 à faire **une seule fois** au HEAD final, puis
  trim-pots par carte (`modules/calibration.md`) → `in rms` → rapport PDF par
  carte. **C5 (rouge) reste le plus suspect.**

## Défauts hardware

- **Carte #7 (rose saumon)** : potard **rose (UR)** **court-circuité** —
  valeur lue figée (le pot ne varie pas). À investiguer au banc (soudure /
  piste / potard HS). Impact : le canal `anAvg[2]` (UR) ne bouge pas sur cette
  carte → Rate (Phaser/Chorus), fine (VCO/LFO) etc. inopérants jusqu'à repair.
- **Carte à identifier** : un **IN ou un OUT mort** (à retrouver laquelle).
  Diagnostic par dichotomie :
  - **IN** : mode **Cal → rms** (DAC silencieux, affiche `IN0 rms/DC` +
    `IN1 rms/DC`). Brancher un signal sur IN 0 / IN 1 : celui qui reste à
    ~0 mV = l'IN mort (PA0 / PA3 / jack / ADC).
  - **OUT** : mode **Noise** (génère du blanc en interne, pas d'entrée
    nécessaire), level à fond → écouter jack 7 (OUT 0) et jack 8 (OUT 1) :
    le jack silencieux = l'OUT mort. Aucun = 2 OUT / DAC / alim.
