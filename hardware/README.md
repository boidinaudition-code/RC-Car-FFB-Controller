# Mécanique du Rustler et de la station

Les plans sont en millimètres. Les assemblages STEP servent à inspecter les volumes. Pour l’impression, choisir les pièces individuelles. **Les ajustements au G29 et au châssis réel restent à vérifier.** Le [guide principal](../README.md) décrit le câblage et les essais sur les cartes.

| Ensemble | Fichiers à ouvrir | Point à vérifier |
|---|---|---|
| Station ESP32-S3 et CYD | [Boîtier ouvert](station/08_boitier_ouvert.step) · [Station complète](station/00_station_complete.step) | Accès USB, maintien sur le bâti fixe, dégagement des mains et palettes |
| Tour B complète | [Guide](vehicle/tour_b/README.md) · [PDF](vehicle/tour_b/Rustler-Guide-B.pdf) · [STEP et STL](vehicle/tour_b/Rustler-Tour-B-M2.zip) | 11 pièces, 18 inserts M2, ventilateur et antennes |
| Socle seul | [Gabarit 44 mm](vehicle/socle/pieces/01_gabarit_interface_44.stl) · [Socle 07 STL](vehicle/socle/pieces/07_Socle_M2.stl) · [STEP](vehicle/socle/pieces/07_Socle_M2.step) · [Implantation BEC et IMU](vehicle/socle/00_implantation_ouverte.step) | Sens du véhicule et quatre logements Ø 3,2 × 5,2 |

## Station au volant

La [coque et la façade](station/) occupent 104 × 64 × 38,5 mm avec la casquette. Le modèle superpose un CYD de 86 × 50 mm et la S3. Contrôler la [position des connecteurs](station/09_implantation_S3.step) avec les fiches branchées. Un [coupon](station/10_coupon_SMA.step) permet de tester le passage d’antenne de 6,5 mm avant impression de la coque.

Le [support fixe](station/12_support_avec_patins.step) incline l’écran de 20° par rapport à la verticale. Ses deux patins TPU sont espacés de 72 mm. La coque du volant G29 n’est pas modélisée. Essayer à vide et hors tension, puis immobiliser le support par les deux passages de sangle sur un point fixe. Les patins seuls ne retiennent pas le boîtier. Garder les évents et la coupure du 24 V accessibles.

## Voiture

La **[tour B](vehicle/tour_b/README.md)** est le montage de référence. Les deux oreilles de fixation sont transversales, le BEC 5 V se place devant et le LSM6DSOX derrière. Le plateau du D1 mini Pro porte l’étage vidéo via quatre entretoises. Le ventilateur centré de 25 × 25 × 9 mm laisse un jeu théorique de 7,7 mm sous le pont du GM3 V2.

Pour réimprimer le premier étage, ouvrir la **pièce 07**. Les logements pour les inserts M2 de Ø extérieur 3,5 × 4 mm sont renforcés en tête. L’ancienne pièce 02 du socle est remplacée. Le numéro 02 de la tour désigne les quatre entretoises. Lire la [notice, page 5](vehicle/tour_b/Rustler-Guide-B.pdf) avant impression.

Les [relevés Moonlight](vehicle/moonlight/measurements.json), les gabarits de l’avant et l’[adaptateur GM3 flottant](vehicle/gm3/generate.py) documentent l’étude antérieure sur platine séparée. Leurs plaques, leurs perçages et leurs entretoises ne font pas partie de la tour B.

## Régénérer et contrôler les pièces

Depuis la racine, dans un environnement Python 3.12 dédié, installer les dépendances puis suivre les [commandes de la tour](vehicle/tour_b/README.md#contrôles-et-régénération).

```sh
python -m pip install -r hardware/requirements.txt
python hardware/vehicle/tour_b/verifier.py
```

Le [générateur du socle](vehicle/socle/generate.py) réutilise la définition de 07 du modèle de la tour. Il écrit le gabarit, le socle et l’implantation ouverte dans son propre dossier. Le [générateur de station](station/generate.py) réécrit ses STEP avant le [rendu](station/render.py). Lancer ces scripts dans une copie de travail. Les [mesures du socle](vehicle/socle/measurements.json) restent exprimées dans le repère du support RX d’origine. La comparaison au maillage tiers exige son OBJ, non redistribué.

## Références et crédits

- FranKyPee, [Traxxas Rustler 4x4 Mounting Plate](https://www.thingiverse.com/thing:3916276), et jaybee16g, [Rustler 4x4 FPV camera and VTX mount](https://www.thingiverse.com/thing:3337987). Les archives indiquent CC Attribution, version non précisée. Contour et interfaces remesurés et redessinés, perçages adaptés, bossages ajoutés.
- Filip Radelic, [Traxxas 1/10 4x4 ESC mounting plate](https://www.printables.com/model/364529-traxxas-110-4x4-esc-mounting-plate), licence BSD indiquée dans la notice. Les cotes servent au gabarit de contrôle.
- [Support RX déporté](https://cults3d.com/en/3d-model/various/rustler-4x4-rx-box-relocation-bottom-half-only) pour l’entraxe du socle et [plan du circuit Adafruit](https://github.com/adafruit/Adafruit-LSM6DSOX-PCB) pour la fixation du capteur.
- Caddx, [kit Moonlight](https://www.caddxfpv.com/products/walksnail-moonlight-kit), [manuel GM3 V2-20](https://www.caddxfpv.com.cn/upload/20261104/e7a40e8bf0bf5e.pdf) et [ancien plan de fixation de la série GM](https://cdn.shopify.com/s/files/1/0036/3921/4169/files/GMV1_Series_Manual_V1.3.pdf?v=1782887186).
