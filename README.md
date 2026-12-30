# RC-Car-FFB-Controller

> **30 décembre 2026 · [Direction sur D1 mini Pro](docs/direction-d1.md)**. La station G29 reste sur ESP32-S3. Le D1 mini Pro est la cible retenue côté voiture pour la direction. Le propriétaire a observé le dialogue radio, les impulsions sur le banc et leur arrêt par D5. [Résultats et captures](docs/evidence/DEV-18-D1-2026-12-30.md) · [Feuille de route](docs/ROADMAP.md#point-20261230). La traction reste déconnectée.

Piloter une Traxxas Rustler 4X4 (châssis 6723 d'après les éclatés) avec un Logitech G29 et son pédalier trois pédales, avec retour de force fondé sur la télémétrie réelle du véhicule. La vidéo Walksnail Avatar Moonlight (Caddx) est déjà opérationnelle et indépendante du projet.

## Prototype historique à deux ESP32-S3

Commencer par le **[guide du prototype et les commandes PowerShell](docs/prototype.md)**. Le profil `RC_PROTOTYPE` relie la station S3, le CYD et la voiture S3 par UART et ESP-NOW chiffré. La première installation permet de vérifier les commandes et de calibrer le LSM6DSOX depuis le volant, sorties inhibées. L’utilisation des sorties demande les mesures du véhicule réel.

Les versions de banc décrites ci-dessous restent indépendantes du prototype. La qualification physique du montage intégré reste à réaliser.

**Banc radio ESP32-S3 ↔ D1 Mini Pro (ESP8266) :** [station G29/CYD](docs/station-d1-radio-banc.md) · [firmware D1](firmware/d1/README.md) · [simulation des deux firmwares](tests/integration/interop/README.md). Ce banc expérimental ne permet ni conduite ni retour de force. Ne pas utiliser l’installateur du prototype à deux S3 pour le D1.

## Firmware intégré `station-s3` V2 (banc G29 USB + UART v5) — 19/12/2026

- **Bascule USB G29 automatique** : détection identité stricte (VID 0x046D, PID 0xC294, bcdDevice 0x1350) → séquence native `F8 0A 00 00 00 00 00` puis `F8 09 05 01 01 00 00` → réénumération C24F/6400. Machine d'états `ModeSwitchState`, 3 tentatives max, budget par **connexion physique** (reset `switch_attempts_` sur nouvelle connexion, `expected_reconnect_` distingue réénumération interne).
- **Mapping par défaut** : pédales (ch0=accélérateur, ch1=frein, ch2=embrayage) et 18 commandes identifiées (Croix, Rond, Carré, Triangle, L1/L2, R1/R2, L3/R3, PS/Options, Share/Create, Pouce, D-pad 4, molette CW/CCW, centre molette) configurés dès `NativeReady`, réinitialisés sur changement `usb_epoch`.
- **File d'événements HID 32 entrées** : circulaire, timestamp/epoch, compteurs `hid_received_`/`hid_dropped_`/`hid_consumed_`/`hid_max_occupancy_`, détection crans molette bits 21/22 (CW/CCW) sans perte silencieuse.
- **Ergonomie approuvée** (19/12) : D-pad G/D pages, H/B sélection ; Croix + centre molette entrée édition/validation ; Rond annulation/retour ; Triangle accueil ; Molette CW/CCW ±1 pas **uniquement en mode édition**.
- **Validité v5 + flags** : `s.validity` bit 1 (`INPUT_AXES`) si pédales OU direction qualifiées ; `s.flags` bit 10 (`BENCH`) = direction non qualifiée (sans 24V). Côté CYD : `steering_qualified = raw_axes_qualified && !BENCH`. Affichage `--` pour valeurs non qualifiées.
- **Robustesse UART/reconnexion** : epochs station/CYD isolés, redémarrages indépendants gérés, réinitialisation état CYD sur changement epoch CYD, erreur RX UART classifiée.
- **Sécurité maintenue** : ARM/ARM_PENDING/FFB/ESP-NOW/ESC/servo/actionneurs interdits ; pas de persistance réglages non qualifiés ; diag-g29 indépendant et manuel.

## Firmware intégré `station-s3` V1 (banc isolé) — 19/12/2026

- **Intégration banc** : `firmware/station-s3` réunit le pilote USB Host partagé (`components/usb_transport`, mutualisé avec `firmware/diag-g29` qui reste indépendant), le décodeur HID (`components/g29_input`), le cœur métier/sécurité (`components/station_core`), la navigation CYD par D-pad, les paramètres en RAM et la liaison UART v5 (`GPIO17 TX / GPIO18 RX`, 115200 bauds) vers `firmware/dashboard-cyd`.
- **Sécurité de banc** : `ARM`/`ARM_PENDING`, FFB actif, ESP-NOW, commandes ESC/servo/actionneurs et persistance NVS des paramètres non qualifiés sont strictement interdits par le code et vérifiés par tests natifs (`station_core_test`).
- **Correctif esthétique CYD** : `components/cyd_ui/src/render.cpp` remplace les indicateurs réduits des pages restreintes par des carrés creux 6×6 (`stroke_rect`).
- **Procédures, commandes PowerShell et protocole d'essais** : voir [docs/station-s3-v1.md](docs/station-s3-v1.md).

## Migration G29 — décision du 18/12/2026

Le G29 remplace définitivement le DFGT. Voir [plan de migration USB/HID/FFB](docs/g27-migration.md). Les références DFGT restantes, les anciens mappings et la CAO V0.7 sont historiques et non qualifiés pour le G29. Aucun ARM ni FFB actif avant qualification G29. Architecture radio et CYD inchangée.

## Développement CYD avancé — 18/12/2026

Deux firmwares CYD partageant un moteur graphique commun (`components/cyd_ui`) :

- **dashboard-cyd-demo** : démonstration autonome, 5 pages complètes, données synthétiques évolutives, simulation IMU wizard, scénarios FAILSAFE/STOP/degraded, interface série USB de test, indication permanente **DEMO**. Cible `esp32`, flash 4 MiO, partitions corrigées.
- **dashboard-cyd** : interface définitive connectée à la station ESP32-S3 via UART v5 (115200 8N1, GPIO22 RX / GPIO27 TX), sans données fictives, exploitations snapshots/diag, détection pertes liaison, navigation commandée par station, CYD_OK conditionnel. Cible `esp32`, flash 4 MiO.

Architecture graphique : résolution native 320×240 paysage, pilote ST7789 conservé (BGR, DMA stripes 8 lignes, GPIO21 backlight), fond anthracite (#101216), texte blanc/gris, cyan interactif, vert prêt/actif, ambre avertissement, rouge défaut/STOP/FAILSAFE, grands chiffres, contraste élevé, sans décoration superflue. 5 pages : Conduite, Réglages rapides, FFB avancé, Télémétrie, Système (avec assistant calibration IMU guidé 10 étapes per `docs/imu-calibration-cyd.md`).

## Décodeur HID Logitech G29 — 18/12/2026

Identité validée physiquement :
- Mode compat : VID 0x046D, PID 0xC294, bcdDevice 0x1350
- Mode natif : VID 0x046D, PID 0xC24F, bcdDevice 0x6400

Interface HID native : interface 0, EP IN 0x81 (16 octets), EP OUT 0x01 (64 octets), descripteur 123 octets. Rapport d'entrée 12 octets sans Report ID : D-pad (bits 0-3), 25 boutons (bits 4-28), padding (29-31), direction LE16 (octets 4-5), 3 pédales inversées (octets 6-8, 255=repos, 0=enfoncé), 3 octets vendor (9-11). Bascule native `F8 0A...` → `F8 09 05 01 01 00 00` validée, ne pas modifier sans preuve.

Composant `components/g29_input` : décodeur `decode_native_report`, normalisation pédales `pedal_byte_to_permille`, conversion `to_wheel_input` avec drapeaux de qualification explicites (pas d'ARM/FFB sans qualification complète). Tests natifs : longueurs invalides, rapport au repos observé `080000000000ffffff808010`, D-pad/boutons/direction/pédales, qualification partielle vs complète.

Script de qualification physique : `tools/g29_qualification.py` (Python + pyserial, capture guidée 15 étapes, export JSON).

## Architecture retenue

- Architecture unique : deux ESP32-S3 N16R8 identiques (lot commandé), un au volant et un embarqué, et CYD. LogiWheelHost/EspUsbHost et G29 : pilote natif G29 à adapter et qualifier.
- Tableau de bord CYD ESP32-2432S028 possédé, piloté par les boutons du G29, dans un boîtier imprimé 3D V0.7 sur support U fixe à deux appuis sur le capot immobile, retenu mécaniquement. CYD = IHM ; maître S3 = commandes, radio, FFB et sécurité.
- Liaison locale bidirectionnelle ESP-NOW, avec arrêt sur perte de liaison. Vidéo indépendante, pas de flux vidéo sur ESP-NOW.
- Volant et pédales conservés intacts, alimentation Logitech d'origine. Le gyro ne commande pas automatiquement le servo : il mesure le mouvement du châssis pour synthétiser le couple du volant.

```mermaid
flowchart LR
  P[Pédales] --> W[Logitech G29]
  W <-->|USB HID et FFB| H[ESP32-S3 N16R8 USB Host]
  H <-->|UART 3,3 V| D[CYD tableau de bord]
  H <-->|ESP-NOW commandes et télémétrie| C[ESP32-S3 N16R8 Rustler]
  C --> S[Servo direction]
  C --> E[ESC et moteur existants]
  I[IMU 6 axes] --> C
  V[Caddx indépendant] --> L[Récepteur vidéo existant]
```

## Dossier de conception

| Fichier | Objet |
|---|---|
| [Registre des décisions et audit](docs/decisions.md) | Choix acquis, écarts corrigés, arbitrages et mesures restantes |
| [Instructions des agents](AGENTS.md) | Règles communes obligatoires, architecture, Git, tests et sécurité |
| [Feuille de route software](docs/ROADMAP.md) | 24 tickets, dépendances, difficulté, livrables, critères d'acceptation |
| [Manifeste tâches](docs/dev-tasks.json) | JSON pour orchestrateur Hermes |
| [Handoff Hermes](docs/HERMES.md) | Consignes de dispatch et portes humaines |
| [Lancement Hermes](docs/launch-hermes.md) | Prompt final, 10 vagues, décisions ouvertes et procédure idempotente |
| [Plan de dispatch](docs/dispatch-plan.json) | Responsabilités, fichiers, preuves et lectures pour les 24 cartes |
| [Audit de préparation](docs/reviews/preparation-audit-v4.json) | Reproductibilité et contrôles du dépôt, pas validation firmware |
| [Architecture et choix techniques](docs/architecture.md) | Comparatif, dépendances, trajectoire de développement |
| [Profil matériel v0.6](hardware/BOARD_PROFILE.md) | Cartes commandées, GPIO, USB Host, alimentation et cibles IDF |
| [Montages et brochages](docs/wiring.md) | Alimentation, câblage, protections, schémas Mermaid |
| [Retour de force](docs/force-feedback.md) | Algorithme, limites physiques, calibration |
| [Contrats logiciels v5 candidats](docs/contracts.md) | Cible radio/UART stricte, interfaces natives, sessions et configuration ; [vecteurs v5](tests/fixtures/contracts/v5.json), [régressions v4 intactes](tests/fixtures/contracts/v4.json) |
| [Diagnostic et maintenance](docs/diagnostics.md) | Console locale, procédures par carte, [journaux JSONL](docs/log-format.md) et [fixtures](tests/fixtures/diagnostics/v1.json) |
| [Simulation système](docs/simulation.md) | Banc virtuel, 25 scénarios exécutés sur référence abstraite ; [résultats](tests/fixtures/system/v1.json) |
| [Calibration IMU guidée sur CYD](docs/imu-calibration-cyd.md) | Décision du 12/12/2026 : 10 étapes sans PC ; extension v5 à geler avant S1, v4 historique | 
| [Assistant de calibration](docs/calibration.md) | Volant, pédales, servo, ESC, IMU, stockage et [oracles](tests/fixtures/calibration/v1.json) |
| [Arbitrages de conduite v4](docs/driving-v4.md) | Gain/profils live qualifiés, courbes, mode dégradé, préférence et autosave |
| [Profils et courbes](docs/driving-profiles.md) | SOFT, ROUTE, TERRE ajustés sur 42 replays ; [comparaison](tests/fixtures/profiles/comparison-v1.json), courbes expo/progressivité v4 |
| [Modèle FFB v1](docs/force-feedback.md) | Chaîne IMU, effets, protections et [traces synthétiques](tests/fixtures/ffb/model-v1.json) |
| [Registre des paramètres](config/parameters.json) | 14 paramètres v4, calibration et constantes ; [sémantique](docs/parameters.md), [116 oracles](tests/fixtures/parameters/scenarios-v1.json) |
| [Matrice de sécurité](docs/safety-matrix.md) | Transitions, 16 défauts, priorités et [69 scénarios de test](tests/fixtures/safety/scenarios-v1.json) |
| [Protocole et firmware](docs/protocol.md) | Synthèse radio, états, fréquence, sécurité |
| [Tableau de bord CYD](docs/dashboard.md) | Interface, boutons, profils, câblage et protocole local |
| [Spécification ergonomique CYD](docs/ui-preview.md) | UX v0.2 : 5 pages directes, boutons G29 à valider, réglages, profils, alertes et [8 maquettes SVG](docs/ui/cyd-wireframes.svg) |
| [Boîtier imprimé 3D](hardware/enclosure/README.md) | Conception mécanique V0.7 et consignes de montage |
| [Intégration mécanique véhicule](hardware/vehicle/README.md) | Rustler 4X4 6723, vidéo V0.6 GM3 sur platine V0.4 et commande V0.5 |
| [Roadmap véhicule](hardware/vehicle/ROADMAP.md) | Gabarits, cohabitation, essais physiques et preuves |
| [CAO V0.7](hardware/enclosure/v0.7/) | STEP, notice et rapport de validation numérique |
| [Roadmap mécanique](hardware/enclosure/ROADMAP.md) | Avancement et portes de prototypage |
| [Photos de référence Logitech G29](hardware/enclosure/references/README.md) | Galerie, fiche technique, analyse du capot et pistes CAO |
| [BOM CSV](hardware/BOM.csv) | Nomenclature, références, vendeurs et liens d'achat |
| [Guide d'achat](hardware/SHOPPING.md) | Liens directs, alternatives, petits composants et ordre de commande |
| [Plan de validation](docs/test-plan.md) | Essais progressifs et critères d'acceptation |
| [Veille technique et projets comparables](docs/prior-art.md) | Audit des références USB/FFB, projets RC, idées et priorités |
| [Sources](docs/references.md) | Références techniques et points non confirmés |

## Approvisionnement — v0.6

G29 retenu ; prix et réception non confirmés.

**[BOM](hardware/BOM.csv) · [Guide d'achat](hardware/SHOPPING.md) · [Profil matériel](hardware/BOARD_PROFILE.md)**

| Composant | Statut |
|---|---|
| ESP32-S3 N16R8 double USB-C, type DevKitC-1 | Lot commandé, 2 cartes affectées au projet |
| CYD ESP32-2432S028 et adaptateur USB-C OTG vers USB-A femelle | Possédés |
| Traxxas Rustler 4X4 (6723 d'après éclatés), Avatar Moonlight | Possédés |
| Batterie traction NiMH 6 cellules 7,2 V | Confirmée |
| Adafruit LSM6DSOX #4438 | [GoTronic](https://www.gotronic.fr/art-module-6-dof-lsm6dsox-ada4438-31240.htm), achat non confirmé |
| Module buck MP1584EN LYMISPIYA, réglé 5 V | Retenu par le propriétaire ; [recherche Amazon](https://www.amazon.fr/s?k=LYMISPIYA+MP1584EN+10), lot de 10 affiché à 8,99 € sur la capture |
| Fusible logique 1 A DC | À valider après mesures |
| Interface VBUS protégée additionnelle | Conditionnelle au contrôle du port OTG |

Le prix réel du lot n'est pas communiqué ; l'ancien budget 70–124 € ne s'applique plus. Les montants unitaires connus ou estimés restent dans la BOM ; total complet à recalculer sur factures. Ne pas racheter les cartes, le CYD ou l'adaptateur OTG.

## Avant de brancher

[Banc station seule : capture USB passive du G29 (chemin historique station-dfgt, maintenant diag-g27)](docs/usb-capture.md) — projet optionnel, sans commande ni retour de force. Les contrôles VBUS restent à la charge du propriétaire.

Identifier ESC, servo, prise de batterie et BEC. Régler le MP1584EN à 5,00 V avant connexion, mesurer 5 V sous charge, vérifier comportement du NiMH à basse tension et fusible. Côté volant, vérifier VBUS 5 V protégé au port natif et absence de retour vers le port de programmation ; l'adaptateur seul ne garantit pas l'alimentation USB Host. Le bloc Logitech reste indépendant. GPIO de référence et procédures : [BOARD_PROFILE.md](hardware/BOARD_PROFILE.md). Ne jamais brancher la batterie directement sur un ESP32. Aucun essai roulant sans validation des portes matérielles.

## Développement
Architecture ESP32 autonome uniquement : station-s3 et car ciblent esp32s3, dashboard-cyd cible esp32. Les 24 tickets Hermes sont conservés ; 49 dépendances approuvées ; les spécifications matérielles des tickets sont actualisées. Commencer par DEV-01 (trois builds minimaux), puis DEV-02 (gel contrats et arbitrages), avant développement parallèle et preuve USB/FFB sur banc sans voiture. Préparation 11/11 ; aucun firmware validé. Les trois liens supplémentaires sont approuvés et intégrés ; voir lancement Hermes. Le PC sert uniquement au développement. Aucun firmware livré à ce stade. Voir [roadmap](docs/ROADMAP.md) et [veille](docs/prior-art.md).

## CAO mécanique — V0.7

**V0.7 — historique DFGT, montage G29 non validé ; conception approuvée par le propriétaire le 11 décembre 2026 ; prototype numérique, validation physique non réalisée.**

Boîtier compact 104 × 64 × 33,5 mm (38,5 mm avec casquette), CYD 86 × 50 mm et ESP32-S3 N16R8 superposés, écran bas incliné de 20°, support U fixe monobloc (89 × 24,5 × 17,146 mm) à deux appuis espacés de 72 mm et patins TPU 20 × 18 × 3 mm. Connecteur d'antenne externe arrière bas : passage Ø6,5 mm, lamage Ø12 mm, assise 1,5 mm, référence réelle à confirmer. Sans coulisse ni perçage du Logitech. Deux vis M4 de fixation du boîtier au support et retenue positive par sangles obligatoire.

Modèle du G29 approximatif, enveloppes électroniques nominales. Les contrôles numériques précédents ont validé les solides et les paires testées, pas le montage réel : vérifier ajustement, ventilation, accès USB/OTG et écrou d'antenne, passage du coaxial, débattement des commandes et mains, visibilité et retenue mécanique. Aucun FFB avec boîtier monté avant contrôles préalables de retenue, dégagement et sécurité électrique ; essais thermiques, vibratoires et RF encore à réaliser.

[Ouvrir le dossier CAO](hardware/enclosure/v0.7/) · [Roadmap mécanique](hardware/enclosure/ROADMAP.md).

**Conduite v4 :** START maintenu 1 s pour armer après neutralité et santé confirmées ; aucun bouton maintenu en conduite, palettes réservées. SELECT désarme, GT STOP, NC et failsafes automatiques conservés. Le lâcher des mains seul n'arrête plus la voiture. Les trois firmwares doivent partager le contrat v4.

Licence [MIT](LICENSE) pour le projet original ; conserver licences et notices tierces. V4 approuvée : plage 270° à qualifier, expo35/progress50, frein proportionnel sans reverse qualifié, FFB et réglages live qualifiés, CYD seul dégradé avec indication indépendante. Aucune reprise automatique. Préflight Node avant dispatch, agents non lancés. Revue DEV-02 et portes humaines obligatoires.

## Correctifs audit v4

[Plan et interfaces de responsabilité](docs/audit-corrections-v4.md) ; [états CYD complémentaires](docs/ui/audit-states-v4.svg). Préflight automatique sur PR ; preuves liées au SHA dans Actions. Les contrôles abstraits ne lèvent aucune porte humaine. Les agents restent non lancés.

## CAO embarquée — vidéo V0.4 et commande V0.5 (12/12/2026)

[Ouvrir le dossier véhicule](hardware/vehicle/README.md). Platine avant quatre points (33 / 44,70 mm, distance longitudinale 39,50 mm); Moonlight M2 20/25 mm et caméra H40/H55. Commande à deux niveaux 86 × 51,8 × 42 mm : IMU et MP1584EN sur socle rigide, ESP32 sur plateau amovible. Entraxe 44 mm issu du boîtier RX **déporté**, pas du 6724 d'origine. V0.5 supplante le support RX adaptable de V0.4. Audits locaux 126/126 et 148/148, non physiques. Ancrages conjoints, hauteur carrosserie, retrait batterie, retenue des câbles, thermiques et RF restent ouverts. Ne pas modifier le rail vidéo existant sans qualification ; 7,4 V minimum annoncé pour Moonlight, jamais sur 5 V logique. Voir [inventaire des fichiers](hardware/vehicle/ARTIFACTS.md) et [roadmap véhicule](hardware/vehicle/ROADMAP.md). Aucun agent lancé, aucune modification du protocole v4 ni du DAG.

## Correctifs audit du 12/12/2026
[Rapport et suivi](docs/audit-corrections-2026-12-12.md) ; [manifeste CAO véhicule](hardware/vehicle/artifacts-manifest.json). Navigation V4 harmonisée, tests abstraits de persistance renforcés, preuves RV2–RV7 rattachées aux cartes existantes. Archives V0.4/V0.5 récupérées et vérifiées, 20 STEP réimportés et 16 STL contrôlés. Les 39 exports manquants ont été publiés à l'identique ; les 46 fichiers d'origine (hors notices Git) sont inventoriés avec SHA256. Aucune qualification matérielle revendiquée.

## Évolution vidéo V0.6 — GM3
[Support GM3 antivibratoire](hardware/vehicle/v0.6/README.md) : les oreilles H40/H55 ne sont plus la cible. Adaptateur sur pad V0.4, quatre isolateurs et plateau flottant prépercé 41 × 8,5 mm selon plans GM3 V1/V2, ajustement à contrôler. VTX et commande V0.5 conservés; rail vidéo à requalifier, aucun essai physique ni volume balayé validé. Exports prototypes remis hors Git; source paramétrique dans V0.6. Aucun changement Hermes.
