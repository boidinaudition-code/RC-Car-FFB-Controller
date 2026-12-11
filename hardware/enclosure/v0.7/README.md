**V0.7 — conception approuvée par le propriétaire le 11 décembre 2026 ; prototype numérique, validation physique non réalisée.**

## Fichiers V0.7 présents dans Git

| Fichier | Usage |
|---|---|
| [01_coque_compacte.step](01_coque_compacte.step) | Coque imprimable, passage SMA |
| [02_facade_casquette.step](02_facade_casquette.step) | Façade imprimable |
| [03_support_U_fixe.step](03_support_U_fixe.step) | Support imprimable |
| [12_support_avec_patins.step](12_support_avec_patins.step) | Assemblage support + deux solides TPU, à séparer avant impression |
| [00_boitier_assemblage.step](00_boitier_assemblage.step) | Assemblage électronique de référence, non imprimable en bloc |
| [07_implantation_indicative.step](07_implantation_indicative.step) | Implantation complète avec DFGT approximatif |
| [validation.json](validation.json) | Rapport original de contrôle numérique |
| [ROADMAP.md](ROADMAP.md) | Historique V0.7 |

Les 14 STEP du pack V0.7 et les deux scripts sources sont présents dans Git et identiques octet pour octet aux fichiers remis au propriétaire (SHA Git comparés). Le rapport porte sur les contrôles du pack original, non sur un nouvel essai.

| Autres fichiers | Usage |
|---|---|
| [00_station_complete.step](00_station_complete.step) | Station assemblée sans Logitech |
| [05_patin_TPU_G.step](05_patin_TPU_G.step) et [05_patin_TPU_D.step](05_patin_TPU_D.step) | Deux pièces TPU imprimables |
| [06_REF_DFGT_approximation.step](06_REF_DFGT_approximation.step) | Référence non cotée, nécessaire au générateur |
| [08_boitier_ouvert.step](08_boitier_ouvert.step) | Implantation CYD et S3 |
| [09_implantation_S3.step](09_implantation_S3.step) | Implantation S3 et antenne |
| [10_coupon_SMA.step](10_coupon_SMA.step) | Coupon de perçage à tester avant impression |
| [11_detail_coque_arriere.step](11_detail_coque_arriere.step) | Vue du dos de coque |
| [generate.py](generate.py) | Source paramétrique originale |
| [render.py](render.py) | Script de rendu original |

## Régénération locale

Depuis un environnement Python compatible avec CadQuery 2.8 :

```bash
cd hardware/enclosure/v0.7
python -m pip install cadquery==2.8.0 numpy pillow numba
python generate.py
python render.py
```

La référence 06 doit rester dans ce dossier. Le générateur réécrit les STEP et le rapport ; travailler sur une copie si les exports originaux doivent être préservés (les horodatages STEP peuvent changer). Le script de rendu recrée les PNG depuis les assemblages STEP. Les PNG du pack initial et l'archive ZIP ne sont pas stockés dans Git. Aucun nouveau calcul ni tranchage n'est revendiqué lors de la publication.

# DFGT V0.7 — support fixe ultra-bas

Prototype numérique dérivé de la V0.6. La coque et la façade sont géométriquement inchangées (104 × 64 × 33,5 mm hors casquette, 38,5 mm avec casquette), avec le CYD 86 × 50, ESP32-S3 N16R8 superposé et trou d'antenne arrière bas Ø6,5 mm, lamage Ø12 mm et assise 1,5 mm. Le diamètre réel du connecteur n'est pas identifié. Le chemin complet du coaxial, les connecteurs USB-C réels et leur câblage ne sont pas modélisés. Voir V0.6 pour les hypothèses électroniques.

