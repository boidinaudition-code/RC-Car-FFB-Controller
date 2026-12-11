# Roadmap mécanique — boîtier DFGT V0.7

**V0.7 — conception approuvée par le propriétaire le 11 décembre 2026 ; prototype numérique, validation physique non réalisée.**

Boîtier compact 104 × 64 × 33,5 mm (38,5 mm avec casquette), CYD 86 × 50 mm et ESP32-S3 N16R8 superposés, écran bas incliné de 20°, support U fixe monobloc (89 × 24,5 × 17,146 mm) à deux appuis espacés de 72 mm et patins TPU 20 × 18 × 3 mm. Connecteur d'antenne externe arrière bas : passage Ø6,5 mm, lamage Ø12 mm, assise 1,5 mm, référence réelle à confirmer. Sans coulisse ni perçage du Logitech. Deux vis M4 de fixation du boîtier au support et retenue positive par sangles obligatoire.

## Avancement

| Phase | État | Preuve / suite |
|---|---|---|
| M0 — Références | Réalisé | [Photos et documentation](references/README.md) |
| M1 — Dimensions documentaires | Provisoire | Cotes nominales et estimations ; aucun relevé physique imposé au propriétaire pour la CAO |
| M2 — Modèle DFGT | Réalisé, indicatif | [Implantation](v0.7/07_implantation_indicative.step), modèle non coté |
| M3 — Composants électroniques | Réalisé, indicatif | [Assemblage](v0.7/00_boitier_assemblage.step), enveloppes nominales |
| M4 — Design | Approuvé | Choix utilisateur V0.7 le 11/12/2026 |
| M5 — Support | Réalisé numériquement | U fixe, deux patins, passages de sangle |
| M6 — Coque et façade | Réalisé numériquement | CAO compacte et passage d'antenne externe |
| M7 — Audit CAO | Réalisé sur modèle | [Rapport](v0.7/validation.json), limites explicites |
| M8 — Prototypage | À faire | Imprimer support et patins puis vérifier montage, coupon SMA et boîtier |
| M9 — Essais | À faire | Contrôles hors tension puis essais thermiques, radio, FFB sur banc et vibrations |
| M10 — Validation finale | Bloquée par M8/M9 | Publication mécanique définitive après preuves physiques |

## Portes avant utilisation

H1/H2 : données documentaires suffisantes pour prototype mais non pour garantir l'ajustement ; vérifier le support et les patins, zones fixes et retenue positive sans perçage. H3 : vérifier montage complet, accès connectique, vis, dégagement des mains/palettes et course, ventilation, montage antenne/coaxial. H4 : après H3 et validation électrique DEV-08, tests volant seul, véhicule non armé, couple faible, coupure immédiatement accessible, température 30 min, stabilité et radio. Documenter les anomalies et les corriger ; pas de roulage autorisé par cette seule roadmap.

Modèle du DFGT approximatif, enveloppes électroniques nominales. Les contrôles numériques précédents ont validé les solides et les paires testées, pas le montage réel : vérifier ajustement, ventilation, accès USB/OTG et écrou d'antenne, passage du coaxial, débattement des commandes et mains, visibilité et retenue mécanique. Aucun FFB avant validation mécanique et électrique ; essais thermiques, vibratoires et RF encore à réaliser.

## Historique

[Refonte V0.2](ROADMAP_V02.md) · [Roadmap exécutée V0.7](v0.7/ROADMAP.md) · [Notice V0.7](v0.7/README.md).

<details>
<summary>Roadmap initiale et protocoles détaillés (historique)</summary>

# Roadmap mécanique — boîtier d'instrumentation DFGT

Version de planification 0.1 — 11 décembre 2026. Aucune CAO ni validation physique réalisée par cette roadmap.

## Objectif et périmètre
Boîtier imprimé 3D dédié au Logitech Driving Force GT E-X5C19, intégrant le CYD 2,8 pouces paysage et l'ESP32-S3 N16R8 double USB-C de la station autonome, avec accès USB-UART, USB natif/OTG, alimentation 5 V et liaison UART CYD. Le bloc Logitech 24 V reste indépendant. Hors périmètre : boîtier véhicule, modification interne du DFGT, Raspberry Pi, caméra Caddx. Sources : [cahier des charges](README.md), [photos](references/README.md), [profil carte](../BOARD_PROFILE.md), [roadmap logicielle](../../docs/ROADMAP.md).

