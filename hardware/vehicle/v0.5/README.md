# Rustler 4X4 6723 — commande embarquée V0.5

**Prototype numérique finalisé localement, pas une validation physique du montage.** Remplace le support RX adaptable de V0.4 pour la commande, sous réserve d'essai du point d'ancrage déporté. La platine vidéo V0.4 est inchangée. Aucun assemblage global de châssis n'est disponible; ne pas prétendre que les deux platines peuvent cohabiter avant test.

## Sources et repère
- Fichier fourni `Rusty RX box.obj.txt`, modèle *Rustler 4x4 RX box relocation. Bottom half only*, https://cults3d.com/en/3d-model/various/rustler-4x4-rx-box-relocation-bottom-half-only . L'auteur décrit un déplacement vers l'avant et le centre du châssis. Le modèle original n'est pas redistribué. Seules dimensions fonctionnelles utilisées, CAO nouvelle. OBJ sans unité explicite, mm déduits des perçages et dimensions usuelles; SHA-256 et ajustements des cercles dans validation.json.
- Interface déportée : A=(0,-22), B=(0,+22), trous Ø3,2 source, plan d'appui Z=7, oreilles Z=7..11. Les deux autres perçages Ø2,6 à (-33,33;7,225), (+33,33;-7,225) ne sont pas utilisés; fonction exacte non confirmée. Ne pas confondre avec l'interface d'origine du 6724. Corps inférieur source 57,7 × 32, base nouvelle 57,4 × 31,7, oreilles Ø7,8, perçages Ø3,4. Huit coupes horizontales comparées au contour externe OBJ (pas au volume solide, la cavité RX étant remplacée par une platine). Aucune excursion au-delà de 0,05 mm sur les sections testées.
- IMU Adafruit #4438: https://www.adafruit.com/product/4438 ; Eagle https://github.com/adafruit/Adafruit-LSM6DSOX-PCB : PCB 25,4 × 17,78, deux trous à (2,54;15,24) et (22,86;15,24), soit entraxe 20,32, diamètre nominal 2,5. Enveloppe adoptée 25,6 × 17,8 × 4,6. Vérifier dessous et connecteur avant pose.
- ESP32-S3 : https://documentation.espressif.com/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.0.html ; clone du propriétaire non mesuré, enveloppe prudente 76 × 33 × 14 conservée de V0.3/V0.4. Butées longitudinales réglables pour cartes 63 à 76 mm; entraxes de fixation PCB non présumés. MP1584EN mini-module enveloppe 22,5 × 17,5 × 8, modèle réel non mesuré. Les connecteurs ne sont représentés que par des dégagements nominaux.

Le repère est celui du modèle OBJ, X dans la longueur du corps, Y suivant la ligne des deux trous M3. La correspondance avec X avant / Y gauche du véhicule reste à relever; après installation, repérer l'orientation physique du capteur et calibrer l'IMU dans le repère du véhicule. L'accélération locale peut inclure les effets de bras de levier par rapport au centre de gravité; ne pas assimiler la position déportée au centre de gravité.

## Pièces, dimensions, assemblage
- 01_gabarit_interface_44: 57,4 × 51,8 × 11, test initial de l'interface seule.
- 02_socle_commande: 57,4 × 51,8 × 19,5. Semelle 3, appuis PCB Z6,5, quatre colonnes renforcées Z19,5. Deux oreilles de fixation Z7..11, pas de quincaillerie supplémentaire sous le socle. Le dessous reproduit l'enveloppe (pas la forme intégrale) de l'OBJ de référence. Deux tunnels de collier buck au-dessus de la semelle. IMU fixée rigidement, entraxe 20,32; troisième appui non conducteur à vérifier sur carte.
- 03_plateau_ESP32: 86 × 45 × 8,5, épaisseur de plaque 3,5, appuis 5. Z19,5 à Z28. 4 vis M3 fraisées, démontage après retrait de l'ESP. Deux passages de tournevis Ø9 ouverts en bord de plateau, quatre fentes de sangle, ouvertures de ventilation et quatre lumières de réglage des butées. Ports USB côté X négatif; dégagement antenne côté X positif (ou inverser le sens complet de la carte et adapter les faisceaux après vérification).
- 04_butee_ESP32_x4: 4,4 × 5 × 8, quatre exemplaires, pilotes M2 borgnes, retenue longitudinale à régler sur la carte réelle. Ne pas serrer contre le connecteur. Les sangles isolantes assurent la retenue verticale et latérale; prévoir cales isolantes antiglisse et protections aux passages proches des broches. Ne jamais exercer d'effort sur une antenne, un composant, ni sur des broches exposées.
- 05_gabarit_encombrement_superieur: 86 × 45 × 22,5, à monter sur 02 (pas sur 01) à la place du plateau; contrôle des limites de hauteur Z42 et empreinte supérieure, sans électronique. Les deux tiges représentent la hauteur maximale, pas une carrosserie.
- 00_assemblage_commande.step: ensemble avec enveloppes électroniques, 9 solides; 00_implantation_ouverte.step: socle + 2 enveloppes. Ne pas imprimer les assemblages. Hauteur max nominale Z42 depuis le fond source, soit 35 mm au-dessus du plan d'appui M3 Z7. Encombrement 86 × 51,8 × 42 hors câbles, sangles, vis et composants externes.

