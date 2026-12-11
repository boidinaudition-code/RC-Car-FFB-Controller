# Guide d'achat — BOM

Recherche du 11 décembre 2026. Liens vers des distributeurs français ou proposant une boutique France. Les prix de BOM.csv restent des enveloppes indicatives par unité/quantité utilisée, pas un panier TTC actualisé. Vérifier stock, TVA, frais de port, minimum de commande et disponibilité au moment de commander. Aucun achat effectué. Les liens de catégories sont signalés et ne représentent pas une référence validée.

## 1. Composants principaux

| ID | Qté A / B | Désignation | Achat principal | Alternative |
|---|---:|---|---|---|
| 04–05 | 2 / 1 | ESP32-DEVKITC-32E (WROOM-32E) | [DigiKey](https://www.digikey.fr/fr/products/detail/espressif-systems/ESP32-DEVKITC-32E/12091810) | [Mouser](https://www.mouser.fr/fr/ProductDetail/Espressif-Systems/ESP32-DevKitC-32E?qs=GedFDFLaBXFpgD0kAZWDrQ%3D%3D) |
| 06 | 1 / 1 | Adafruit LSM6DSOX #4438 | [GoTronic](https://www.gotronic.fr/art-module-6-dof-lsm6dsox-ada4438-31240.htm) | [DigiKey](https://www.digikey.fr/fr/products/detail/adafruit-industries-llc/4438/11497501) |
| 07 | 1 / 1 | Pololu D24V10F5 #2831 | [TME](https://www.tme.eu/fr/details/pololu-2831/onduleurs/pololu/5v-1a-step-down-d24v10f5/) | [Opencircuit](https://opencircuit.fr/produit/pololu-5v-1a-step-down-voltage-regulator) |
| 14 | 0 / 1 | ESP32-S3-USB-OTG Espressif | [Mouser](https://www.mouser.fr/fr/ProductDetail/Espressif-Systems/ESP32-S3-USB-OTG?qs=TCDPyi3sCW2REilQUpYpuw%3D%3D) | [DigiKey](https://www.digikey.fr/fr/products/detail/espressif-systems/ESP32-S3-USB-OTG/15822449) |

A = prototype Linux ; B = version autonome. Pour passer de A à B, conserver le récepteur, l'IMU et le buck, remplacer seulement le Pi et la passerelle. Ne pas acheter deux récepteurs inutilement. Les listings DigiKey consultés signalaient une disponibilité incertaine/rupture pour les cartes Espressif : contrôler le stock sur les deux distributeurs avant commande. Ne pas substituer une carte S3 standard sans adapter le circuit USB Host.

## 2. Petits composants et câbles

| ID BOM | Élément | Lien | Précaution |
|---|---|---|---|
| 08 | Porte-fusible | [GoTronic – catégorie](https://www.gotronic.fr/cat-porte-fusibles-216.htm) | Choisir modèle avec caractéristiques DC adaptées à la batterie |
| 08 | Fusible logique 1 A indicatif | [GoTronic – microfusibles](https://www.gotronic.fr/cat-fusibles-microfuses-1259.htm) | Vérifier tension DC, courant d'appel, porte-fusible et pouvoir de coupure |
| 08 | Interrupteur logique | [GoTronic – inverseurs](https://www.gotronic.fr/cat-inverseurs-subminiatures-1284.htm) | ON/OFF, calibre DC suffisant |
| 08 | Connectique batterie | [TRA Shop – catalogue Traxxas](https://www.trashop.eu/adaptateur-traxxas-fr-6485/) | Ne pas acheter un Y pour deux batteries : sens des fiches et dérivation à vérifier |
| 09 | Rallonges servo | [GoTronic – catalogue](https://www.gotronic.fr/cat-rallonges-pour-servos-1965.htm) | JR/Futaba selon connecteur, conserver positif BEC séparé |
| 10 | 470 µF / 16 V | [GoTronic](https://www.gotronic.fr/art-condensateur-radial-470uf-16v-3386.htm) | Polarité, sur le 5 V uniquement |
| 10 | 100 nF | [GoTronic – céramiques](https://www.gotronic.fr/cat-condensateurs-ceramiques-multicouches-353.htm) | Découplage |
| 10 | 220 Ω ×2, 330 Ω ×1, 10 kΩ ×3 minimum | [GoTronic – résistances 1/4 W](https://www.gotronic.fr/cat-resistances-carbone-1-4-w-266.htm) | Lots, prendre valeurs exactes ; autres résistances selon options |
| 10 | LED et fils | [GoTronic – fils](https://www.gotronic.fr/cat-fil-de-cablage-950.htm) | LED standard 3/5 mm de récupération ou à ajouter au panier, section adaptée au courant |
| 11 | Stop NC logique | [GoTronic – bouton arrêt](https://www.gotronic.fr/art-bouton-arret-urgence-40369.htm) | Exemple à confirmer selon encombrement et fonctionnement du contact à faible courant, aucun pouvoir de coupure traction présumé |
| 13 | Câble USB data | [GoTronic](https://www.gotronic.fr/art-cordon-micro-usb-32141.htm) | Réemploi préférable |
| 15 | SN74AHCT125N | [TME](https://www.tme.eu/fr/details/sn74ahct125n/tampons-transmetteurs-controleurs/texas-instruments/) | Option, pas de 74HC125 en substitution automatique |
| 15 | 2N3904 | [GoTronic](https://www.gotronic.fr/art-transistor-2n3904-1561.htm) | Option, ajouter 4,7 kΩ, 10 kΩ et 100 nF selon schéma |
| 17 | Capteur Hall et aimant | [GoTronic – ST054](https://www.gotronic.fr/art-capteur-a-effet-hall-st054-26119.htm) · [aimants, catégorie](https://www.gotronic.fr/cat-effet-hall-et-ils-1478.htm) | V3 uniquement ; valider niveau logique 3,3 V, montage et équilibrage |

Pour le câblage, récupérer les fils, LED, résistances et connecteurs déjà disponibles avant de commander. Les petits articles vendus en lots peuvent coûter davantage à l'achat que leur coût imputé au prototype.

## 3. Tableau de bord et impression 3D

| ID | Article | Achat |
|---|---|---|
| 16 | Alimentation Pi 3 si absente | [Domadoo](https://www.domadoo.fr/fr/produits-de-domotique/9551-alimentation-officielle-raspberry-pi-5v-25a-raspberry-pi-3-noire-0640522711000.html) |
| 19 | Alimentation station 5 V 3 A total, USB-A + USB-C | [SECOMP](https://www.secomp.fr/fr/item/roline-chargeur-usb-avec-prise-euro-2-ports-type-a-qc30-a-type-c-pd-225w/19111063) ; vérifier 5 V sous charge simultanée, câble/extension USB conformes à chaque carte, aucune négociation de tension supérieure |
| 20 | CYD ESP32-2432S028 | Déjà possédé |
| 21 | PicoBlade 4 voies 1,25 mm 150 mm | [DigiKey](https://www.digikey.fr/en/products/detail/molex/0151340402/6198148) ; câble femelle-femelle à adapter côté S3, vérifier connecteurs CN1/P3 réels ; en A, câble USB data adapté au CYD |
| 12/22 | PETG noir non chargé | [Arianeplast](https://www.arianeplast.com/fr/3d-filament-petg/423-petg-noir-3d-filament-arianeplast-fabrique-en-france.html) ; [Bambu PETG Matte](https://www.atome3d.com/collections/filaments/products/bambu-lab-petg-matte-noir-black-1-75-mm-1-kg) ; utiliser stock existant |
| 12/22 | Entretoises M3 | [GoTronic – catégorie](https://www.gotronic.fr/cat-entretoises-hexagonales-m-f-735.htm) |
| 22 | Inserts M3 | [Ruthex RX-M3x5.7](https://www.ruthex.de/fr/products/ruthex-gewindeeinsatz-m3-100-stuck-rx-m3x5-7-messing-gewindebuchsen) ; longueur à confirmer selon bossages CAO |
| 12/22 | Vis M2/M3, colliers, patins TPU | Réemploi ; longueurs et quantités définitives après CAO, pas de référence prématurée |

## 4. Ordre de commande

1. Vérifier matériel possédé : DFGT et bloc d'origine, Rustler, CYD, Pi 3 et bloc Pi, filament, câbles et passifs.
2. Pour A, deux ESP32 classiques au total et l'IMU ; commencer par le banc volant + radio + capteur.
3. Acheter le buck et le faisceau véhicule après identification batterie/ESC et vérification de la marge d'entrée 5 V. Le buck abaisseur ne peut pas maintenir 5 V si la tension d'entrée devient trop faible.
4. Commander le S3 USB-OTG pour B, l'alimentation station si nécessaire et le faisceau CYD après vérification de sa révision.
5. Reporter Hall, buffer et arrêt traction indépendant à la validation de leurs caractéristiques. L'arrêt indépendant ID 18 n'est pas dimensionné : pas de lien d'achat générique ni d'interrupteur logique en substitution. Aucun ajout de prix fictif.

## 5. Budget indicatif (inchangé)

| Configuration | Fourchette |
|---|---:|
| A avec Pi et alimentation déjà disponibles, hors tableau de bord | 58–99 € |
| B hors alimentation station et tableau de bord | 70–124 € |
| CYD déjà possédé : faisceau et matière/visserie | +5–13 € |
| A avec tableau de bord | 63–112 € |
| B avec tableau de bord | 75–137 € |

Hors options, port, TVA éventuelle non incluse par le vendeur et achat de lots complets. Les prix sont des estimations historiques de conception, non des offres vérifiées. Les URL commerciales sont séparées des liens techniques dans le CSV ; les articles possédés ou non dimensionnés n'ont volontairement pas de lien d'achat obligatoire.

[Retour au README](../README.md) · [BOM CSV](BOM.csv) · [Schémas](../docs/wiring.md)
