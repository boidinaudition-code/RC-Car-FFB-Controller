# Correctifs de cohérence — 12/12/2026

Base auditée : 4b9e3f36db9b58bf1488025cc8cdfca7b5e73dd1. Préflight de cette base : https://github.com/boidinaudition-code/RC-Car-FFB-Controller/actions/runs/48946407245 (success). Ce résultat est historique, pas la preuve du présent correctif ; vérifier le run lié au SHA de la branche/PR et de main avant dispatch.

## Appliqué dans cette révision
- Navigation ARMED NORMAL : Conduite, Rapides, Télémétrie ; FFB avancé/Système interdits, aucune navigation dégradée. Maquettes historiques signalées.
- Référence abstraite : gains distincts par profil, snapshot des réglages représentés vérifié, DIRTY/SAVE_FAILED empêchent ARM, huit nouveaux scénarios. Ne constitue pas un codec NVS, test firmware ou qualification HIL.
- Rattachement des preuves RV2–RV7 aux critères et lectures Hermes, séparation banc/roulage, aucune modification des 24 cartes/49 liens/portes humaines.
- Déport IMU à mesurer et traces de rotation ; aucun changement d'algorithme ni compensation automatique.
- BOM consolidée avec indicateur/antenne conditionnels, pas de prix ni choix de matériel inventés.
- Manifeste CAO et contrôles CI ; les exports originaux absents restent explicitement manquants.

## Restant ouvert
La récupération et la publication des archives sont traitées dans la suite ci-dessous. Conserver les attributions et les limites de provenance ; le verrou exact des dépendances de création n'est pas fourni. Mesurer l'implantation et réaliser les essais physiques avec le propriétaire. Revue indépendante DEV-02 avant S1 ; aucune fusion critique sans revue indépendante applicable. Aucun agent lancé, aucune preuve physique créée, aucun changement wire V4 ou plafond.

## Suite — archives récupérées
Les deux archives remises correspondent aux SHA256 historiques. Contrôles de réimport 20/20 STEP, 16/16 STL monoblocs fermés, syntaxe Python 5/5 et PNG 2/2 ; voir [preuves](reviews/vehicle-archives-2026-12-12.json). Le [manifeste](../hardware/vehicle/artifacts-manifest.json) décrit 46 fichiers et leurs empreintes, hors notices Git. L'import des octets originaux est prévu par un outil local vérifiant toutes les empreintes, sans régénération. La disponibilité réelle reste indiquée par le manifeste. La CI du commit d26cf84cc117a421cfaf7c48f5467279c0f20b35 est verte (run 48949757203), ce résultat ne vaut pas pour les commits suivants. Les portes physiques et la revue indépendante restent ouvertes.

## Publication complète
Les 39 exports absents (16 STEP individuels, 16 STL, 5 scripts, 2 PNG) ont été transférés sans conversion et les SHA des blobs Git sont identiques aux originaux locaux. Avec les 4 assemblages et 3 rapports existants, le manifeste contient 46 fichiers, statut complete_publication. Les notices actualisées sont conservées. Les sources tierces nécessaires à une régénération exhaustive ne sont pas incluses. Le préflight au SHA de ce commit reste à vérifier dans Actions ; aucune validation physique ou revue indépendante revendiquée.
