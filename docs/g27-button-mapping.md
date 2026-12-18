# Mappage des boutons G29 — Proposition v1.0 (18/12/2026)

> **STATUT : PROPOSITION SOUMISE AU PROPRIÉTAIRE — NON ACTIVÉE**
>
> Ce mappage est un candidat non qualifié. Il remplace la spécification DFGT (dashboard.md §Commandes DFGT).
> Activation conditionnelle à : capture physique des rapports HID (DEV-08/G1), validation accessibilité,
> revue indépendante et accord explicite du propriétaire avant levée des interverrouillages.
>
> Les offsets et masques exacts sont des hypothèses documentaires (voir docs/g27-migration.md).

---

## Inventaire des boutons G29

### Volant (boutons + D-pad + 2 palettes + molette rouge)

**Correction 18/12/2026 :** Contrairement à une hypothèse historique erronée, **le G29 possède bien une molette rouge crantée avec bouton central** (en façade droite). Le G29 ne dispose pas de bouton GT central (remplacé par le bouton PS). Le mapping HID exact des 25 bits de boutons et des crans de la molette reste à qualifier physiquement (voir `docs/bench-validation-2026-12-18.md`).

| ID logique | Libellé physique | Position              | Note                                     |
|-----------:|------------------|-----------------------|------------------------------------------|
| 0          | Croix (×)        | Bas droit volant       | Bouton « Enter / Valider »               |
| 1          | Rond (○)         | Droite volant          | Bouton « Retour / Annulation »           |
| 2          | Carré (□)        | Gauche volant          | Bouton « FFB OFF »                       |
| 3          | Triangle (△)     | Haut droit volant      | Bouton « Accueil »                       |
| 4          | R2               | Gâchette haute droite  | Incrémenter valeur en édition            |
| 5          | L2               | Gâchette haute gauche  | Décrémenter valeur en édition            |
| 6          | R3               | Bouton droit milieu    | Réservé / inactif MVP                    |
| 7          | L3               | Bouton gauche milieu   | Réservé / inactif MVP                    |
| 8          | Select           | Gauche basse           | DÉSARMEMENT IMMÉDIAT                     |
| 9          | Start            | Droite basse           | ARMEMENT volontaire (maintien ~1 s)      |
| 10         | PS / Logo        | Centre bas volant      | STOP PRIORITAIRE (maintien ~1 s)         |
| hat        | D-pad            | Gauche bas volant      | Navigation pages (gauche/droite)         |
|            |                  |                        | Sélection lignes (haut/bas)              |
| paddle_L   | Palette gauche   | Arrière gauche volant  | INACTIF MVP                              |
| paddle_R   | Palette droite   | Arrière droite volant  | INACTIF MVP                              |

> **Hypothèse à valider (DEV-08) :** numérotation des boutons dans le rapport HID, ordre exact,
> accès physique en position de conduite normale.

### Levier de vitesses (4 boutons sur le dessus)

| ID logique | Libellé    | Proposé                                        |
|-----------:|------------|------------------------------------------------|
| S1         | Bouton 1   | Diagnostic axes bruts / mode debug (désarmé)   |
| S2         | Bouton 2   | Réservé / inactif MVP                          |
| S3         | Bouton 3   | Réservé / inactif MVP                          |
| S4         | Bouton 4   | Réservé / inactif MVP                          |

Aucun bouton du levier n'active de commande de sécurité ni de traction dans le MVP.

---

## Tableau de mappage fonctionnel

### Commandes critiques (toutes pages, indépendant de la navigation)

| Fonction              | Bouton G29     | Comportement                                                | Equiv. DFGT |
|-----------------------|----------------|-------------------------------------------------------------|-------------|
| **STOP prioritaire**  | PS (maintien ~1 s) | Arrêt immédiat, FFB nul, FAILSAFE. Maintien requis pour éviter actionnement accidentel. | GT centre |
| **DÉSARMEMENT**       | Select         | DISARM immédiat, sans délai                                 | SELECT      |
| **FFB OFF**           | Carré (□)      | Désactive le FFB (unidirectionnel). Réactivation désarmé.   | Carré (□)   |

