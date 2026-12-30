# Mécanique du Rustler et de la station

Les plans sont en millimètres. Les assemblages STEP servent à inspecter les volumes. Pour l’impression, choisir les pièces individuelles. **Les ajustements au G29 et au châssis réel restent à vérifier.** Le [guide principal](../README.md) décrit le câblage et les essais sur les cartes.

| Ensemble | Fichiers à ouvrir | Point à vérifier |
|---|---|---|
| Station ESP32-S3 et CYD | [Boîtier ouvert](station/08_boitier_ouvert.step) · [Station complète](station/00_station_complete.step) | Accès USB, maintien sur le bâti fixe, dégagement des mains et palettes |
| LSM6DSOX et MP1584EN | [Gabarit de 44 mm](vehicle/socle/pieces/01_gabarit_interface_44.stl) · [Socle équipé](vehicle/socle/00_implantation_ouverte.step) | Entraxe sur la voiture et orientation du capteur |
| Moonlight | [Gabarit avant](vehicle/moonlight/pieces/01_gabarit_avant_4pts.stl) · [Platine 20 mm](vehicle/moonlight/pieces/02_platine_moonlight_20.stl) · [Platine 25 mm](vehicle/moonlight/pieces/02b_platine_moonlight_25.stl) | Choisir un seul entraxe après mesure de l’émetteur vidéo |
| Nacelle GM3 | [Générateur des deux plaques](vehicle/gm3/generate.py) | Interface de fixation, course libre et passage du coaxial |

## Station au volant

La [coque et la façade](station/) occupent 104 × 64 × 38,5 mm avec la casquette. Le modèle superpose un CYD de 86 × 50 mm et la S3. Contrôler la [position des connecteurs](station/09_implantation_S3.step) avec les fiches branchées. Un [coupon](station/10_coupon_SMA.step) permet de tester le passage d’antenne de 6,5 mm avant impression de la coque.

Le [support fixe](station/12_support_avec_patins.step) incline l’écran de 20° par rapport à la verticale. Ses deux patins TPU sont espacés de 72 mm. La coque du volant G29 n’est pas modélisée. Essayer à vide et hors tension, puis immobiliser le support par les deux passages de sangle sur un point fixe. Les patins seuls ne retiennent pas le boîtier. Garder les évents et la coupure du 24 V accessibles.

## Voiture

**Le socle porte uniquement l’IMU et le convertisseur.** Prévoir une fixation isolée adaptée au D1 mini Pro. Le plateau prévu pour une carte S3 de 63 à 76 mm ne convient pas tel quel. Aucun berceau dédié au D1 n’a été validé.

1. Présenter le gabarit de 44 mm sans batterie. Cet entraxe provient d’un support de récepteur déporté. Vérifier les points disponibles sur le Rustler avant d’imprimer le [socle](vehicle/socle/pieces/02_socle_commande.stl) de 57,4 × 51,8 × 19,5 mm.
2. Fixer l’IMU rigidement, **X vers l’avant, Y vers la gauche, Z vers le haut**. Les deux appuis de fixation sont espacés de 20,32 mm. Le modèle réserve 22,5 × 17,5 × 8 mm au MP1584EN. Vérifier les soudures et le passage des fils sous la carte.
3. Essayer simultanément le gabarit avant, roues braquées des deux côtés et suspension comprimée. Contrôler les biellettes, la transmission, la carrosserie et l’accès à la LiPo. Les deux gabarits ont chacun leur repère local.

### Vidéo indépendante

La platine Moonlight reçoit l’adaptateur rigide du GM3. Le générateur prévoit une plaque flottante avec quatre passages de 2,2 mm sur un entraxe de 41 × 8,5 mm et un espace nominal de 10 mm entre les plaques. Vérifier le modèle de nacelle et ses amortisseurs avant fabrication. Laisser du jeu au câble pour préserver le mouvement. L’IMU de conduite reste solidaire du châssis, à l’écart de la suspension vidéo. Conserver l’alimentation vidéo indépendante du 5 V du D1.

## Régénérer les pièces

Utiliser une copie de travail, car les scripts réécrivent les exports dans leur dossier. Depuis la racine du dépôt, avec Python 3.12 dans un environnement virtuel actif, ces commandes créent les deux fichiers STEP et les deux STL dans `hardware/vehicle/gm3/pieces/`.

```sh
python -m pip install -r hardware/requirements.txt
python hardware/vehicle/gm3/generate.py
```

Le même principe s’applique aux générateurs [station](station/generate.py), [socle](vehicle/socle/generate.py) et [Moonlight](vehicle/moonlight/generate.py). Le [rendu de station](station/render.py) se lance après génération des STEP. Les comparaisons aux [relevés du socle](vehicle/socle/measurements.json) et aux [relevés avant](vehicle/moonlight/measurements.json) nécessitent les fichiers tiers d’origine. Ces fichiers restent exclus du dépôt.

## Références et crédits

- FranKyPee, [Traxxas Rustler 4x4 Mounting Plate](https://www.thingiverse.com/thing:3916276), et jaybee16g, [Rustler 4x4 FPV camera and VTX mount](https://www.thingiverse.com/thing:3337987). Les archives indiquent CC Attribution, version non précisée. Contour et interfaces remesurés et redessinés, perçages adaptés, bossages ajoutés.
- Filip Radelic, [Traxxas 1/10 4x4 ESC mounting plate](https://www.printables.com/model/364529-traxxas-110-4x4-esc-mounting-plate), licence BSD indiquée dans la notice. Les cotes servent au gabarit de contrôle.
- [Support RX déporté](https://cults3d.com/en/3d-model/various/rustler-4x4-rx-box-relocation-bottom-half-only) pour l’entraxe du socle et [plan du circuit Adafruit](https://github.com/adafruit/Adafruit-LSM6DSOX-PCB) pour la fixation du capteur.
- Caddx, [kit Moonlight](https://www.caddxfpv.com/products/walksnail-moonlight-kit) et [plan de fixation de la série GM](https://cdn.shopify.com/s/files/1/0036/3921/4169/files/GMV1_Series_Manual_V1.3.pdf?v=1782887186).
