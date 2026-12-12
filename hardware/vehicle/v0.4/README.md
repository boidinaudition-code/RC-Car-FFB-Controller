# Rustler 4X4 6723 — intégration V0.4 (prototype numérique)

**À tester d'abord sans électronique et sans traction.** Ce pack remplace le pont universel V0.3 pour la zone avant. Il ne prétend pas être un assemblage complet de la voiture. Notice de prototype issue du pack local, archivée dans Git le 12/12/2026.

## Sources et attribution
- FranKyPee, *Traxxas Rustler 4x4 Mounting Plate*, https://www.thingiverse.com/thing:3916276 — CC Attribution (version non précisée dans l'archive). STL et photographie de montage fournis par le propriétaire. Interface et contour mesurés et redessinés en CAO paramétrique; perçages élargis, bossages supérieurs et accessoires ajoutés. Photo et STL source non redistribués.
- jaybee16g, *rustler 4x4 fpv camera and vtx mount*, https://www.thingiverse.com/thing:3337987 — CC Attribution (version non précisée). Embase mesurée et redessinée en gabarit; support caméra original nouveau, indépendant. L'auteur prévoit une caméra de 25 mm et une découpe du pare-brise.
- Filip Radelic, *Traxxas 1/10 4x4 ESC mounting plate*, https://www.printables.com/model/364529-traxxas-110-4x4-esc-mounting-plate — licence BSD indiquée dans le PDF fourni. Seules dimensions fonctionnelles utilisées pour un gabarit indépendant; maillage source non redistribué.
- Éclatés Traxxas REV 190606-R11 fournis: châssis 6723, receiver 6724, ESC 3018R, servo 2056. Pas de plan coté constructeur du châssis complet.
- Caddx https://www.caddxfpv.com/products/walksnail-moonlight-kit et guide V1.1 https://manuals.plus/m/38097adc8ba417bbb876979accbf7255db4d47816a4362c9d6c8b4276747484a_optim.pdf : 34,5 × 34,5 × 15,3 mm, entraxes M2 20 et 25 mm; caméra 19,6 × 19 × 24 mm (enveloppe). Les deux variantes de platine sont alternatives: vérifier lequel est effectivement utilisable sur la face de montage réelle.

## Repères et cotes issues des STL
Avant: repère local X = X_STL - 21, Y = Z_STL, Z = 3 - Y_STL; plan inférieur de la plaque Z=0, plan supérieur Z=3, bossages arrière Z=-3. Avant côté étroit Y=0, confirmé par la photo. Quatre centres X/Y (-16,5;4), (16,5;4), (-22,35;43,5), (22,35;43,5). Bossages Ø7 au deuxième rang, 3 mm de profondeur, plateau 3 mm, trous source Ø3. Trous nouveaux Ø3,35, sans présumer la longueur de vis nécessaire. Le modèle d'origine suggère 2 M3x6 et 2 M3x10; contrôler le type de vis, engagement réel, absence de talonnage et compatibilité avec les vis d'origine.

FPV: X/Y (-14,25;0), (14,25;0), (0;-16), (0;9); base 3 mm, axe caméra à Z63 et Y30 dans SON repère. ESC: X/Y d'origine (9,6;30,5), (56,4;30,5), (37;58,4); gabarit centré en X33, Y30,5. Les repères des trois STL sont indépendants: pas de transformation commune démontrée. Les maillages ne contiennent ni châssis complet, ni débattements de roues, ni boîtier 6724.

Contour de la nouvelle platine comparé au STL avant à mi-épaisseur: distance de Hausdorff 0,160 mm, surface nouvelle hors contour source 0,047 mm². Ceci ne mesure PAS la précision réelle du châssis.

## Fichiers et sélection
| Pièce | Usage |
|---|---|
| 01_gabarit_avant_4pts | Premier essai de fixation, sans électronique; respecte le plan inférieur et les deux bossages |
| 02_platine_moonlight_20 / 02b_platine_moonlight_25 | Choisir UNE variante selon la face du VTX; bossages supérieurs 5 mm, trous pilotes M2 Ø1,7 mm, ouvertures de ventilation et pad caméra |
| 03_camera_H40 / 04_camera_H55 | Choisir UNE hauteur, axe global Z48 ou Z63 par rapport au plan inférieur de la platine (pas au sol). Quatre vis M3, pilotes Ø2,5 dans pad supérieur. Fentes horizontales 8 × 2,4, gap latéral 21 mm, ajouter cales isolantes compatibles sans écraser la caméra. |
| 05_platine_ESP_alternative | Alternative à 02, mêmes quatre ancrages, PAS simultanée. Carte 76 × 33 × 14 max indicative, extrémités débordantes à contrôler. |
| 06_platine_RX_adaptable_NON_VALIDEE | Support ESP indépendant 54 × 82 × 7 mm, pas un modèle coté de 6724; vérifier disponibilité d'ancrages réels avant impression ou montage. |
| 07_gabarit_FPV_losange | Repérage indépendant de l'interface FPV; pas à superposer à 01 |
| 08_gabarit_ESC_3pts | Repérage indépendant de l'interface ESC; n'impose pas de déplacer le variateur |
| 09_coupon_vis_inserts | Qualifier diamètres pilotes, vis, inserts et profondeur |
| 10_pat_antenne_TPU | Imprimer deux exemplaires; attaches supérieures M2, retenir les gaines non rayonnantes et non les connecteurs IPEX. Dépassement arrière de 9,5 mm à vérifier. |
| 00_assemblage_avant_H40/H55.step | Assemblages de référence variante 20, enveloppes sans modèle réel du châssis. Ne pas imprimer en bloc. |

