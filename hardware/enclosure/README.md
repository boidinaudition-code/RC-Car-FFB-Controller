# Boîtier combiné d'instrumentation — V0.7

**Migration G27 (18/12/2026) :** la CAO DFGT est historique ; aucun montage G27 validé. Voir [spécification prioritaire](../../docs/g27-migration.md). Aucun ARM/FFB avant qualification G27.


**V0.7 — conception approuvée par le propriétaire le 11 décembre 2026 ; prototype numérique, validation physique non réalisée.**

Boîtier compact 104 × 64 × 33,5 mm (38,5 mm avec casquette), CYD 86 × 50 mm et ESP32-S3 N16R8 superposés, écran bas incliné de 20°, support U fixe monobloc (89 × 24,5 × 17,146 mm) à deux appuis espacés de 72 mm et patins TPU 20 × 18 × 3 mm. Connecteur d'antenne externe arrière bas : passage Ø6,5 mm, lamage Ø12 mm, assise 1,5 mm, référence réelle à confirmer. Sans coulisse ni perçage du Logitech. Deux vis M4 de fixation du boîtier au support et retenue positive par sangles obligatoire.

- [CAO, fichiers STEP et notice détaillée](v0.7/README.md)
- [Roadmap mécanique actualisée](ROADMAP.md)
- [Contrôles numériques](v0.7/validation.json)
- [Historique V0.2](ROADMAP_V02.md)
- [Photos de référence](references/README.md)

## Validation restante

Modèle du DFGT approximatif, enveloppes électroniques nominales. Les contrôles numériques précédents ont validé les solides et les paires testées, pas le montage réel : vérifier ajustement, ventilation, accès USB/OTG et écrou d'antenne, passage du coaxial, débattement des commandes et mains, visibilité et retenue mécanique. Aucun FFB avec boîtier monté avant contrôles préalables hors tension de fixation positive, dégagement et sécurité électrique (M8). Ensuite essais FFB sur banc, thermiques, vibratoires et RF dans M9 ; G1 peut être réalisé sans boîtier monté.

L'utilisateur n'a pas à fournir de relevé dimensionnel pour la conception numérique ; l'ajustement et la sécurité doivent néanmoins être contrôlés sur le prototype réel. L'ancienne proposition de support réglable ou de pied de bureau n'est plus la conception retenue.

## Cahier des charges historique (supplanté sur les choix de géométrie par V0.7)

<details>
<summary>Consulter les exigences initiales</summary>

# Boîtier combiné d'instrumentation — cahier des charges mécanique

Concept v0.2, pas de STL/STEP validé. Imprimante 3D disponible. Fixer à la coque immobile de la base du Driving Force GT, jamais sur couronne, moyeu ou pièces tournantes. Position en arrière du sommet de la couronne, écran visible à la position de conduite et hors trajectoire des mains/palettes. Ne pas obstruer les aérations ni les pinces de bureau ; ne pas percer la base.

## Enveloppe proposée (avant mesures)
- CYD nominal 86 x 50 mm, zone active 57,6 x 43,2 mm, 4 perçages env. Ø3,2 mm, entraxe nominal 78 x 42 mm à vérifier. Mesurer les décalages de la zone active sur la carte réelle, épaisseur totale, composants dos et connecteurs.
- Écran paysage, fenêtre initiale 58,5 x 44,1 mm à ajuster aux bords actifs et nappe ; pas de compression du verre.
- Boîtier cible 110 x 70 x 35–45 mm (largeur x hauteur x profondeur), à ajuster pour S3 N16R8 double USB-C et adaptateur OTG, connecteurs coudés, rayon des câbles et antenne. Ne pas faire passer un câble USB serré derrière le verre. Inclinaison vers pilote environ 15–25° à déterminer sur gabarit. Casquette supérieure 8–12 mm, arêtes R3–R6.
- Structure en trois parties : support de base adapté au profil réel, coque arrière avec supports PCB, façade/casquette démontable. S3 et CYD sur entretoises, sans contact entre PCB ; isoler vis et composants. Sortie arrière 5 V, passage USB DFGT, accès flash/reset, ventilation basse/haute, ouverture SD facultative.
- Antenne S3 proche d'une paroi plastique sans vis, câble ou métal dans zone de dégagement recommandée Espressif. Éviter la proximité du moteur de volant. Pas de filament conducteur/carbone près de l'antenne.
- Matériau PETG noir mat, paroi 2–2,4 mm, 3–4 périmètres, couche 0,2 mm, remplissage 20–30 %, inserts M3 thermiques ou écrous captifs dans coque (pas dans PCB), vis M3 avec rondelles isolantes si nécessaire, vérifier profondeur pour ne pas toucher carte. Jeux 0,3–0,5 mm par côté à valider sur coupon.
- Support démontable : bride adaptée aux zones fixes ou semelle amovible avec patins TPU. Pas de fixation sur fentes d'aération. Aucun adhésif permanent ni vis pénétrant le volant. Le bloc Logitech reste accessible pour coupure du couple.

## Mesures requises
Photo de face (volant droit, à hauteur des yeux), profil gauche/droit, dessus base ; règle dans même plan. Mesurer largeur et profondeur de la zone fixe disponible, pente du capot, hauteur au-dessus de la base, distance arrière couronne/palettes -> capot, profil de fixation, passage USB, dégagement de la main sur tout le débattement. Mesurer CYD recto/verso et S3 N16R8 reçu, déports trous, hauteur composants, connecteurs et fiches branchées. Les 3 vues ne suffisent pas à obtenir la forme exacte sans cotes.

## Validation mécanique
1. Volant hors tension : fabriquer gabarit carton 110 x 70 x 45 mm, vérifier visibilité assis et fixation.
2. Présenter un support seul (coupon), vérifier maintien et aucune déformation.
3. Vérifier débattement complet et mains/palettes ; aucun contact possible pendant auto-calibration FFB. Prévoir marge mécanique cible ≥15 mm à toute pièce mobile, augmenter selon mains et position.
4. Impression boîtier complet, vérifier montage PCB, accès USB/stop, fils retenus et ventilation.
5. Contrôler température et stabilité après 30 min sur banc, vibrations et réception radio ; vérifier absence d'interférence.
6. Seulement après validation produire STEP/STL final et BOM visserie exacte. Aucun fichier CAO ajusté au DFGT réel n'est prétendu disponible à cette étape.

## Documentation visuelle et adaptation DFGT
Consulter le [dossier photographique du Logitech Driving Force GT E-X5C19](references/README.md) : photos de face, arrière et dessus, fiche technique, crédits, sources de CAO potentielles. La couronne nominale de 11 pouces sert seulement de repère visuel. Le capot est asymétrique et possède des aérations multiples ; privilégier un support en pont, centré sur l'axe du volant, avec pieds réglables et retenue démontable ou un ancrage indépendant au bureau. Ne pas prendre appui sur les molettes de serrage ni masquer les fentes. Les photos remplacent la collecte initiale de vues par l'utilisateur, pas la validation des jeux et dimensions par gabarit. Voir les contraintes du dossier photographique.

Révision v0.5 : prévoir accès aux deux USB-C, espace pour adaptateur OTG et rayon de courbure du câble Logitech. Relever dimensions réelles du PCB, des fiches et des headers avant CAO. Aucun dimensionnement ancien de la carte USB-OTG dédiée ne fait foi. Voir ../BOARD_PROFILE.md.


</details>
