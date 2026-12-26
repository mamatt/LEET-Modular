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

- **HEAD final** : `72b311c` (MT.1.4.6).
- **Campagne MT.1.4.x : TOUS LES POINTS VALIDÉS AU BANC** (26/12).
- **Flash de flotte C1..C6 TERMINÉ + IN/OUT vérifiés** (26/12) : toutes les
  cartes #1..#6 sont en **MT.1.4.6**.
  - #1 rose, #2 noir, #3 blanc, #4 verte, #6 vert pomme : IN/OUT **OK**.
  - #5 rouge : OUT + IN 0 OK, **IN 1 offset −5 V** (hardware).
- **Hors flotte C1..C6** : #8 bleu, #9 gris, #10 jaune flashées MT.1.4.6
  (26/12). #8 + #9 IN/OUT OK ; #10 à vérifier.
- **Cartes défectueuses (à traiter à la fin)** : #5 (IN 1 offset −5 V) et
  #7 rose saumon (pot UR court-circuité — flashée MT.1.4.6 le 26/12, en
  debug hardware).
- **Suite** : trim-pots par carte (`modules/calibration.md`) → `in rms` →
  rapport PDF par carte.

## Défauts hardware

- **Carte #7 (rose saumon)** : potard **rose (UR) HS — wiper ouvert**.
  Flashée **MT.1.4.6** (26/12). Diagnostic (26/12, ohmmètre sans alim) :
  piste intacte (**2,5 kΩ** entre les 2 externes) mais **wiper ouvert**
  (**50–60 MΩ** vers les externes = fin de course du multimètre) → le
  frottoir ne touche plus la piste (usure interne du pot). Sous tension le
  wiper flottant donnait 0,9–1,1 V (fuite/biais ADC, pas un vrai balayage).
  Liaison PA6↔wiper OK, pas de pont PA6/PA7, rails alimentés (0 V + 3,3 V)
  → ce n'est ni la carte ni une soudure : **potard à remplacer** (2,5 kΩ,
  même taper/gabarit). Impact : le canal `anAvg[2]` (UR) ne bouge pas →
  Rate (Phaser/Chorus), fine (VCO/LFO) inopérants jusqu'au remplacement.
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