## Cibles provisoires (non cotées sur le matériel)
- Enveloppe 110 × 70 × 35–45 mm ; écran paysage, inclinaison 15–25° vers pilote, casquette 8–12 mm, arêtes R3–R6.
- CYD nominal 86 × 50 mm, zone active 57,6 × 43,2 mm, fenêtre de départ 58,5 × 44,1 mm ; entraxes et décalages à mesurer. Aucun effort sur verre/nappe.
- PETG noir mat, paroi 2–2,4 mm, 3–4 périmètres, couche 0,2 mm, 20–30 % remplissage. Jeux initiaux 0,3–0,5 mm par côté à valider avec coupons. Inserts M3 et vis démontables ; patins TPU.
- Trois sous-ensembles : support spécifique DFGT, coque électronique, façade/casquette démontable. Pont centré sur l'axe de la couronne avec pieds réglables et retenue mécanique ; ancrage au bureau comme solution de repli si les zones d'appui sont insuffisantes.
- Pas de perçage/collage permanent, de contact avec une pièce mobile, d'appui sur les molettes, ni d'obstruction des aérations. Marge initiale ≥15 mm à toute pièce mobile, à augmenter pour mains/palettes et auto-calibration FFB. Alimentation et coupure du couple accessibles.

## Organisation et dépendances
Chaque phase a une branche mec/Mxx-description, un livrable versionné, des critères d'acceptation et des preuves. Les phases M2 et M3 peuvent être conduites en parallèle après M1. M4 peut démarrer conceptuellement dès M0 mais sa validation dépend des volumes M2/M3. Les preuves physiques sont apportées par le propriétaire ; un agent ne doit pas les inventer. Les critères non atteints bloquent la phase suivante.

| ID | Travail | Dépendances | Livrable / critère de sortie |
|---|---|---|---|
| M0 | Analyser photos, zones fixes, reliefs, aérations, obstacles, repère XYZ centré sur la couronne | — | Carte zones autorisées/interdites, hypothèses explicitement marquées ; photos non cotées |
| M1 | Relever dimensions physiques DFGT, CYD, S3, adaptateur OTG et câbles branchés | M0 | Tableau de cotes et photos avec règle dans même plan ; porte H1 |
| M2 | Modèle simplifié DFGT : capot, couronne, molettes, levier, enveloppes mobiles et ventilation | M1 | STEP et source paramétrique ; cohérence avec cotes M1, pas de détails inventés |
| M3 | Modèles CAO PCB, perçages, hauteurs, ports et câbles, zones d'exclusion antenne | M1 | STEP des composants ; connecteurs branchés, accès flash/reset, aucune collision |
| M4 | Trois concepts : profilé intégré, sportif, compact ; comparer ergonomie, encombrement, maintien, impression | M2, M3 | Rendus face/profils/arrière, choix du propriétaire avant détail |
| M5 | Pont démontable, pieds réglables/patins TPU, retenue mécanique ou fixation bureau | M2, M4 | Gabarit carton et coupon support ; porte H2 ; aucun appui sur évents ou molettes |
| M6 | Façade, casquette, coque, entretoises, inserts, accès USB, passages de câble, ventilation, antenne | M3, M4, M5 | Assemblage V1 et nomenclature provisoire ; montage possible sans solliciter verre/PCB |
| M7 | Audit CAO : collisions, tolérances, vis, résistance, impression et maintenance | M6 | Rapport de revue et correctifs ; volumes d'exclusion vérifiés, vis sans contact PCB |
| M8 | Imprimer coupons de jeux/inserts, support, puis prototype complet | M7 | Réglages d'impression et prototype V1 ; porte H3 |
| M9 | Essais ergonomiques, thermiques, radio, FFB et vibrations ; corrections/retest | M8 | Preuves avant/après, aucune gêne ou interférence ; porte H4 |
| M10 | Finaliser sources, STEP/STL, plans, BOM, montage et dossier d'essais | M9 | Release mécanique v1.0 seulement après validation H4 |

