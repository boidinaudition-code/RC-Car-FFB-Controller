# RC-Car-FFB-Controller

Piloter une Traxxas Rustler avec un Logitech Driving Force GT et ses deux pédales, avec retour de force fondé sur la télémétrie réelle du véhicule. La vidéo Caddx est déjà opérationnelle et indépendante du projet.

**Statut : conception v0.3 — aucun montage ni firmware encore validé sur le matériel réel.**

## Architecture retenue

- Prototype A (recommandé en premier) : Raspberry Pi 3 ou PC Linux + volant USB + ESP32 passerelle USB série ; ESP32 embarqué + IMU 6 axes + servo/ESC existants.
- Prototype B (objectif autonome) : ESP32-S3 USB Host à la place du Pi et de la passerelle ; même récepteur embarqué et même protocole. LogiWheelHost/EspUsbHost candidat pour le transport ; le décodage et mode natif DFGT doivent être validés spécifiquement. DFGT Control fournit des références MIT pour le FFB.
- Tableau de bord CYD ESP32-2432S028 possédé, piloté par les boutons du DFGT, dans un boîtier imprimé 3D fixé sur la base immobile. CYD = IHM ; maître Linux/S3 = commandes, radio, FFB et sécurité.
- Liaison locale bidirectionnelle ESP-NOW, avec arrêt sur perte de liaison. Vidéo indépendante, pas de flux vidéo sur ESP-NOW.
- Volant et pédales conservés intacts, alimentation Logitech d'origine. Le gyro ne commande pas automatiquement le servo : il mesure le mouvement du châssis pour synthétiser le couple du volant.

```mermaid
flowchart LR
  P[Pédales] --> W[Logitech DFGT]
  W <-->|USB HID et FFB| H[Pi Linux ou ESP32-S3 USB Host]
  H <-->|UART ou USB série| D[CYD tableau de bord]
  H <-->|USB série si Pi| G[Passerelle ESP32 ou radio S3]
  G <-->|ESP-NOW commandes et télémétrie| C[ESP32 Rustler]
  C --> S[Servo direction]
  C --> E[ESC et moteur existants]
  I[IMU 6 axes] --> C
  V[Caddx indépendant] --> L[Récepteur vidéo existant]
```

## Dossier de conception

| Fichier | Objet |
|---|---|
| [Architecture et choix techniques](docs/architecture.md) | Comparatif, dépendances, trajectoire de développement |
| [Montages et brochages](docs/wiring.md) | Alimentation, câblage, protections, schémas Mermaid |
| [Retour de force](docs/force-feedback.md) | Algorithme, limites physiques, calibration |
| [Protocole et firmware](docs/protocol.md) | Contrats de messages, états, fréquence, sécurité |
| [Tableau de bord CYD](docs/dashboard.md) | Interface, boutons, profils, câblage et protocole local |
| [Boîtier imprimé 3D](hardware/enclosure/README.md) | Cahier des charges et mesures nécessaires |
| [Photos de référence Logitech DFGT](hardware/enclosure/references/README.md) | Galerie, fiche technique, analyse du capot et pistes CAO |
| [BOM CSV](hardware/BOM.csv) | Nomenclature, références, vendeurs et liens d'achat |
| [Guide d'achat](hardware/SHOPPING.md) | Liens directs, alternatives, petits composants et ordre de commande |
| [Plan de validation](docs/test-plan.md) | Essais progressifs et critères d'acceptation |
| [Veille technique et projets comparables](docs/prior-art.md) | Audit des références USB/FFB, projets RC, idées et priorités |
| [Sources](docs/references.md) | Références techniques et points non confirmés |

## Approvisionnement

**[Liste d'achat détaillée avec liens cliquables](hardware/SHOPPING.md)** — mise à jour le 11 décembre 2026.

| Composant | Achat |
|---|---|
| ESP32-DEVKITC-32E (2 pour A, 1 pour B) | [DigiKey](https://www.digikey.fr/fr/products/detail/espressif-systems/ESP32-DEVKITC-32E/12091810) |
| Adafruit LSM6DSOX #4438 | [GoTronic](https://www.gotronic.fr/art-module-6-dof-lsm6dsox-ada4438-31240.htm) |
| Pololu D24V10F5 #2831 | [TME](https://www.tme.eu/fr/details/pololu-2831/onduleurs/pololu/5v-1a-step-down-d24v10f5/) |
| ESP32-S3-USB-OTG (version B) | [Mouser](https://www.mouser.fr/fr/ProductDetail/Espressif-Systems/ESP32-S3-USB-OTG?qs=TCDPyi3sCW2REilQUpYpuw%3D%3D) |

Le guide regroupe également les alternatives, passifs, câbles et fournitures 3D. Ne pas racheter le CYD ni le volant. Disponibilité des cartes à contrôler ; le budget reste indicatif. Faisceau batterie et arrêt traction à définir avant commande.

## Avant d'acheter

Identifier la variante du Rustler (2WD/4WD, XL-5/VXL/autre), référence ESC, servo, batterie, BEC, connecteur, tension logique et mode de freinage. Vérifier la disponibilité du bloc 24 V d'origine du volant. Ne jamais brancher la batterie de traction directement sur un ESP32. Tester le volant et le failsafe roues levées avant tout roulage. Utiliser uniquement sur un espace privé dégagé, à faible vitesse, avec arrêt accessible.

Budget indicatif prototype A : 58–99 € hors Pi, alimentation Pi, matériel possédé et options (détail dans BOM). Prototype B autonome : 70–124 € hors alimentation S3 et options. Prix indicatifs, hors livraison. Aucune commande effectuée.

Option tableau de bord avec CYD possédé : +5–13 € (faisceau, visserie, PETG ; alimentation S3 déjà en option). Budget hors livraison et validation mécanique. Pas d'écran à acheter.

## Résultats de la veille v0.3
Le port autonome est maintenant une piste à tester dès le début, en parallèle de la référence Linux. L'inspection de LogiWheelHost révèle des offsets et masques génériques non validés DFGT et une absence de branche de bascule native dédiée. DFGT Control documente des captures sur notre modèle exact et des tests de rapports FFB. Voir [veille technique](docs/prior-art.md). Le premier jalon est un essai du volant seul sur S3, sans voiture, à faible couple ; le Pi reste le repli. Aucun changement de BOM.
