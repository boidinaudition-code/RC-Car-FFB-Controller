# RC-Car-FFB-Controller

Piloter une Traxxas Rustler avec un Logitech Driving Force GT et ses deux pédales, avec retour de force fondé sur la télémétrie réelle du véhicule. La vidéo Caddx est déjà opérationnelle et indépendante du projet.

**Statut : conception v0.4 — aucun montage ni firmware encore validé sur le matériel réel.**

## Architecture retenue

- Architecture unique : ESP32-S3-USB-OTG au volant, ESP32 DevKitC embarqué et CYD. LogiWheelHost/EspUsbHost et DFGT Control restent des références ; pilote natif DFGT à valider.
- Tableau de bord CYD ESP32-2432S028 possédé, piloté par les boutons du DFGT, dans un boîtier imprimé 3D fixé sur la base immobile. CYD = IHM ; maître S3 = commandes, radio, FFB et sécurité.
- Liaison locale bidirectionnelle ESP-NOW, avec arrêt sur perte de liaison. Vidéo indépendante, pas de flux vidéo sur ESP-NOW.
- Volant et pédales conservés intacts, alimentation Logitech d'origine. Le gyro ne commande pas automatiquement le servo : il mesure le mouvement du châssis pour synthétiser le couple du volant.

```mermaid
flowchart LR
  P[Pédales] --> W[Logitech DFGT]
  W <-->|USB HID et FFB| H[ESP32-S3 USB Host]
  H <-->|UART 3,3 V| D[CYD tableau de bord]
  H <-->|ESP-NOW commandes et télémétrie| C[ESP32 Rustler]
  C --> S[Servo direction]
  C --> E[ESC et moteur existants]
  I[IMU 6 axes] --> C
  V[Caddx indépendant] --> L[Récepteur vidéo existant]
```

## Dossier de conception

| Fichier | Objet |
|---|---|
| [Feuille de route software](docs/ROADMAP.md) | 24 tickets, dépendances, difficulté, livrables, critères d'acceptation |
| [Manifeste tâches](docs/dev-tasks.json) | JSON pour orchestrateur Hermes |
| [Handoff Hermes](docs/HERMES.md) | Consignes de dispatch et portes humaines |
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
| ESP32-DEVKITC-32E (1 exemplaire) | [DigiKey](https://www.digikey.fr/fr/products/detail/espressif-systems/ESP32-DEVKITC-32E/12091810) |
| Adafruit LSM6DSOX #4438 | [GoTronic](https://www.gotronic.fr/art-module-6-dof-lsm6dsox-ada4438-31240.htm) |
| Pololu D24V10F5 #2831 | [TME](https://www.tme.eu/fr/details/pololu-2831/onduleurs/pololu/5v-1a-step-down-d24v10f5/) |
| ESP32-S3-USB-OTG (1 exemplaire) | [Mouser](https://www.mouser.fr/fr/ProductDetail/Espressif-Systems/ESP32-S3-USB-OTG?qs=TCDPyi3sCW2REilQUpYpuw%3D%3D) |

Le guide regroupe également les alternatives, passifs, câbles et fournitures 3D. Ne pas racheter le CYD ni le volant. Disponibilité des cartes à contrôler ; le budget reste indicatif. Faisceau batterie et arrêt traction à définir avant commande.

## Avant d'acheter

Identifier la variante du Rustler (2WD/4WD, XL-5/VXL/autre), référence ESC, servo, batterie, BEC, connecteur, tension logique et mode de freinage. Vérifier la disponibilité du bloc 24 V d'origine du volant. Ne jamais brancher la batterie de traction directement sur un ESP32. Tester le volant et le failsafe roues levées avant tout roulage. Utiliser uniquement sur un espace privé dégagé, à faible vitesse, avec arrêt accessible.

Budget indicatif prototype A : 58–99 € hors Pi, alimentation Pi, matériel possédé et options (détail dans BOM). Prototype B autonome : 70–124 € hors alimentation S3 et options. Prix indicatifs, hors livraison. Aucune commande effectuée.

Option tableau de bord avec CYD possédé : +5–13 € (faisceau, visserie, PETG ; alimentation S3 déjà en option). Budget hors livraison et validation mécanique. Pas d'écran à acheter.

## Développement
Architecture ESP32 autonome uniquement. Commencer par preuve USB/FFB sur banc, sans voiture. Le PC sert uniquement au développement. Aucun firmware livré à ce stade. Voir [roadmap](docs/ROADMAP.md) et [veille](docs/prior-art.md).