> **Note sécurité :** Select et Carré sont déclenchés sur front avant (relâchement), sans délai.
> PS/STOP est déclenché sur maintien ≥ 1 000 ms ET relâchement pour éviter les fausses activations.
> En cas de doute sur le maintien, le STOP reste disponible via l'arrêt physique d'alimentation.

### Navigation et édition

| Fonction                        | Bouton G29        | Restriction                                        |
|---------------------------------|-------------------|---------------------------------------------------|
| Cycle pages (gauche/droite)     | D-pad ←/→         | Armé NORMAL : Conduite ↔ Rapides ↔ Télémétrie     |
| Sélection ligne (haut/bas)      | D-pad ↑/↓         | Bloqué en mode édition                             |
| Valider / Accès réglages        | Croix (×)         | Enter : ouvrir, confirmer, démarrer calibration    |
| Retour / Annuler                | Rond (○)          | Annule le brouillon, remonte d'un niveau           |
| Accueil immédiat                | Triangle (△)      | Retourne à la page Conduite sans sauvegarder       |
| Incrémenter valeur (+5 pts)     | R2                | Mode édition uniquement ; hausse armée qualifiée   |
| Décrémenter valeur (−5 pts)     | L2                | Mode édition et page Conduite (gain direct ↓)      |

**Note vs DFGT :** le G29 possède bien une molette rouge crantée avec bouton central (à qualifier sous `diag-g29`) ; R2/L2 restent disponibles en alternative si besoin.

### Armement

| Fonction                       | Bouton G29          | Comportement                                              |
|--------------------------------|---------------------|-----------------------------------------------------------|
| ARM volontaire                 | Start (maintien ~1 s) | Déclenchement au relâchement après ≥ 1 000 ms maintenu. Interverrouillages complets (neutre 500 ms, santé, page Conduite). |
| Mode dégradé (DEGRADED_CYD)    | PS court + Select   | Séquence après STOP et conditions v4 satisfaites. À qualifier avant activation. |

---

## Accessibilité en position de conduite

> **À valider physiquement (DEV-08) :** cette analyse est documentaire et prévisionnelle.

| Commande         | Accessibilité estimée                | Risque                                   |
|------------------|--------------------------------------|------------------------------------------|
| Select (DISARM)  | Pouce gauche, bonne accessibilité    | Faible — bouton dédié, position standard |
| PS (STOP)        | Pouces, centre bas volant            | Maintien ~1 s requis = protection suffisante |
| Carré (FFB OFF)  | Pouce gauche, accessible             | Faible                                   |
| D-pad            | Pouce gauche, accessible             | Standard                                 |
| Croix / Rond     | Pouce droit, accessible              | Standard                                 |
| R2/L2 (édition)  | Index/majeur droite et gauche        | Réglage uniquement désarmé/qualifié      |
| Palettes         | Index gauche/droite                  | INACTIVES — aucun risque                 |

---

## Différences avec DFGT — impacts sur le code

| Feature DFGT              | Équivalent G29                    | Action code requise                                   |
|---------------------------|-----------------------------------|-------------------------------------------------------|
| Molette rouge (incrément) | R2 / L2                           | Remplacer la logique `wheel_delta` par événements R2/L2 |
| GT (centre, STOP)         | PS (maintien ~1 s)                | Remplacer `kBtnStop` par `kBtnPS` avec timer maintien  |
| Enter (pression molette)  | Croix (×)                         | Remplacer `kBtnEnter`                                 |
| Palettes inactives        | Palettes inactives                | Pas de changement                                     |
| Embrayage absent (DFGT)   | Embrayage G29 (3e pédale)         | Lire embrayage → diagnostic uniquement, pas de traction |
| Sans levier (DFGT)        | Levier de vitesses G29            | Lire position levier → diagnostic uniquement, MVP     |

