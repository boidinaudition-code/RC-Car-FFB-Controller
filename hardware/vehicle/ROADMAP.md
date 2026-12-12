# Roadmap mécanique véhicule — V0.4 vidéo + V0.5 commande

Statut au 12/12/2026 : CAO numérique disponible dans les packs du propriétaire; rapports archivés. Cette roadmap est distincte de celle du volant et des 24 tickets Hermes; aucune modification de dépendances ni de contrat v4.

| Porte | État | Critère de sortie |
|---|---|---|
| RV0 — Identification et sources | Documenté | Rustler 4X4 6723 d'après éclatés; vérifier variantes du véhicule réel, ESC, servo, carte S3 et buck |
| RV1 — Géométrie locale | Numérique : 126/126 + 148/148 | Rapports V0.4/V0.5; repères indépendants, limites consignées |
| RV2 — Ancrages conjoints | Ouverte | Présenter 01_gabarit_avant_4pts et 01_gabarit_interface_44 simultanément, vérifier fixation positive, engagement des vis, absence de contact direction et transmission sur toute la course; si échec relever les points et réviser |
| RV3 — Encombrement | Ouverte | Socle 02 et gabarit 05 de V0.5, carrosserie, changement batterie, câble USB, débattements; choisir caméra H40/H55, entraxe 20/25 réels |
| RV4 — Fabrication et assemblage | Ouverte | Tranchage/coupons, vis et isolants contrôlés, retenue câbles/condensateurs, accès arrêt NC/LED/coupure traction, inspection fissures et délaminage |
| RV5 — Électrique et thermique | Ouverte | Contrôles BOARD_PROFILE et wiring; tension logique sous charge, vidéo indépendante qualifiée, températures buck/ESP/VTX/ESC sous carrosserie au repos et en roulage contrôlé, EMI/RF, aucun reset |
| RV6 — Calibration et dynamique | Ouverte | Repère IMU et signe des axes, montage rigide, bras de levier, essais vibration et rétention, défauts de liaison et arrêt selon plan de test |
| RV7 — Validation propriétaire | Ouverte | Preuves réelles (date, matériel, mesures, photos, SHA, anomalies et décision), requalification après toute correction; ne remplace pas les gates DEV-08/21/22/23 |

Procéder accu débranché et moteur déconnecté pour les contrôles d'ajustement; aucun roulage avant les portes matérielles et logicielles applicables. Les mesures d'intégration doivent être jointes au dossier de preuves concerné, et les rapports numériques ne peuvent pas fermer les portes physiques.

Rattachement Hermes : RV2–RV5 préalables et RV6 banc relèvent des preuves DEV-21 et de la revue DEV-22 (G3) avant roulage. Les essais dynamiques autorisés de RV5/RV6 relèvent de DEV-23 (G4), puis clôture RV7 par le propriétaire ; DEV-24 archive. RV7 n'est pas un préalable aux essais dynamiques qu'elle valide.
