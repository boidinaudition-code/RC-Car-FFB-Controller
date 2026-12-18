# Guide d'achat — BOM

Recherche du 11 décembre 2026. Liens vers des distributeurs français ou proposant une boutique France. Les prix de BOM.csv restent des enveloppes indicatives par unité/quantité utilisée, pas un panier TTC actualisé. Vérifier stock, TVA, frais de port, minimum de commande et disponibilité au moment de commander. Lot ESP32-S3 N16R8 commandé par le propriétaire ; autres achats non confirmés. Les liens de catégories sont signalés et ne représentent pas une référence validée.

## 1. Composants principaux

| ID | Qté MVP | Désignation | Achat principal | Alternative |
|---|---:|---|---|---|
| 05 | 1 | ESP32-S3 N16R8 double USB-C | Commandé (lot) | URL vendeur non fournie |
| 06 | 1 | Adafruit LSM6DSOX #4438 | [GoTronic](https://www.gotronic.fr/art-module-6-dof-lsm6dsox-ada4438-31240.htm) | [DigiKey](https://www.digikey.fr/fr/products/detail/adafruit-industries-llc/4438/11497501) |
| 07 | 1 | LYMISPIYA MP1584EN mini buck réglable | [Recherche Amazon](https://www.amazon.fr/s?k=LYMISPIYA+MP1584EN+10), lot 10 affiché à 8,99 € | Retenu par propriétaire |
| 14 | 1 | ESP32-S3 N16R8 double USB-C | Commandé (même lot) | URL vendeur non fournie |

Architecture autonome avec deux cartes N16R8 identiques et CYD possédé. Adaptateur OTG possédé (ID 23). Interface VBUS protégée supplémentaire ID 24 uniquement si mesure/protection insuffisante. Voir BOARD_PROFILE.md.

## 2. Petits composants et câbles

| ID BOM | Élément | Lien | Précaution |
|---|---|---|---|
| 08 | Porte-fusible | [GoTronic – catégorie](https://www.gotronic.fr/cat-porte-fusibles-216.htm) | Choisir modèle avec caractéristiques DC adaptées à la batterie |
| 08 | Fusible logique 1 A DC initial (32 V DC typique) | [GoTronic – microfusibles](https://www.gotronic.fr/cat-fusibles-microfuses-1259.htm) | Vérifier tension DC, courant continu et d'appel, courbe, porte-fusible et pouvoir de coupure. 2 A seulement si justifié. |
| 08 | Interrupteur logique | [GoTronic – inverseurs](https://www.gotronic.fr/cat-inverseurs-subminiatures-1284.htm) | ON/OFF, calibre DC suffisant |
| 08 | Connectique batterie | [TRA Shop – catalogue Traxxas](https://www.trashop.eu/adaptateur-traxxas-fr-6485/) | Ne pas acheter un Y pour deux batteries : sens des fiches et dérivation à vérifier |
| 09 | Rallonges servo | [GoTronic – catalogue](https://www.gotronic.fr/cat-rallonges-pour-servos-1965.htm) | JR/Futaba selon connecteur, conserver positif BEC séparé |
| 10 | 470 µF / 16 V | [GoTronic](https://www.gotronic.fr/art-condensateur-radial-470uf-16v-3386.htm) | Polarité, sur le 5 V uniquement |
| 10 | 100 nF | [GoTronic – céramiques](https://www.gotronic.fr/cat-condensateurs-ceramiques-multicouches-353.htm) | Découplage |
| 10 | 220 Ω ×2, 330 Ω ×1, 10 kΩ ×3 minimum | [GoTronic – résistances 1/4 W](https://www.gotronic.fr/cat-resistances-carbone-1-4-w-266.htm) | Lots, prendre valeurs exactes ; autres résistances selon options |
| 10 | LED et fils | [GoTronic – fils](https://www.gotronic.fr/cat-fil-de-cablage-950.htm) | LED standard 3/5 mm de récupération ou à ajouter au panier, section adaptée au courant |
| 11 | Stop NC logique | [GoTronic – bouton arrêt](https://www.gotronic.fr/art-bouton-arret-urgence-40369.htm) | Exemple à confirmer selon encombrement et fonctionnement du contact à faible courant, aucun pouvoir de coupure traction présumé |
| 13 | Câble USB-C data | [Recherche Amazon](https://www.amazon.fr/s?k=cable+USB+A+vers+USB+C+data) | Réemploi préférable, port USB-UART |
| 15 | SN74AHCT125N | [TME](https://www.tme.eu/fr/details/sn74ahct125n/tampons-transmetteurs-controleurs/texas-instruments/) | Option, pas de 74HC125 en substitution automatique |
| 15 | 2N3904 | [GoTronic](https://www.gotronic.fr/art-transistor-2n3904-1561.htm) | Option, ajouter 4,7 kΩ, 10 kΩ et 100 nF selon schéma |
| 17 | Capteur Hall et aimant | [GoTronic – ST054](https://www.gotronic.fr/art-capteur-a-effet-hall-st054-26119.htm) · [aimants, catégorie](https://www.gotronic.fr/cat-effet-hall-et-ils-1478.htm) | V3 uniquement ; valider niveau logique 3,3 V, montage et équilibrage |

Pour le câblage, récupérer les fils, LED, résistances et connecteurs déjà disponibles avant de commander. Les petits articles vendus en lots peuvent coûter davantage à l'achat que leur coût imputé au prototype.

## 3. Tableau de bord et impression 3D

| ID | Article | Achat |
|---|---|---|
| 19 | Alimentation station 5 V 3 A total, USB-A + USB-C | [SECOMP](https://www.secomp.fr/fr/item/roline-chargeur-usb-avec-prise-euro-2-ports-type-a-qc30-a-type-c-pd-225w/19111063) ; vérifier 5 V sous charge simultanée, câble/extension USB conformes à chaque carte, aucune négociation de tension supérieure |
| 20 | CYD ESP32-2432S028 | Déjà possédé |
| 21 | PicoBlade 4 voies 1,25 mm 150 mm | [DigiKey](https://www.digikey.fr/en/products/detail/molex/0151340402/6198148) ; câble femelle-femelle à adapter côté S3, vérifier connecteurs CN1/P3 réels |
| 12/22 | PETG noir non chargé | [Arianeplast](https://www.arianeplast.com/fr/3d-filament-petg/423-petg-noir-3d-filament-arianeplast-fabrique-en-france.html) ; [Bambu PETG Matte](https://www.atome3d.com/collections/filaments/products/bambu-lab-petg-matte-noir-black-1-75-mm-1-kg) ; utiliser stock existant |
| 12/22 | Entretoises M3 | [GoTronic – catégorie](https://www.gotronic.fr/cat-entretoises-hexagonales-m-f-735.htm) |
| 22 | Visserie V0.7 | 2 M4 × 10 (support), 4 M2,5 × 6 (CYD), 4 M2,5 × 8 (façade), rondelles selon besoin ; longueurs indicatives, tester pilotes/taraudages sur coupon |
| 12 | Vis M2/M3, colliers | Véhicule : selon montage IMU et boîtier | 
| 22 | Deux patins TPU et deux sangles | Patins 20 × 18 × 3 mm, sangles compatibles fentes 10,5 × 3,2 mm et ancrage fixe ; tenue à vérifier. Voir [notice V0.7](enclosure/v0.7/README.md) |

## 4. Ordre de commande

1. Vérifier matériel possédé : G29 et alimentation d'origine, Rustler, CYD, filament, câbles et passifs.
2. Lot N16R8 commandé : vérifier cartes à réception, commencer par banc volant seul et contrôle VBUS ; ne pas racheter. Commander IMU si absente.
3. Batterie NiMH 6 cellules confirmée : MP1584EN retenu, à régler sur 5,00 V avant connexion ; vérifier prise ESC/accu et marge de régulation réelle sous charge, fusible logique 1 A initial. Ne pas commander un faisceau Y non compatible.
4. Commander l'alimentation station si nécessaire et le faisceau CYD après vérification de sa révision.
5. Reporter Hall, buffer et arrêt traction indépendant à la validation de leurs caractéristiques. L'arrêt indépendant ID 18 n'est pas dimensionné : pas de lien d'achat générique ni d'interrupteur logique en substitution. Aucun ajout de prix fictif.

## 5. Budget indicatif

Ancienne fourchette obsolète après changement des cartes et du régulateur. Prix du lot N16R8 non communiqué. MP1584EN : 8,99 € les 10 sur capture, soit 0,899 €/module imputé (prix affiché, non facture), pas de total fictif. La BOM conserve estimations unitaires historiques pour le reste, hors livraison et lots complets. Le CYD et l'adaptateur OTG sont possédés. Les liens Amazon de recherche ne garantissent pas stock/prix. Mettre à jour à réception des factures.

[Retour au README](../README.md) · [BOM CSV](BOM.csv) · [Schémas](../docs/wiring.md)

## Complément intégration V0.4/V0.5 et station
Voir [BOM mécanique véhicule](vehicle/BOM.csv) pour les quantités de vis M2/M3, rondelles, butées, sangles et colliers ; ne pas doubler les achats des lignes 12/26. Vérifier emplacement et retenue du 470 µF, fusible, NC, LED, distribution BEC et faisceaux, hors zones mobiles/chaudes. Lignes 27/28 : indicateur station indépendant et antenne/coaxial à identifier ; aucune commande ni modification de coque avant validation propriétaire. Les accessoires électriques déjà listés ne sont pas des achats supplémentaires.
