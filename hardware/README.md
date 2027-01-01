# Mécanique du Rustler et de la station

Les plans sont en millimètres. Les assemblages STEP servent à inspecter les volumes. Pour l’impression, choisir les pièces individuelles. **Les ajustements au G29 et au châssis réel restent à vérifier.** Le [guide principal](../README.md) décrit le câblage et les essais sur les cartes.

| Ensemble | Fichiers à ouvrir | Point à vérifier |
|---|---|---|
| Station ESP32-S3 et CYD | [Boîtier ouvert](station/08_boitier_ouvert.step) · [Station complète](station/00_station_complete.step) | Accès USB, maintien sur le bâti fixe, dégagement des mains et palettes |
| B2 Mini du Rustler | [Montage](vehicle/b2_mini/README.md) · [PDF](vehicle/b2_mini/Rustler-B2-Mini.pdf) · [Kit STEP et STL](vehicle/b2_mini/Rustler-B2-Mini-STEP-STL.zip) | Recul de 20 mm, dix inserts M2, passage entre les longerons et hauteur sous les coins du GM3 |
| Réglage de la nacelle | [Outillage et cales](vehicle/b2_mini/Reglage/STL/) · [Essai Z41](vehicle/b2_mini/Assemblages/Rustler-B2-Z41.step) · [Étude Z36](vehicle/b2_mini/Assemblages/Rustler-B2-Z36.step) | Commencer avec deux cales de 5 mm ou davantage selon les mesures |
| Socle seul | [Gabarit 44 mm](vehicle/socle/pieces/01_gabarit_interface_44.stl) · [Socle 07 STL](vehicle/socle/pieces/07_Socle_M2.stl) · [STEP](vehicle/socle/pieces/07_Socle_M2.step) · [Implantation BEC et IMU](vehicle/socle/00_implantation_ouverte.step) | Sens du véhicule et quatre logements Ø 3,2 × 5,2 |

## Station au volant

La [coque et la façade](station/) occupent 104 × 64 × 38,5 mm avec la casquette. Le modèle superpose un CYD de 86 × 50 mm et la S3. Contrôler la [position des connecteurs](station/09_implantation_S3.step) avec les fiches branchées. Un [coupon](station/10_coupon_SMA.step) permet de tester le passage d’antenne de 6,5 mm avant impression de la coque.

Le [support fixe](station/12_support_avec_patins.step) incline l’écran de 20° par rapport à la verticale. Ses deux patins TPU sont espacés de 72 mm. La coque du volant G29 n’est pas modélisée. Essayer à vide et hors tension, puis immobiliser le support par les deux passages de sangle sur un point fixe. Les patins seuls ne retiennent pas le boîtier. Garder les évents et la coupure du 24 V accessibles.

## Voiture

La **[B2 Mini](vehicle/b2_mini/README.md)** est le montage de référence. Elle conserve le socle 07 avec ses deux oreilles transversales, le BEC 5 V devant et le LSM6DSOX derrière. Le plateau 01 porte le D1 mini Pro et le berceau 02 du Moonlight. Le pont 03 coulisse sur 4 mm et se retire avant la carrosserie.

Le renfort 6719 et le pare-brise sont des reconstructions. [Mesurer le passage et la hauteur des plots](vehicle/b2_mini/README.md#mesures-avant-impression) avant d’imprimer les pièces définitives. Les deux STEP d’assemblage montrent les positions avec deux cales de 5 mm et sans cale. Les fichiers individuels sont orientés pour l’impression.

La [tour B](vehicle/tour_b/README.md) reste documentée pour les montages antérieurs. Seul le socle 07 est commun aux deux ensembles imprimés. Les [relevés Moonlight](vehicle/moonlight/measurements.json), les gabarits de l’avant et l’[adaptateur GM3 flottant](vehicle/gm3/generate.py) concernent une étude sur platine séparée.

## Régénérer et contrôler les pièces

Depuis la racine, le [test B2 Mini](../tests/test_b2_mini.py) vérifie l’archive et les cotes principales des STL sans dépendance de CAO. Le [contrôle géométrique](vehicle/b2_mini/verifier.py) relit les exports avec CadQuery dans un environnement Python 3.12 dédié.

```sh
python -B -m unittest discover -s tests -p test_b2_mini.py
python -m pip install -r hardware/requirements.txt
python hardware/vehicle/b2_mini/verifier.py
```

Pour la B2 Mini, utiliser les STEP individuels pour modifier les pièces. Les [commandes de régénération de la tour B](vehicle/tour_b/README.md#contrôles-et-régénération) concernent uniquement l’ancien ensemble.

Le [générateur du socle](vehicle/socle/generate.py) réutilise la définition de 07 du modèle de la tour B. Il écrit le gabarit, le socle et l’implantation ouverte dans son propre dossier. Le [générateur de station](station/generate.py) réécrit ses STEP avant le [rendu](station/render.py). Lancer ces scripts dans une copie de travail. Les [mesures du socle](vehicle/socle/measurements.json) restent exprimées dans le repère du support RX d’origine. La comparaison au maillage tiers exige son OBJ, non redistribué.

## Références et crédits

- FranKyPee, [Traxxas Rustler 4x4 Mounting Plate](https://www.thingiverse.com/thing:3916276), et jaybee16g, [Rustler 4x4 FPV camera and VTX mount](https://www.thingiverse.com/thing:3337987). Les archives indiquent CC Attribution, version non précisée. Contour et interfaces remesurés et redessinés, perçages adaptés, bossages ajoutés.
- Filip Radelic, [Traxxas 1/10 4x4 ESC mounting plate](https://www.printables.com/model/364529-traxxas-110-4x4-esc-mounting-plate), licence BSD indiquée dans la notice. Les cotes servent au gabarit de contrôle.
- [Support RX déporté](https://cults3d.com/en/3d-model/various/rustler-4x4-rx-box-relocation-bottom-half-only) pour l’entraxe du socle et [plan du circuit Adafruit](https://github.com/adafruit/Adafruit-LSM6DSOX-PCB) pour la fixation du capteur.
- Caddx, [kit Moonlight](https://www.caddxfpv.com/products/walksnail-moonlight-kit), [manuel GM3 V2-20](https://www.caddxfpv.com.cn/upload/20261104/e7a40e8bf0bf5e.pdf) et [ancien plan de fixation de la série GM](https://cdn.shopify.com/s/files/1/0036/3921/4169/files/GMV1_Series_Manual_V1.3.pdf?v=1782887186).