Le support IMU rigide et la platine buck de V0.3 restent des modules indépendants; aucune implantation définitive n'est revendiquée pour eux. Le support IMU ne doit pas être monté sur le mât caméra, ni sur une mousse souple; axes à calibrer. Le boîtier RX, la batterie, le variateur, le moteur et la transmission sont conservés sans changement imposé.

## Audits itératifs
- Itération 1 : 79 contrôles; première adaptation de la platine et deux hauteurs caméra.
- Itération 2 : 96 contrôles; passage à 4 fixations caméra, ancrages antennes par dessus pour éviter toute vis sous la platine.
- Itération 3 : 105 contrôles; support RX ramené à une platine ESP indépendante, contrôle des rondelles et de l'enveloppe.
- Itération 4 : 126 contrôles; deuxième entraxe VTX et dégagements latéraux indicatifs. Tous passent; voir validation.json. Le rapport measurements.json contient les mesures des maillages, les SHA256 et le recoupement de contour, indépendants du compteur.
- Contrôles: solides monoblocs, réimport STEP, STL étanches et volume, passage M3, dessous sans nouveaux volumes, dégagements caméra/VTX, 15 poses par hauteur, accès outil nominal, interfaces patins antenne. Ce ne sont ni 126 essais physiques ni une FEA.

## Montage progressif
1. Accu débranché, moteur déconnecté. Imprimer 01 d'abord en PETG: couche 0,2, 5 parois, 40 % à titre indicatif. Mesurer les quatre points, vis adaptées, contrôler les biellettes, le palonnier et la transmission sur toute la course. Aucun nouveau matériel ou fil ne doit pénétrer sous la platine. Les bossages inférieurs reproduisent la référence, pas une mesure du véhicule. Ne pas partager une vis structurelle sans maintenir son engagement et sa fonction.
2. Poser la carrosserie, vérifier la hauteur disponible et le champ de vision avant de choisir H40 (prioritaire si elle convient) ou H55. Ne pas découper le pare-brise sans essai concluant. La caméra doit être montée dans le bon sens; tester l'ensemble des angles. Les 15 poses CAO supposent un pivot approximatif au milieu du boîtier, pas un pivot constructeur relevé. Câble 12 × 10 × 7 indicatif. Prévoir boucle de service sans traction sur le coaxial; vérifier longueur réelle et accès SD/USB/LED et appairage. L'orientation des prises doit rester accessible.
3. Choisir la face et l'entraxe VTX réels. Support ASA recommandé sous réserve de température, PETG uniquement après qualification; TPU non chargé pour les patins, éviter carbone près antennes. Pilotes borgnes: tester vis autotaraudeuses ou agrandir selon insert réel et conserver fond étanche à la vis; limiter profondeur d'engagement à 5 mm pour VTX/caméra et 4 mm antennes (vérifier tolérances, épaisseur de la pièce et longueur filetée disponible). Ne pas forcer les trous du VTX; respecter les longueurs autorisées par Caddx. La caméra utilise les vis latérales M2 appropriées et des cales. Imprimer la caméra avec orientation privilégiant la résistance des oreilles, contrôler les surplombs et supports dans le trancheur, pas de preuve de résistance. Les patins TPU sont optionnels; les antennes peuvent rester sur leurs supports existants.
4. Ne pas enfermer le VTX. Tester température sous carrosserie au repos et en roulage, prévoir flux d'air forcé si besoin. Antennes branchées avant mise sous tension. La vidéo reste indépendante du buck 5 V; Moonlight 7,4–25,2 V annoncé et NiMH nominal 7,2 V: conserver une alimentation vidéo déjà qualifiée ou requalifier le rail séparé avant usage. Vérifier RF/EMI, retenue positive des fils, accès à l'arrêt local, retrait batterie et carrosserie. Aucun essai roulant sans validation mécanique et électrique.

## Régénération
Python + CadQuery 2.x, trimesh, NumPy, Shapely, Numba, Pillow. `python generate.py` ; `python measure.py <zip 3916276> <zip 3337987> <zip 364529>` ; `python render.py`. Les scripts n'incorporent pas les maillages tiers. Les STEP de référence n'ont pas fait l'objet d'une nouvelle réimportation des assemblages complets; les pièces individuelles ont été réimportées. Aucun test de tranchage, choc, vibration, température, ni validation châssis réelle.

## Statut de cette révision dans le dépôt
La V0.5 commande remplace 06 et les modules IMU/buck V0.3 pour l'implantation privilégiée; 05 reste une alternative exclusive à la vidéo, non retenue pour le montage commun. Voir [état courant](../README.md) et [roadmap véhicule](../ROADMAP.md). Les noms de fichiers du pack ci-dessus décrivent l'archive locale; leur présence effective dans Git est donnée dans l'inventaire de publication.

### Publication des exports originaux
Les STEP individuels et STL se trouvent dans `pieces/`, les scripts et assemblages à la racine de la révision. Les fichiers d'origine ont été publiés sans modification ; les notices de Git restent actualisées. Les anciennes alternatives de V0.4 ne sont pas le montage V0.5 courant. Le manifeste et les contrôles d'intégrité ne remplacent pas les essais physiques.
