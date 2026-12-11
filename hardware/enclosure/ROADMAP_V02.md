# Roadmap de refonte DFGT V0.2 — exécution numérique

Base : prototype V0.1, sources CAO et rendus. Le modèle Logitech demeure approximatif, sans nouvelles mesures utilisateur.

| Étape | Action | Résultat |
|---|---|---|
| R01 | Audit V0.1 | Mât encombrant, écran décentré, largeur 144 mm |
| R02 | Réorganisation électronique | CYD centré, ESP32-S3 à l'arrière |
| R03 | Refonte coque | 118 × 76 × 47,5 mm hors casquette ; 55,5 mm profondeur maximale |
| R04 | Refonte support | Pied arrière imprimable 201,9 mm, bras réglable ±20 mm ; ancrage indépendant au bureau |
| R05 | Câbles et ventilation | Sortie arrière 22 × 25 mm, passages de liens, ouvertures de ventilation |
| R06 | Audit CAO | Intersections corrigées ; aucune intersection volumique dans les paires et configurations testées, seuil 0,001 mm³. Chemins des quatre vis M5 contrôlés aux trois hauteurs. |
| R07 | Ergonomie | Visibilité de 9 points simulée sur modèle approximatif, à 500 mm devant origine, hauteur yeux 300–450 mm ; position haute dégagée aux quatre hauteurs testées |
| R08 | Livrables | Neuf STEP réimportés avec solides valides, cinq pièces imprimables, quatre rendus, sources et rapport de validation |
| R09 | Validation physique | Non réalisée : montage, essais rigidité, vibrations, visibilité, thermique et radio requis avant utilisation FFB |

## Décisions et limites

La fixation directe sur le capot n'est pas retenue faute de cotes fiables. Le support doit être mécaniquement immobilisé au bureau ; il reste visible sous certains angles. Le boîtier est plus étroit et plus bas, mais plus profond de 5 mm hors casquette pour loger les cartes superposées. Les câbles sortent à l'arrière, sans cache intégral ; adaptateur OTG rigide non validé, prévoir des fiches souples courtes. Aucune mesure, impression, validation de charge, essai RF ou FFB réel n'a été exécuté.

Le pack DFGT_CAO_V02.zip (STEP, sources CadQuery, rendus, notice et validation JSON) a été remis dans la conversation. Les fichiers binaires ne sont pas présents dans ce dépôt. La roadmap de référence demeure [ROADMAP.md](ROADMAP.md).