## Nouveau support
- Support en U rigide d'un seul tenant, sans coulisse ni réglage. Enveloppe rigide 89 × 24,5 × 17,146 mm. Pont de 5 mm d'épaisseur et pieds avec deux fentes traversantes 10,5 × 3,2 mm pour sangles. Patins TPU distincts 20 × 18 × 3 mm, entraxe 72 mm. Deux zones d'appui, centre dégagé. Fixer les patins au support, non au Logitech.
- Platine inclinée à 20° par rapport à la verticale, épaisseur nominale 7 mm, deux pilotes Ø3,3 mm pour taraudage M4 à confirmer sur coupon. Le boîtier conserve ses deux traversées Ø4,4 mm. Vis M4 × 10 indicatives, introduites depuis la coque avant montage électronique. Adapter les vis/rondelles en vérifiant engagement, non-dépassement et absence de contact électrique.
- Position du boîtier : origine locale installée en Y=92, Z=150 mm, X=0, rotation X=70° (repère DFGT simplifié, Z vertical depuis bureau). V0.6 Y=100 Z=250 mm. Abaissement de 100 mm, rapprochement longitudinal de 8 mm. Écart minimal coque/capot de 10,58 mm sur référence numérique. Les patins touchent le capot approximatif sans intersection volumique ; support rigide à 3 mm du capot, hors patins.
- Déplacement des pieds de 7 mm vers l'avant durant la revue V0.7 pour éliminer une collision avec l'enveloppe d'antenne. Écart nominal connecteur/support 1,231 mm : monter le connecteur avant le support, vérifier accès à l'écrou, rayon de courbure, et tenue mécanique. La tige indicative d'antenne est à 2,996 mm du support et 6,643 mm du DFGT. Ne pas présumer que toute orientation de l'antenne articulée est possible.

## Fabrication et assemblage
1. Imprimer d'abord le support et les deux patins. PETG non chargé, 4–5 périmètres, couche 0,2 mm, remplissage 35–45 % à titre initial. TPU pour les patins. Orienter sur le plateau avec dessous des pieds à plat, examiner surplombs/nécessité de supports sous le pont et dans les fentes. Aucune simulation mécanique ni tranchage n'a été exécuté. Contrôler rigidité, résistance au délaminage, ajustement et tenue des patins.
2. Ancrer le support par deux sangles adaptées aux fentes et à des points fixes solides du bureau/plateau, sans percer le volant. Le chemin réel des sangles n'est pas validé ; ne pas passer sur les aérations, molettes, levier, couronne, mains ni câble. Les patins seuls ne suffisent pas. Pas de FFB sans retenue positive vérifiée.
3. Monter SMA/RP-SMA à l'arrière avant fixation au support ; empêcher rotation du corps et traction sur U.FL. Tester coupon SMA. Monter le boîtier vide sur les deux M4. Installer S3 et CYD (4 M2,5 × 6 sur pilotes Ø2,1 mm pour CYD, 4 M2,5 × 8 pour façade, visserie indicative). Utiliser des fiches courtes et souples ; adaptateur OTG rigide potentiellement externe. Bloc Logitech 24 V séparé.
4. Contrôler à l'arrêt toutes les commandes, la visibilité assis, les dégagements des mains et palettes, la stabilité et la ventilation. Le modèle simplifié ne représente pas exactement les évents et molettes. Ne pas utiliser le FFB avant validation mécanique et électrique. Essais de température, radio et vibrations indispensables.

## Contrôles effectués
Cinq pièces principales monobloc valides après réimportation, plus coupon SMA. 14 STEP réimportés, tous les solides valides. Aucune intersection volumique parmi les paires coque/électronique, support/antenne, pièces de montage et DFGT testées (voir validation.json). Passages des deux vis M4 vérifiés géométriquement. Distance minimale de la façade à l'enveloppe tournante simplifiée 54,582 mm ; ceci n'inclut pas les mains ni toutes les pièces mobiles réelles. Visibilité : 9/9 points de la zone écran pour les yeux à Y=-500 mm et Z=300,350,400,450 mm, volant de référence immobile ; la rotation des branches et les changements de posture peuvent masquer l'écran. Les rendus montrent également une occultation oblique possible. Il n'existe aucune mesure physique, ni preuve de résistance, de tenue FFB ou de compatibilité exacte du capot. Deux points d'appui réduisent la dépendance au profil, sans la supprimer totalement.

## Fichiers
01/02 coque/façade, 03 support fixe, 05 G/D patins, 10 coupon SMA : pièces imprimables. 00 assemblages, 06 référence DFGT approximative, 07 implantation, 08/09 boîtier ouvert, 11 détail arrière, 12 support avec patins : assemblages/références, ne pas imprimer en bloc. `generate.py` (CadQuery 2.8) régénère les STEP à partir des paramètres et de la référence 06 incluse. `render.py` produit les vues depuis les STEP. Les 14 STEP et les sources sont présents dans le dépôt ; les rendus sont reproductibles via render.py.
