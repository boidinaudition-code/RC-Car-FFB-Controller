# RC-Car-FFB-Controller

Piloter une Traxxas Rustler avec un Logitech Driving Force GT et ses deux pédales, avec retour de force fondé sur la télémétrie réelle du véhicule. La vidéo Caddx est déjà opérationnelle et indépendante du projet.

**Statut : conception v0.1 — aucun montage ni firmware encore validé sur le matériel réel.**

## Architecture retenue

- Prototype A (recommandé en premier) : Raspberry Pi 3 ou PC Linux + volant USB + ESP32 passerelle USB série ; ESP32 embarqué + IMU 6 axes + servo/ESC existants.
- Prototype B (objectif autonome) : ESP32-S3 USB Host à la place du Pi et de la passerelle ; même récepteur embarqué et même protocole. Lecture Logitech disponible dans LogiWheelHost ; émission FFB propriétaire à développer et valider.
- Liaison locale bidirectionnelle ESP-NOW, avec arrêt sur perte de liaison. Vidéo indépendante, pas de flux vidéo sur ESP-NOW.
- Volant et pédales conservés intacts, alimentation Logitech d'origine. Le gyro ne commande pas automatiquement le servo : il mesure le mouvement du châssis pour synthétiser le couple du volant.

```mermaid
flowchart LR
  P[Pédales] --> W[Logitech DFGT]
  W <-->|USB HID et FFB| H[Pi Linux ou ESP32-S3 USB Host]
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
| [BOM](hardware/BOM.csv) | Nomenclature et budget indicatif en euros |
| [Plan de validation](docs/test-plan.md) | Essais progressifs et critères d'acceptation |
| [Sources](docs/references.md) | Références techniques et points non confirmés |

## Avant d'acheter

Identifier la variante du Rustler (2WD/4WD, XL-5/VXL/autre), référence ESC, servo, batterie, BEC, connecteur, tension logique et mode de freinage. Vérifier la disponibilité du bloc 24 V d'origine du volant. Ne jamais brancher la batterie de traction directement sur un ESP32. Tester le volant et le failsafe roues levées avant tout roulage. Utiliser uniquement sur un espace privé dégagé, à faible vitesse, avec arrêt accessible.

Budget indicatif prototype A : environ 50–95 € hors Pi, alimentation Pi et composants déjà possédés (détail dans BOM). Prototype B : remplacer Pi et passerelle par une carte USB Host ; coût à confirmer selon carte. Aucune commande effectuée.
