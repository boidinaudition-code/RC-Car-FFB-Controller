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
Récupérer les archives V0.4/V0.5, vérifier SHA256 et licences, publier 16 STEP pièces, 16 STL, scripts et dépendances réellement utilisés. Mesurer l'implantation et réaliser les essais physiques avec le propriétaire. Revue indépendante DEV-02 avant S1 ; aucune fusion critique sans revue indépendante applicable. Aucun agent lancé, aucune preuve physique créée, aucun changement wire V4 ou plafond.