## H1 — Mesures à réaliser sur le matériel
Repère : X transversal, Y longitudinal (vers arrière du volant), Z vertical par rapport à la surface du bureau ; origine à définir et documenter sur axe médian de la couronne. Relever :
- Base : largeur hors levier, largeur totale, profondeur, hauteur ; profils gauche/droit et sections transversales aux positions candidates des pieds ; pente locale ; position et dimensions des aérations et molettes ; zones d'appui fixes et accès aux pinces. Mesurer capot réel, pas emballage.
- Couronne : diamètre réel, inclinaison, position de l'axe, espace arrière couronne/palettes vers capot, débattement de toutes commandes et espace des mains.
- CYD : L/l/épaisseur, entraxes et diamètres des trous, offsets de zone active, épaisseur verre, hauteur des éléments au dos, ports, carte SD si utilisée et rayon des câbles.
- S3 : dimensions exactes carte reçue, trous de fixation si présents, headers et composants, position antenne, ports USB-C, encombrement adaptateur OTG et fiches branchées. Confirmer configuration USB host selon DEV-08 avant de figer le logement de connectique ; si interface protégée supplémentaire requise, réviser M3/M6.
- Documenter unités mm, instrument, incertitude et date ; aucune cote tirée uniquement d'une photo en perspective ne peut être marquée mesurée.

## H2 — Gabarit et fixation
Volant hors tension : gabarit carton 110 × 70 × 45 mm, contrôle assis de la visibilité et de la position. Présenter coupon support/patins, vérifier maintien et aucun marquage ni déformation. Examiner débattement complet et espace des mains/palettes. Retenue mécanique obligatoire, pas de boîtier posé. Si échec, corriger ou passer à fixation indépendante bureau. Valider concept avant impression complète.

## H3 — Prototype
Vérifier sur banc hors tension : assemblage démontable, vis de longueur adaptée, PCB isolés et sans flexion, verre non comprimé, accès aux USB-C, OTG, reset/flash, câbles sans traction ni pincement, rayon de courbure réel, aucune obstruction des aérations du volant. Vérifier maintien de la fixation et dégagement de la couronne, levier, mains et palettes sur toute la course. Aucun essai motorisé avant ces contrôles et les portes électriques applicables.

## H4 — Validation intégrée
Après validation H3 et validation électrique/USB/FFB DEV-08 : essais volant seul, véhicule non armé, couple faible selon protocole logiciel, coupure immédiatement accessible. Contrôler auto-calibration sans contact, maintien sans déplacement ni vibration excessive, lisibilité assis, température après 30 min sur banc (dans limites des composants et du matériau), radio boîtier ouvert/fermé à conditions comparables, absence de resets ou déconnexions. Consigner mesures, conditions, photos et anomalies. Si échec, corriger puis répéter. Aucun roulage autorisé par cette seule roadmap mécanique.

## Fabrication et livrables finaux
Arborescence proposée :
```
hardware/enclosure/
  README.md                 # cahier des charges
  ROADMAP.md                # ce plan
  references/               # documentation photographique
  measurements/              # cotes et profils relevés
  cad/                       # sources paramétriques, composants et assemblage
  prototypes/                # gabarits, coupons et versions d'essai
  exports/                   # STEP, STL par pièce, 3MF optionnel
  renders/                   # concepts et rendu final
  evidence/                  # contrôles et essais
  BOM.csv                    # visserie et matériaux
  ASSEMBLY.md                # montage, câblage, entretien
```
Préférence CAO paramétrique : source éditable et reproductible (outil à choisir selon environnement), paramètres centralisés, exports en mm, repères identiques ; ne pas dépendre exclusivement d'un STL. Préparer plans cotés, vues éclatées, nomenclature quantifiée, orientations d'impression, supports, instructions inserts et ordre d'assemblage. Inclure références des révisions de carte et des fichiers. Les rendus ne remplacent ni les mesures ni les validations matérielles.

## Statut initial
M0 : documentation photographique disponible, analyse à formaliser. M1 : en attente de mesures. M2–M10 : planifiés, aucun résultat CAO ou physique revendiqué.


</details>