## Quincaillerie indicative
| Article | Qté | Note |
|---|---:|---|
| Vis M3 châssis | 2 | Longueur/type à choisir après contrôle des bossages du véhicule, ne pas imposer M3x10 d'origine à l'interface déportée |
| Rondelles M3 Ø extérieur ≤7 | 2 | Vérifier assise, épaisseur, engagement et absence de talonnage |
| Vis M3 tête fraisée ×8 | 4 | Pilote Ø2,5 profondeur 5,8, vérifier tête à fleur; pas de dépassement dans le PCB |
| Vis M2 ×6 | 2 | IMU, rondelles isolantes si nécessaire, pilote Ø1,7 profondeur 4,9 |
| Vis M2 ×7 | 4 | Butées vissées par dessous, rondelles si nécessaire; pilote Ø1,7 profondeur 5, vérifier pénétration |
| Sangles souples non conductrices | 2 | ESP, largeur max 5,5 mm, épaisseur compatible lumière, protéger broches/composants |
| Collier nylon ou sangle | 1 | Buck, largeur max 4,8 mm, épaisseur compatible tunnel 1,8 mm |
| Cales isolantes / manchons | selon besoin | Ajuster à carte réelle et vérifier dégagement sous PCB, pas de métal au contact des soudures |

Le condensateur 470 µF/16 V, le 100 nF, le fusible logique et la distribution BEC restent à câbler selon le dépôt. Le fusible reste près de la dérivation batterie, pas à l'intérieur du support par défaut. Fixer le condensateur et les connexions isolées sur le faisceau avec retenue positive; dimensions non confirmées, aucune cavité dédiée. Ne pas laisser un condensateur lourd suspendu à ses pattes. Utiliser gaine thermorétractable et retenue de fils adaptée, sans masquer les zones chaudes. Ne pas connecter le VTX au buck 5 V.

## Audit et corrections
1. Première CAO: 144/148, quatre erreurs sur la course des butées pour l'enveloppe 76 mm.
2. Plateau porté de 82 à 86 mm, butées réduites à 4,4 et lumières allongées à 10,4 mm. Renforts ajoutés aux quatre colonnes. 147/148: collision détectée dans le dégagement du connecteur IMU.
3. Renfort de colonne (-X,-Y) raccourci et déplacé. 148/148: cinq STEP réimportés, cinq STL étanches/monoblocs et contrôle de volume, 4 cercles ajustés, huit coupes d'enveloppe source, axes de vis, passages outil, dégagements nominaux, butées 63/76 et 36 paires de solides de l'assemblage. Deux STEP assemblages réimportés. Voir validation.json. Aucune FEA, tranchage, mesure vibratoire, thermique ou RF. Vérification du contour sectionnelle, pas exhaustive en Z.

## Essais physiques obligatoires
1. Accu débranché, moteur déconnecté. Imprimer 01 et tester les points d'appui déportés, engagement des vis, absence de jeu, absence de contact de la semelle avec transmission/arbre central et débattement complet. Présenter en même temps le gabarit avant V0.4: aucun partage d'ancrage supposé. Si la paire 44 mm n'est pas disponible ou gêne la platine vidéo, ne pas percer au hasard; relever les points réels et modifier le socle.
2. Imprimer 02 puis 05, tester passage batterie, carrosserie, vis, accès commandes, trajectoires des câbles et encombrement au-dessus du châssis. 05 ne valide pas les câbles/antennes/vis. Ne pas mettre en route si interférence. Retirer 05 et monter 03 après validation.
3. PETG non chargé, couche 0,2 mm, 5 périmètres, 40–50 % remplissage à titre initial. Support d'impression sous les oreilles M3 surélevées et sous les tunnels si nécessaire; inspecter le tranchage, nettoyer les surfaces d'appui. Plateau à plat (dessous sur le lit); butées à plat, vérifier pilotes. Aucun calcul mécanique ni tranchage exécuté. Tester coupons de vis, ne pas forcer taraudages. Écarter pièces fissurées et filetages arrachés.
4. Installer IMU et buck sur socle après fixation; régler le buck seul à 5 V avant connexion. Passer fils et colliers sans contact de transmission. Poser plateau, vérifier têtes de vis à fleur et isolement/hauteur des soudures sous l'ESP, régler butées et retenir par sangles protégées. Ne pas alimenter par USB et batterie simultanément. Calibrer axes IMU. Respecter les portes du projet.
5. Vérifier tenue mécanique, température buck et ESP sous carrosserie au repos et en roulage, tension en charge et courant d'appel, RF/EMI avec VTX, faisceaux immobilisés, accès à l'arrêt NC et coupure traction. Aucun essai roulant sans validations préalables. La cohabitation des platines V0.4 et V0.5, la hauteur réelle et les vis de fixation restent les points bloquants.

## Régénération
Python + CadQuery 2.x, trimesh, NumPy, Shapely, Numba et Pillow. `python generate.py '/chemin/Rusty RX box.obj.txt'` puis `python render.py`. Les références et les pièces de la V0.4 restent distinctes. Notice issue du pack local, archivée dans Git le 12/12/2026.

Les noms de fichiers ci-dessus décrivent le pack local. Voir [état courant et inventaire de publication](../README.md). Aucun changement firmware ou électrique implicite.

### Publication des exports originaux
Les STEP individuels et STL se trouvent dans `pieces/`, les scripts et assemblages à la racine de la révision. Les fichiers d'origine ont été publiés sans modification ; les notices de Git restent actualisées. Les anciennes alternatives de V0.4 ne sont pas le montage V0.5 courant. Le manifeste et les contrôles d'intégrité ne remplacent pas les essais physiques.
