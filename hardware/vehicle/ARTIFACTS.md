# Inventaire de publication

Les notices et rapports originaux V0.4/V0.5 sont présents dans Git. Les packs complets (références SHA256 dans [README](README.md)) ont été remis au propriétaire. Les fichiers binaires STL, PNG, ZIP et les sources Python locales ne sont pas encore transférés dans Git par cette publication documentaire. Aucun fichier tiers original n'est redistribué. Les STEP d'assemblage ci-dessous ont été transférés et leurs SHA Git comparés aux originaux locaux; les STEP individuels restent à compléter; ne pas confondre inventaire des packs et arborescence Git.

| Pack | Exports locaux |
|---|---|
| V0.4 | 11 STEP pièces, 11 STL, 2 STEP assemblages H40/H55, generate.py, measure.py, render.py, aperçu PNG, README, rapports |
| V0.5 | 5 STEP pièces, 5 STL, 2 STEP assemblages, generate.py, render.py, aperçu PNG, README, rapport |

Le rapport de V0.5 référence le SHA256 de l'OBJ source (1e24f812ed60ca4181cae7ff5a716f0772b4ddea0a6996b91751544897110b9a); il doit être fourni localement pour régénérer et répéter les contrôles. Les sources originales V0.4 sont identifiées par SHA256 dans measurements.json.

## Assemblages STEP effectivement présents

- [00_assemblage_avant_H40.step](v0.4/00_assemblage_avant_H40.step) — blob Git f7b8529390b3966f01b878806526909a47c7a883
- [00_assemblage_avant_H55.step](v0.4/00_assemblage_avant_H55.step) — blob Git 9ff08cf8efa7c1638ac176fb90ae968408e84c88
- [00_assemblage_commande.step](v0.5/00_assemblage_commande.step) — blob Git 035a668f01633501724d1b2298fe16cf34a2e604
- [00_implantation_ouverte.step](v0.5/00_implantation_ouverte.step) — blob Git fa8ce7118d79fb13ee6c866c8af01d80f4eeea19

## Manifeste contrôlé
[artifacts-manifest.json](artifacts-manifest.json) sépare exports attendus et fichiers présents. Les archives originales n'ont pas été retrouvées lors de la correction du 12/12 ; ne pas inventer les STEP/STL/scripts, empreintes ou versions des dépendances. Leur récupération, vérification SHA256, inspection des licences et publication restent nécessaires avant transfert fabrication. Le contrôle CI signale le statut partiel sans bloquer la préparation logicielle.