---

## Schéma ASCII du volant G29

```
         ┌─────────────────────────────┐
    _____|                             |_____
   /                                         \
  /   ┌────┐  △  ┌────────────┐  △  ┌────┐   \
 |    |    |─────|            |─────|    |    |
 |    | L2 |     |  Logo/PS   |     | R2 |    |
 |    |    |─────|   (STOP)   |─────|    |    |
 |    └────┘     └────────────┘     └────┘    |
 |                                             |
 |  ◄  ▲  ►     □  △    ×  ○    Select Start  |
 |     ▼         (Carré)(△) (×) (○)           |
 |   D-pad    L3           R3                  |
  \                                           /
   \                                         /
    \_____                             _____/
          |      paddle_L paddle_R    |
          |          |       |        |
          └──────────┘       └────────┘
```

> Les positions relatives sont indicatives. Le layout réel est à confirmer sur matériel (DEV-08).

---

## Schéma ASCII du levier de vitesses G29

```
         ┌──────────┐
         |  [S1][S2] |   <- 4 boutons sur le dessus
         |  [S3][S4] |
         |           |
         |  1  2  3  |
         |  4  5  6  |
         |     R     |
         └──────────┘
```

Positions levier : 1..6, R (marche arrière, NON UTILISÉE dans le MVP).

---

## Questions pour le propriétaire

> **QCM d'approbation requis avant activation (DEV-08/15)**

1. **Bouton STOP (PS)** : Le maintien ~1 s vous convient-il pour éviter les activations accidentelles, ou préférez-vous L2+R2 simultanés (moins risqué mais moins intuitif) ?
   - A) PS maintenu ~1 s ← recommandé
   - B) L2+R2 simultanés ~1 s
   - C) Les deux (redondance)

2. **Remplaçant de la molette rouge** : R2/L2 (gâchettes) pour incrémenter/décrémenter les valeurs d'édition vous convient-il ?
   - A) R2/L2 (gâchettes) ← recommandé
   - B) L3/R3 (clics des joysticks)
   - C) Autre proposition ?

3. **Bouton mode dégradé (DEGRADED_CYD)** : La séquence PS court + Select est-elle acceptée, ou souhaitez-vous un bouton dédié sur le levier ?
   - A) PS court + Select ← recommandé  
   - B) Bouton S1 sur levier
   - C) À décider après qualification G1

4. **Levier de vitesses — bouton S1** : Ouvrir un écran de diagnostic axes bruts via S1 vous semble-t-il utile en phase de validation ?
   - A) Oui, S1 → page diagnostic ← recommandé
   - B) Non, S1 inactif MVP
   - C) À décider

---

## Preuves requises avant activation

- [ ] DEV-08 (G1) : capture physique des rapports HID G29 avec positions de tous les boutons
- [ ] Vérification accessibilité PS, Select, Carré en position de conduite normale
- [ ] Validation numérotation exacte des boutons dans le rapport HID
- [ ] Accord propriétaire explicite sur ce document ou une version révisée
- [ ] Revue indépendante si Select/PS changent de position par rapport au DFGT

---

## Références documentaires

| Source | Pertinence | Licence |
|--------|-----------|---------|
| `hid-lg4ff.c` (kernel Linux) | Protocole Logitech G29 | GPL v2 — aucune copie, faits réimplémentés |
| `new-lg4ff` (berarma) | Boutons G29, layout rapport | GPL v2 — même règle |
| `lgff_wheel_adapter` (sonik-br) | Mappage pratique G29 | MIT / voir repo |
| `LogiWheelHost` (botsofcog) | Transport USB S3 | MIT |
| `docs/g27-migration.md` | Spécification migration propriétaire | — |
