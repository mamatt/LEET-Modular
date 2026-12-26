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

- **HEAD final** : `e2faab1` (MT.1.4.6).
- **Campagne MT.1.4.x : TOUS LES POINTS VALIDÉS AU BANC** (26/12).
- **Flash de flotte C1..C6 TERMINÉ** (26/12) : toutes les cartes #1..#6 sont
  en **MT.1.4.6** (`e2faab1`), IN/OUT vérifiés au fil.
  - #1 rose, #2 noir, #3 blanc, #4 verte : flashées + testées OK.
  - #5 rouge : flashée (la plus suspecte — à confirmer au banc).
  - #6 vert pomme : carte de test (phaser + Delay + pots validés).
- Carte #7 (rose saumon) : **écartée** (pot UR court-circuité), reste en
  MT.1.4.3.
- **Suite** : trim-pots par carte (`modules/calibration.md`) → `in rms` →
  rapport PDF par carte. **C5 (rouge) reste le plus suspect** — à confirmer.

## Défauts hardware

- **Carte #7 (rose saumon)** : potard **rose (UR)** **court-circuité** —
  valeur lue figée (le pot ne varie pas). À investiguer au banc (soudure /
  piste / potard HS). Impact : le canal `anAvg[2]` (UR) ne bouge pas sur cette
  carte → Rate (Phaser/Chorus), fine (VCO/LFO) etc. inopérants jusqu'à repair.
- **Carte #5 (rouge)** : **IN 1 décalé de −5 V** (0 V branché → lit −5 V ;
  +5 V branché → lit 0 V). IN 0 et les 2 OUT sont OK → le défaut est sur
  l'**étage d'entrée IN 1** (réseau diviseur/offset entre le jack et PA3),
  pas l'ADC (IN 0 + pots OK) ni le firmware. **C'est la carte « IN qui ne
  marche pas » identifiée. À réparer en hardware** (vérifier les résistances
  du réseau d'entrée IN 1 : diviseur + résistance de centrage). Mesure :
  jack IN 1 **non branché**, tension sur la pin PA3 → devrait être au milieu
  (~1,65 V pour ADC 3,3 V) ; un écart = réseau d'offset HS.
  - Impact : tous les CV sur IN 1 (depth/width/morph/FM…) lisent −5 V de
    moins → les CV unipolaires 0→+5 V arrivent en −5→0 V (neutre inaccessible).
