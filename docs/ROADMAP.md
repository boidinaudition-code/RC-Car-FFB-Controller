# Roadmap software — architecture ESP32 autonome v0.6

<a id="point-20261230"></a>
## 30 décembre 2026 · Direction du Rustler sur D1 mini Pro

La station ESP32-S3 et le CYD sont conservés. Le propriétaire a retenu le D1 mini Pro côté voiture pour les travaux de direction. Les jalons du prototype à deux S3 restent des références distinctes.

- [x] Reprendre les profils locaux PWM, STOP, UARTDIAG, servo, capture et pilote, avec le pilote G29 et les essais croisés.
- [x] Documenter la boucle de mesure à 1 kΩ, la coupure sans reprise et le dialogue radio rapportés par le propriétaire. Le défaut initial unique `00006` est absent des trois [captures STOP après correction](evidence/DEV-18-D1-2026-12-30.md).
- [x] Tester les candidats station et D1 ensemble sur hôte, jusqu’à une sortie de direction simulée.
- [ ] Mesurer le signal d’origine et vérifier les limites électriques et mécaniques de la direction. Voir le [parcours de direction](direction-d1.md).
- [ ] Intégrer le pilotage réel après qualification des prérequis. Le banc radio existant reste à consignes nulles. Pas de traction ni de validation automatique des portes G1/G2.

## État antérieur au changement de cible du 30 décembre 2026 — après la [PR #23](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/pull/23)

**Le logiciel du prototype est intégré, pas encore qualifié pour rouler.** Les trois configurations ci-dessous répondent à des questions différentes. Les jalons datés plus bas conservent l’historique du projet.

| Configuration | Acquis dans `main` (`f91f2fd`) | Ce qui reste à démontrer |
| --- | --- | --- |
| [G29 sur banc, DEV-07](g29-ffb-drive-v5-3.md) | La V5.3 permet de régler le ressort de recentrage sur 270°. | Ce réglage local ne valide pas le retour de force piloté par les mouvements de la voiture. |
| [Station S3 et D1 Mini Pro, DEV-18](station-d1-radio-banc.md) | Les deux firmwares dialoguent en simulation, sans actionnement. | Échanges réels rapportés depuis par le propriétaire. Les journaux corrélés ne sont pas joints. La cible de direction évolue comme indiqué ci-dessus. |
| [Prototype Rustler, DEV-18](prototype.md) | La station lit le G29, pilote le CYD par UART et échange avec la S3 voiture par ESP-NOW chiffré. L’assistant de calibration du LSM6DSOX est intégré. | Qualifier la chaîne complète sur le châssis, depuis le capteur jusqu’à l’affichage. |

### Résultat reproductible du 30 décembre

Le [test natif S3 ↔ D1](../tests/integration/interop/README.md) a réussi sur un export Git de `f91f2fd`. Dans le scénario `--ack-stall`, le simulateur a échangé 200 commandes et 200 télémétries. Il a détecté le blocage des acquittements malgré la réception de trames. Le test du STOP D5 simulé a également réussi. Ces résultats ne mesurent ni la portée radio ni le délai d’arrêt physique.

### Prochains essais du prototype à deux S3

- [ ] Après les contrôles électriques préalables, confirmer la liaison voiture sur le CYD, armement, FFB et PWM inhibés.
- [ ] Calibrer l’IMU, relire la révision enregistrée et vérifier que la page Télémétrie suit les mouvements du châssis. Archiver les observations et les journaux.
- [ ] Après validation des prérequis du [guide de montage](prototype.md), contrôler la direction électriquement puis mécaniquement. Garder la traction déconnectée pendant ces essais.
- [ ] Traiter la traction en dernier, après les mesures et validations requises. Ce point d’avancement ne vaut pas autorisation de roulage.

## Historique et plan de référence

**Migration G29 (18/12/2026) :** le G29 est la cible unique ; les mappings, qualifications et références DFGT ci-dessous sont historiques et ne font pas foi pour le G29. Voir [spécification prioritaire](g27-migration.md). Aucun ARM/FFB avant qualification G29.

**Station intégrée G29 V2 — LIVRÉE 19/12/2026** (commit `4fe3a7c`, CI run `50497416338` 9/9 verts) :
- Bascule USB G29 automatique (identités strictes, machine d'états, budget par connexion physique)
- Mapping par défaut pédales (0,1,2) + 18 boutons physiques
- File HID 32 entrées robuste + détection crans molette (bits 21/22)
- Ergonomie approuvée : D-pad pages/sélection, Croix+centre molette édition/validation, Rond annulation/retour, Triangle accueil, molette CW/CCW ±1 pas en édition uniquement
- Validité v5 (bit 1 INPUT_AXES) + flag BENCH (bit 10, direction non qualifiée sans 24V)
- Robustesse UART/reconnexion : epochs isolés, redémarrages indépendants station/CYD
- Tests natifs 52/52, CI ESP-IDF 9/9
- Outil `tools/g29_qualification_v2.py`
- Reflash requis : station-s3 (COM6) ET dashboard-cyd (COM5)

**Évolution demandée le 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md), 10 étapes, sans PC en usage normal. Socle v4 inchangé pour reproductibilité ; extension v5 à geler/revoir avant S1. Aucun lancement d'agents ni validation matérielle.


Décision utilisateur du 11/12/2026 : aucun Raspberry Pi, aucune passerelle Linux en exploitation ni firmware de repli Pi. PC de développement autorisé pour compilation, flash, tests natifs et captures USB facultatives. Caddx indépendant. Cette feuille de route définit du travail à faire, aucun firmware compilé ni testé ici.

**Objectif MVP :** deux ESP32-S3 N16R8 identiques (station et récepteur) et CYD 320x240 ; volant G29 trois pédales et levier de vitesses, FFB synthétique IMU, interface depuis les boutons, arrêt sûr sur défaut. Pas d'autonomie véhicule, marche arrière, vitesse estimée, OTA ou extension de portée. Les spécifications de sécurité et plafonds existants restent applicables.

## Matériel de référence v0.6
Lire [hardware/BOARD_PROFILE.md](../hardware/BOARD_PROFILE.md) avant DEV-01. Deux N16R8, station et véhicule ciblent esp32s3, CYD cible esp32. L'ancien matériel WROOM-32E et la carte S3-USB-OTG dédiée sont abandonnés. GPIO véhicule 8/9 I2C, 4/5 PWM, 6 arrêt, 7 LED, 10 buffer ; station 17/18 UART et 19/20 USB. Les portes matérielles DEV-08/21 valident VBUS, alimentation et cartes réelles. Batterie NiMH 7,2 V, MP1584EN ajustable réglé 5,00 V, fusible initial 1 A. Matériel inchangé ; DAG v4 approuvé et périmètre logiciel selon driving-v4.md.

## Coordination avec le boîtier V0.7

Conception mécanique approuvée par le propriétaire le 11/12/2026 : support fixe en U, boîtier compact 104 × 64 × 33,5 mm, passage d'antenne externe. Voir [CAO](../hardware/enclosure/v0.7/) et [roadmap mécanique](../hardware/enclosure/ROADMAP.md). Les portes physiques M8/M9 restent ouvertes ; vérifier câblage, ventilation, retenue positive et dégagement hors tension avant essais FFB avec boîtier monté. La validation numérique ne remplace ni DEV-08 ni DEV-21. La mécanique et les 24 tickets restent inchangés ; trois liens DAG approuvés au QCM, aucune architecture électrique changée.

## Spécification ergonomique CYD

Voir [UX v4 et critères d'acceptation](ui-preview.md) et [maquettes SVG](ui/cyd-wireframes.svg). DEV-02 préserve les champs v4 de [contracts.md](contracts.md) comme référence historique et gèle les champs et validités de la cible v5 avant implémentation ; DEV-06/08 confirment les commandes HID et l'ergonomie physique GT/SELECT ; DEV-14 gère validation/annulation et NVS ; DEV-15 implémente le cycle horizontal D-pad, sélection verticale, molette, Enter, Rond/Triangle et verrouillages, START maintenu, SELECT désarmement, GT STOP et Carré FFB OFF ; DEV-16 rend les cinq pages, pagination, édition et défaut ; DEV-17 garantit la fraîcheur des données et la santé du rendu ; DEV-21 vérifie lisibilité et réactivité sur le matériel réel. Trois liens DAG approuvés, 24 tickets et plafonds inchangés ; courbes expo/progressivité intégrées v4, statistiques et profils avancés hors MVP.

## Stack proposée (décision à confirmer par DEV-01)
ESP-IDF stable compatible avec les deux cibles MCU et trois firmwares, C++17, FreeRTOS, CMake ; composant USB HID host Espressif sur S3, esp_lcd/TFT et éventuellement LVGL selon RAM et révision CYD, I2C LSM6DSOX, NVS, tests natifs CMake/CTest et CI GitHub. Épingler les versions exactes après preuve de compilation. Préférer composants natifs à trois frameworks divergents. [USB Host Espressif](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/usb_host.html) ; [exemple HID](https://github.com/espressif/esp-idf/tree/master/examples/peripherals/usb/host/hid). Références DFGT dans prior-art.md. Aucun code tiers importé sans vérifier droits et conserver notices ; licence MIT approuvée ; conserver notices des tiers.

```text
firmware/
  station-s3/       # ESP32-S3 USB, FFB, radio, menus, config
  car/              # ESP32-S3 IMU, sorties, radio, sécurité
  dashboard-cyd/    # ESP32 écran, UART, états
components/         # contracts, wire, safety, ffb_model, radio
tests/
  native/           # tests sans matériel
  fixtures/         # vecteurs, captures, traces
  integration/
  system/
  hil/              # protocoles banc, pas d'action automatique
tools/replay/
docs/evidence/      # résultats physiques apportés par propriétaire
```

## Instructions à l'orchestrateur

Passation finale : [launch-hermes.md](launch-hermes.md), [dispatch-plan.json](dispatch-plan.json), [audit de préparation](reviews/preparation-audit-v4.json). Les 24 IDs et 49 liens restent canoniques ; trois liens supplémentaires approuvés et appliqués. DEV-01 peut démarrer sur autorisation propriétaire ; DEV-02 gèle interfaces/ownership et arbitre avant dispatch S1. Les 10 vagues ne sont pas un calendrier ni une barrière artificielle. Les modèles de référence ne sont pas des builds firmware.
Lire [AGENTS.md](../AGENTS.md) et [registre des décisions](decisions.md) avant dispatch ; les arbitrages OPEN restent à résoudre dans les tickets existants.
Le fichier [dev-tasks.json](dev-tasks.json) est le manifeste canonique des 24 cartes. JSON générique, pas un format d'import natif garanti Hermes. Créer une carte par ID, découvrir les profils réellement disponibles, choisir selon role et difficulty ; créer les parents avant enfants, conserver la table ID local -> ID Hermes et créer uniquement les dépendances de depends_on. Utiliser les outils Kanban de la version installée, pas de nom d'agent inventé. Voir [documentation Hermes](https://github.com/NousResearch/hermes-agent/blob/main/website/docs/user-guide/features/kanban.md). Pas de création de cartes doublons à la relance. DEV-02 gèle et fait revoir le contrat actif v5 avant parallélisation ; [contracts.md](contracts.md) et les [fixtures v4](../tests/fixtures/contracts/v4.json) documentent le socle historique ; ne pas modifier les interfaces indépendamment. Dépendances d'implémentation et preuves matérielles sont distinctes ; human_gate bloque la suite jusqu'à preuve du propriétaire. Ne pas assigner ces portes à un agent comme s'il pouvait manipuler le matériel.

Difficulté 1–2 : routine/documentation ; 3 : développeur confirmé ; 4 : spécialiste (C++ embarqué, radio, contrôle, test) ; 5 : expert du domaine + revue indépendante. Ce sont des niveaux, pas des durées. Priorité MVP ; toute évolution hors périmètre attend une décision utilisateur.

Une branche par tâche, par exemple dev/DEV-06-g27-input. Respecter les périmètres fichiers ; seul orchestrateur/intégrateur coordonne changements communs. PR = ID, objectif, diff, tests réellement exécutés et résultats, limites et liens vers preuves. CI verte n'est pas preuve matérielle. Jamais de merge automatique d'un changement critique ; ne pas inventer un résultat. Le propriétaire est seul responsable des manipulations physiques, de l'autorisation de roulage et de publication release. Si défaut critique, corriger dans la carte/PR existante (nouvel ID seulement après accord) et bloquer le ticket aval ; ne pas contourner le DAG.

## Jalon logiciel sans matériel

Le développement jusqu’à **DEV-20 inclus** se fait sans intervention physique du propriétaire. Sont compris les fondations, le gel et la revue du v5 strict par DEV-02, les composants, les trois firmwares et leur intégration virtuelle. **DEV-08 (G1)** est une branche de qualification : elle ne bloque ni l’intégration logicielle ni DEV-20. Les 24 tickets, 49 liens et critères de qualification restent inchangés.

- Utiliser des jeux de données identifiés par provenance, des interfaces factices et des horloges injectées. Compiler les trois cibles ESP-IDF, exécuter les tests natifs et système avec le C++ de production et faire relire les changements critiques. Pour les inconnues matérielles, documenter les hypothèses, garder les fonctions non qualifiées verrouillées et couvrir leur refus par des tests. Aucune mesure, capture réelle, connexion, manipulation ou opération de flash ne conditionne l’acceptation du jalon logiciel.
- Livrable du jalon : SHA intégré, configurations et artefacts de compilation identifiables, résultats de CI et de tests natifs/système, matrice PASS/FAIL/SKIP par niveau, et liste des preuves matérielles manquantes. Tout contrôle logiciel obligatoire non exécuté bloque DEV-20. Les oracles qui exigent un banc réel (dont V4-I15 à V4-I17) sont **reportés, non exécutés** pour DEV-20 : ils restent obligatoires à leurs portes respectives et ne sont jamais PASS par simulation. Les artefacts sont des candidats de validation, pas des firmwares autorisés à actionner ou à rouler.
- G1 et G2 restent à qualifier sur matériel, G3 reste un audit indépendant avec les preuves exigées et G4 reste un essai supervisé. M8/M9 et RV2–RV7 sont conservées. Sans campagne matérielle distincte, pas de qualification physique, d’essai roulant ni de publication DEV-24 ; l’accord de publication reste séparé. Aucun agent n’actionne le matériel. L’absence de matériel ne bloque pas la voie logicielle ; les autres prérequis, revues et tests obligatoires restent applicables.

## Phases et portes
- S0 : fondations + contrats.
- S1 : composants isolés en parallèle (USB, IMU, FFB math, UI, sécurité, config).
- S2 : transports et modules spécialisés ; G1 preuve du volant réel.
- S3 : assemblage firmwares.
- S4 : système virtuel ; G2 banc réel moteur déconnecté.
- G3 audit indépendant ; G4 essais roulants très lents avec propriétaire.
- S5 release seulement après validation G4. Les portes G1/G2/G4 ne sont pas automatisables.

```mermaid
flowchart TD
  A[DEV-01 Fondations] --> B[DEV-02 Contrats]
  B --> C[USB G29 + FFB]
  B --> D[IMU + sécurité + radio]
  B --> E[CYD + profils]
  B --> F[Modèle FFB + replay]
  C --> G[G1 banc volant]
  C --> H[Station S3]
  D --> I[Firmware voiture]
  E --> H
  F --> H
  H --> J[Tests système virtuels]
  I --> J
  G --> K[G2 banc intégré]
  J --> K
  K --> L[G3 revue]
  L --> M[G4 essais propriétaire]
  M --> N[Release]
```

## Cartes de développement

### DEV-01 — Fondations et versions
**Difficulté : 3/5** · Profil : build · Phase : S0 · Dépendances : aucune

**Justification de difficulté :** Trois cibles et gestion de versions/CI.

**But et travail :** Rendre les trois firmwares reproductibles avec ESP-IDF, C++17 et tests natifs CMake/CTest : station-s3 et car IDF_TARGET=esp32s3 (N16R8 16 MiB flash, 8 MiB PSRAM octale), dashboard-cyd IDF_TARGET=esp32. Vérifier support USB host HID S3, esp_lcd/driver CYD et LSM6DSOX, puis épingler versions et dépendances. Centraliser les paramètres de carte selon hardware/BOARD_PROFILE.md ; vérifier flash/PSRAM et ne pas imposer de fréquence non validée. Garder chemins critiques et buffers DMA en RAM interne selon contraintes IDF. Aucun code GPL importé ; conserver notices MIT si réutilisation autorisée.

**Livrables :** firmware/*/CMakeLists.txt, sdkconfig.defaults, components/, tests/native/, .github/workflows/ci.yml, docs/toolchain.md

**Acceptation :** Trois builds minimaux réussis en CI (2 S3, 1 ESP32) ; test natif exécuté ; versions verrouillées ; configurations indépendantes et GPIO cohérents ; aucune sortie motrice dans les builds initiaux. Vérification réelle mémoire reportée à DEV-08/21. Publier docs/toolchain.md et commandes CI réelles, conserver logs des trois builds et tests natifs. Vérifier préflight Node réel à partir du SHA de main (verify_preparation.mjs, qcm_curves_reference.mjs, v4_policy_reference.mjs), conserver résultats ; MIT pour code original, inventorier droits/notices des tiers. Identification matérielle en parallèle, pas de preuve fictive.

### DEV-02 — Contrats communs et arbitrages
**Difficulté : 4/5** · Profil : architect · Phase : S0 · Dépendances : DEV-01

**Justification de difficulté :** Contrats inter-agents et cohérence de toutes les interfaces.

**But et travail :** Geler le contrat commun v5 strict avec les extensions radio/UART de docs/imu-calibration-cyd.md ; conserver docs/contracts.md v4 et tests/fixtures/contracts/v4.json comme références historiques : types natifs, radio/UART, sessions, ARM_PENDING/RUN, STOP/DISARM, unités, états, erreurs, délais, événements, validité USB et configuration. Vérifier tailles, CRC/COBS et vecteurs ; résoudre ambiguïtés résiduelles et ownership avant parallélisation. Publier les types communs C++17 indépendants du matériel. Migration G29 prioritaire (docs/g27-migration.md) : Revoir les événements logiques G29 et invalider les qualifications DFGT.

**Livrables :** components/contracts/, docs/contracts.md, tests/fixtures/contracts/

**Acceptation :** Contrat v5 strict revu indépendamment par QA ; champs, bornes, validités, édition/refus et versions explicites ; vecteurs vérifiés indépendamment, types communs compilés sans matériel ; sémantique STOP/DISARM et ARM/RUN validée, préférence FFB persistée et autorisation volatile après ARM confirmé, verrouillage après défaut/coupure. Toute divergence corrigée de façon coordonnée avant S1 ; aucune preuve physique supposée. Relire la matrice safety-matrix.md et ses oracles, arbitrer les écarts avant S1. Vérifier IDs, types, bornes et constantes de config/parameters.json, sémantique docs/parameters.md et oracles associés ; coordonner les tables communes. Revoir les extensions natives (âge RX, âge IMU, validités et stop_requested) du modèle v1, sans changer les formats wire. Revoir calibration.md, schémas records v1, champs step/total et service passif de réparation sans masquer FAILSAFE ; préserver le SNAPSHOT v4 dans les références historiques et spécifier l’extension passive dans le SNAPSHOT v5. Revoir console locale et schéma JSONL de docs/diagnostics.md et docs/log-format.md ; préserver le wire v4 historique. Avant dispatch S1, publier interfaces partagées (codec calibration et stockage, console/lease, log, adaptateurs) et respecter les trois liens supplémentaires approuvés dans le DAG ; revoir OPEN et figer références par SHA. Revoir contrat v4 : aucun maintien de palette, bits/motif réservés, incompatibilité v1/v2/v3 ; 41 vecteurs. Préserver le socle historique décrit dans docs/driving-v4.md : 14 IDs, SNAPSHOT 81/109, 41 vecteurs, mode/active/blocking masks, indicateur, préférence et marqueur durable, courbes i64, rampes/qualification, schéma ordinaire 2. Revue indépendante des oracles v4 et des interfaces entre modules ; 49 liens approuvés. Geler les interfaces et responsabilités de docs/audit-corrections-v4.md, revue des nouveaux cas de régression et matrice PASS/FAIL/SKIP par oracle avant S1. Vérifier cohérence des trois pages armées, persistance du record ordinaire complet et blocage ARM tant que DIRTY/SAVE_FAILED non résolus ; revoir les preuves mécaniques RV2–RV7 et leur rattachement aux portes existantes. Extension IMU CYD (docs/imu-calibration-cyd.md) : Geler l'extension cible v5 de docs/imu-calibration-cyd.md avant S1, revoir interfaces, dépendances, séquences/ACK, validités, nouveaux vecteurs v5 et matrice des 18 familles IMUC ; les contraintes v4 précédentes sont le socle historique, pas le refus de cette évolution propriétaire. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-03 — Codec radio et UART
**Difficulté : 3/5** · Profil : embedded · Phase : S1 · Dépendances : DEV-02

**Justification de difficulté :** Formats binaires, corruption et validation.

**But et travail :** Implémenter sérialisation explicite, CRC16, COBS UART, validation stricte et tests adverses. Ne jamais transmettre une struct mémoire brute.

**Livrables :** components/wire/, tests/native/wire/

**Acceptation :** Vecteurs exacts, CRC 123456789=0x29b1 ; longueurs, flags réservés, corruption, troncature, wrap, entrées aléatoires testés. Vérifier refus v1/v2/v3 et anciens bits/motif réservés sur CRC valide, ARM/RUN sans bit0. Comparer 41 vecteurs v4 (17 valides, 24 négatifs), rejeter v1/v2/v3, extension snapshot, valeurs/grilles/flags et cohérence mode, sans rafraîchir timers. Extension IMU CYD (docs/imu-calibration-cyd.md) : Ajouter codecs/vecteurs indépendants radio IMU_CAL_REQ/STATUS et SNAPSHOT v5 ; compatibilité stricte, aucune régression des fixtures v4.

### DEV-04 — Machine d'états et sécurité pure
**Difficulté : 5/5** · Profil : safety · Phase : S1 · Dépendances : DEV-02

**Justification de difficulté :** États concurrents et conséquences de défauts.

**But et travail :** Implémenter logique déterministe BOOT/DISARMED/ARM_PENDING/ARMED/FAILSAFE, autorisation volontaire, priorité STOP, perte USB/radio/UI/IMU et neutralisation. Aucun accès GPIO dans le module.

**Livrables :** components/safety/, tests/native/safety/

**Acceptation :** Tests à horloge simulée : arrêt prioritaire, aucune reprise automatique, commandes périmées rejetées, défaut au boot, rollover, perte de heartbeat ; revue indépendante requise. Implémenter les priorités, transitions, délais inclusifs, états et causes actives/latched de docs/safety-matrix.md ; exécuter les oracles station/voiture de tests/fixtures/safety/scenarios-v1.json et les propriétés de sécurité, vérifier sorties et non-réarmement. Vérifier verrouillage ARM/RUN en service, réparation passive isolée et lease d'essai local dédié, délais inclusifs, STOP prioritaire et annulation ; voir calibration.md. Vérifier autorisations console, service passif et lease actif, arrêt prioritaire, aucune reprise ni ARM/RUN ; reproduire oracles diagnostics et intégrer au module sécurité. Posséder le module pur de permissions/lease et parseur console commun sous interfaces DEV-02 ; aucune seconde machine sécurité dans les intégrations. Vérifier armement sans palette, absence d'effet des appuis/relâchements en conduite, maintien des arrêts et absence de reprise implicite. Implémenter séparation active/latched/blocking masks, STOP NORMAL puis PS 2 s + relâchement et START neuf, CYD seule exception avec indicateur qualifié, retour normal après SELECT, perte indication/autre défaut STOP. Préférence/marker/locks, FFB OFF dégradé et priorité STOP ; exécuter oracles v4. Tester gestes PS annulés en continu, fronts frais, événements simultanés atomiques, ARM_PENDING avec ACK/tuple/santé/neutralité et délai inclusif ; autorisation seule, pas de NVS direct. Extension IMU CYD (docs/imu-calibration-cyd.md) : Interverrouillage service IMU distant passif, annulation prioritaire, aucune ARM/RUN/FFB et retour session neuve.

### DEV-05 — USB Host S3 et diagnostic
**Difficulté : 5/5** · Profil : usb · Phase : S1 · Dépendances : DEV-02

**Justification de difficulté :** USB Host, descripteurs propriétaires et déconnexion.

**But et travail :** Adapter l'exemple Espressif HID au S3 N16R8 double USB-C, port natif GPIO19/20 ; ne pas intégrer de contrôle VBUS/mux de l'ancienne carte USB-OTG. Transport asynchrone, identification stricte VID/PID/interface, logs via USB-UART, descripteurs/rapports, reset d'état à déconnexion ; profil diagnostic sans radio ni FFB actif. Préparer procédure de validation VBUS avec adaptateur OTG. Migration G29 prioritaire (docs/g27-migration.md) : Transport passif G29 natif 046D:C24F ; C294 accepté comme mode compat (bascule explicite).

**Livrables :** firmware/station-s3/components/usb_transport/, docs/usb-capture.md

**Acceptation :** Build S3 ; mock d'attachement/retrait et erreurs ; file bornée ; commandes de force interdites par défaut ; procédure de capture reproductible. Exposer diagnostics USB passifs et captures bornées selon diagnostics.md, sans conflit USB Host/UART0. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-06 — Parseur natif G29 et boutons
**Difficulté : 4/5** · Profil : usb · Phase : S1 · Dépendances : DEV-02

**Justification de difficulté :** Format HID spécifique et ambiguïtés de représentation.

**But et travail :** Écrire décodeur propre au modèle, fixtures de référence G29 avec provenance, axes calibrés, D-pad, embrayage, levier, palettes, appui/relâchement. Distinguer buffers Windows et USB brut ; marquer hypothèses. Migration G29 prioritaire (docs/g27-migration.md) : Décodeur G29, trois pédales, boutons et levier ; layout attesté et calibration neuve.

**Livrables :** firmware/station-s3/components/g27_input/, tests/native/g27_input/

**Acceptation :** Rapports incomplets/inconnus invalidés ; événements de tous les boutons retenus (ui-preview.md) et combinaisons ; pédales indépendantes ; aucun masque G923 supposé ; résultats provisoires jusqu'à capture réelle. Confirmer la couverture GT, START/SELECT, palettes, Rond/Triangle/Carré, combinaisons et relâchements ; mappage physique à confirmer DEV-08. Implémenter validation HID et normalisation i64 selon calibration.md ; reproduire oracles numériques, prouver capture stable et identité réelle DEV-08. Palettes disponibles uniquement en diagnostic, aucun événement de conduite associé. Capturer PS et START frais, relâchements et simultanéité ; aucun remappage implicite si PS indisponible. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-07 — Backend FFB Logitech
**Difficulté : 5/5** · Profil : usb-ffb · Phase : S2 · Dépendances : DEV-05, DEV-06

**Justification de difficulté :** Sorties propriétaires, asynchronisme et arrêt fiable.

**But et travail :** Adapter le transport de sortie HID et les références MIT DFGT Control. Encoder arrêt, zéro, force constante, plage et autocenter ; writer unique, priorité absolue à l'arrêt, erreurs explicites. Pas d'activation automatique au branchement. Migration G29 prioritaire (docs/g27-migration.md) : Encodeur FFB legacy G29, vecteurs exacts sourcés, stop prioritaire et aucune sortie avant qualification.

**Livrables :** firmware/station-s3/components/g27_ffb/, tests/native/g27_ffb/

**Acceptation :** Vecteurs de référence comparés ; limites et signe testés ; arrêt prioritaire même si file pleine ; reconnexion désarmée ; aucun couple activé dans build de diagnostic. Vérifier plage 270° initiale si supportée, et montée bornée de force selon enveloppe v4 ; preuve backend qualification, zéro prioritaire. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-08 — Validation physique USB/FFB
**Difficulté : 5/5** · Profil : human-hil · Phase : G1 · Dépendances : DEV-04, DEV-05, DEV-06, DEV-07 · **Porte humaine bloquante**

**Justification de difficulté :** Manipulation réelle du volant et preuves physiques indispensables.

**But et travail :** Banc volant seul sans véhicule : identifier carte N16R8 reçue, flash/PSRAM, ports et vérifier VBUS 5 V sous charge, protection, rôle USB-C et absence de retour avec adaptateur OTG ; interface host protégée si nécessaire. Ensuite inspecter descripteurs, format réel et crans molette ; valider GT, START/SELECT et combinaisons, palettes sans effet, ergonomie sur débattement autorisé selon ui-preview.md ; confirmer force constante faible (5 % max initial), signe, zéro et stop. Alimentation d'origine et coupure accessible. Agent prépare protocole et analyse seulement ; propriétaire réalise l'essai. Migration G29 prioritaire (docs/g27-migration.md) : Captures physiques G29 et qualification VBUS, axes, boutons et FFB sur banc isolé.

**Livrables :** tests/hil/usb/, docs/evidence/DEV-08.md, fixtures réelles anonymisées

**Acceptation :** Preuves physiques consignées, VBUS et protection validés avant volant, aucun mouvement inattendu, arrêt vérifié lors des défauts ; si échec, bloquer intégration et corriger dans la carte/PR existante, nouveau ticket seulement avec accord propriétaire ; pas de repli Raspberry Pi. Confirmer GT STOP et SELECT, combinaisons et absence d'effet des palettes, accès STOP sur débattement autorisé ; bloquer si non valide et soumettre remappage au propriétaire. Qualifier capture HID, plage, orientation et parcours volant/pédales de calibration.md ; valider arrêt réel et autorisation locale de banc avant tout effet actif. Utiliser les fiches diagnostics.md et evidence/diagnostic-template.md ; qualifier maintien, presets, arrêt FFB et coupure 24 V avant essai actif. Ne pas commencer d'essai actif avant intégration du module sécurité/lease DEV-04 ; pas de gate réussie sur simple log. Vérifier GT/SELECT accessibles sur toute course ; aucun maintien de palette requis en conduite ni imposé en banc. Qualifier PS, START/GT/SELECT, plage 270° réelle, transitions de force et limites live ; aucune qualification issue de simulation. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-09 — Modèle mathématique FFB
**Difficulté : 4/5** · Profil : control · Phase : S1 · Dépendances : DEV-02

**Justification de difficulté :** Filtrage, unités, signe, dynamique et stabilité.

**But et travail :** Implémenter modèle pur de centrage, amortissement, latéral, lacet et texture, unités et filtres selon force-feedback.md. Saturation, dt réel et données non finies ; pas de correction active du servo.

**Livrables :** components/ffb_model/, tests/native/ffb_model/

**Acceptation :** Traces fictives immobile/gauche/droite/bosse, NaN, dt anormal, perte données ; couple borné, arrêt immédiat, signes contrôlés ; modèle indépendant du transport. Utiliser les conversions d'effets et plafond entier définis dans config/parameters.json et docs/parameters.md ; vérifier les oracles numériques, clamp après quantification. Reproduire le modèle v1 de docs/force-feedback.md et les 14 traces/18 assertions tests/fixtures/ffb/model-v1.json en C++17, utiliser référence figée, tester les bornes, garde dynamique, hystérésis, vieillissement, dt et arrêt ; documenter saturation sans relever cap. Reproduire les 42 replays et les 34 assertions de tests/fixtures/profiles/comparison-v1.json, modèle v1 de base inchangé ; enveloppe de transition v4 ; préserver le plafond et vérifier les profils à gain propre et identique. Appliquer 500 ms de blend coefficients avec filtres conservés, limite de hausse magnitude 0,05/s avant quantification et cap final ; baisse/STOP immédiats ; passage par zéro en inversion ; reproduire référence v4.

### DEV-10 — Acquisition IMU et calibration
**Difficulté : 4/5** · Profil : embedded-sensors · Phase : S1 · Dépendances : DEV-02

**Justification de difficulté :** Capteur physique, biais, repère et erreurs I2C.

**But et travail :** Driver LSM6DSOX I2C sur S3 véhicule GPIO8 SDA et GPIO9 SCL, identité, unités, repère configurable, biais immobile, filtre gravité et indicateur de validité. Logs de diagnostic sans traction.

**Livrables :** firmware/car/components/imu/, tests/native/imu/

**Acceptation :** Mocks I2C erreur/timeout/saturation ; fixtures six orientations ; taux et qualité mesurés ultérieurement ; aucune donnée périmée considérée valide. Appliquer repère droit, compensation gravité et anti-alias ordre 4 à 12 Hz avant 50 Hz selon force-feedback.md ; reproduire 11 contrôles imu-gravity-v1.json, tester FIFO/gap/saturation et âge IMU, qualifier cadence réelle et warm-up avant armement. Appliquer calibration six orientations et biais gyro, validation det+1, initialisation attitude à plat et record IMU selon calibration.md ; aucune mesure inventée. Exposer imu status/capture imu et validités selon diagnostics.md/log-format.md. Lire hardware/vehicle/README.md et relever orientation et déport IMU dans le repère véhicule ; essais de rotation avec bras de levier, sans compensation inventée. Extension IMU CYD (docs/imu-calibration-cyd.md) : Implémenter 6 faces, gyro, lacet manuel, repère signé et critères d'immobilité/orientation à figer puis qualifier.

### DEV-11 — Sorties véhicule et abstraction ESC
**Difficulté : 4/5** · Profil : embedded · Phase : S2 · Dépendances : DEV-02, DEV-04

**Justification de difficulté :** Compatibilité ESC inconnue, limites et sorties sûres.

**But et travail :** Interface de sortie testable avec backend factice par défaut ; backend PWM S3 GPIO4 servo, GPIO5 ESC, GPIO6 arrêt NC, GPIO7 LED et GPIO10 activation buffer optionnel. Profil ESC/servo conditionné à calibration réelle. Frein prioritaire ; pas de marche arrière MVP ; aucun armement en configuration usine.

**Livrables :** firmware/car/components/actuators/, tests/native/actuators/

**Acceptation :** Mocks limites, neutral, frein, sortie au boot/stop ; profil non calibré interdit ; validation physique séparée moteur déconnecté. Appliquer indépendamment le cap local et refuser calibration absente selon config/parameters.json ; frein NEUTRAL_ONLY tant que mode actif sans reverse non qualifié. Appliquer mapping servo asymétrique et ESC pleine course avant calibrée avec cap indépendant, neutre mesuré, frein qualifié uniquement ; service local isolé et lease selon calibration.md. Exposer pwm status/capture pwm, presets préqualifiés exclusivement via lease local, aucun PWM brut ni traction active sur banc. Frein proportionnel local uniquement après qualification toutes séquences sans reverse, fallback NEUTRAL_ONLY, bornes mesurées ; aucun reverse actif. Extension IMU CYD (docs/imu-calibration-cyd.md) : Implémenter machine transaction locale V, déduplication, commit/relecture NVS et sorties sûres indépendantes.

### DEV-12 — Transport ESP-NOW commun
**Difficulté : 4/5** · Profil : embedded-network · Phase : S2 · Dépendances : DEV-02, DEV-03

**Justification de difficulté :** Réseau temps réel, ordre des paquets et sécurité.

**But et travail :** Créer abstraction radio et callbacks non bloquants, appairage local, clés hors dépôt, état de santé et dernière donnée ; traiter erreurs et pertes sans accumuler de commandes.

**Livrables :** components/radio/, tests/native/radio/

**Acceptation :** Mocks rejet pair inconnu, doublons, réordonnancement, perte et reset ; pas de secret dans Git ; cadence nominale documentée sans promesse de portée. Exposer radio status/capture radio, compteurs, RTT et rejets ; aucun secret ou commande maintenance radio. Après gel et revue DEV-02, accepter uniquement wire v5 ; aucune trame v1 à v4 ni aucun bit réservé ne rafraîchit un timer. Les vecteurs v4 restent des références historiques hors production. Extension IMU CYD (docs/imu-calibration-cyd.md) : Transport service chiffré, séparation ACK et délais, rejeu et perte de session selon extension v5.

### DEV-13 — Firmware voiture intégré
**Difficulté : 5/5** · Profil : embedded-safety · Phase : S3 · Dépendances : DEV-04, DEV-10, DEV-11, DEV-12, DEV-14

**Justification de difficulté :** Intégration concurrente de modules critiques.

**But et travail :** Assembler IMU, radio, état de sécurité et sorties ; tâches FreeRTOS et watchdog ; config initiale diagnostic sans moteur. Le FFB ne commande jamais la direction.

**Livrables :** firmware/car/main/, firmware/car/sdkconfig.defaults, tests/integration/car/

**Acceptation :** Build ESP32-S3 N16R8 (esp32s3) ; simulation défauts multiples, délais instrumentés, watchdog et état sûr au reboot ; sorties réelles bloquées avant validation propriétaire. Exposer des adaptateurs clock/radio/IMU/PWM/NC injectables pour le harnais natif selon docs/simulation.md ; aucune duplication de sécurité entre production et tests. Intégrer console locale voiture non bloquante et service isolé, sans écriture directe des actionneurs. Consommer le codec commun de calibration/persistance DEV-14 selon interface DEV-02 ; ne pas créer un codec véhicule concurrent. Consommer frein proportionnel qualifié et cap local indépendant ; sécurité autonome identique en mode station dégradé, aucun nouveau flag radio. Prévoir accès et fixation du NC, LED, fusible, condensateur et faisceaux ; respecter RV2–RV5, aucun montage réel par agent. Extension IMU CYD (docs/imu-calibration-cyd.md) : Intégrer flux de statut et requêtes IMU v5, sans rafraîchissement indu des timers de conduite.

### DEV-14 — Configuration et profils NVS
**Difficulté : 3/5** · Profil : embedded · Phase : S1 · Dépendances : DEV-02

**Justification de difficulté :** Persistance transactionnelle et bornes.

**But et travail :** Calibration axes, profils bornés, version/CRC, défauts prudents, sauvegarde transactionnelle et écriture limitée. Pas de persistance d'armement. Migration G29 prioritaire (docs/g27-migration.md) : Remapper navigation CYD sans molette rouge ni bouton GT.

**Livrables :** firmware/station-s3/components/settings/, tests/native/settings/

**Acceptation :** Corruption, version inconnue, reset et valeurs hors plage ; gain et plafond non contournables ; aucun armement au boot. Tester validation/annulation, coupure pendant édition et absence d'écriture par cran (docs/ui-preview.md). Centraliser registre config/parameters.json et règles docs/parameters.md ; exécuter oracles de tests/fixtures/parameters/scenarios-v1.json, persistance par propriétaire et profil, DIRTY, commit asynchrone, restauration et autorisation OFF au boot/FAILSAFE, préférence persistée et marqueur durable. Charger les seeds SOFT/ROUTE/TERRE différenciés du registre, personnalisation indépendante, switch atomique désarmé profil+6 valeurs ou transition armée qualifiée, préserver globales/calibration/cap. Implémenter les cinq formats binaires de calibration v1, CRC, identité, slots A/B, invalidation durable avant changement plage et tests de coupure ; reproduire fixtures calibration/v1.json. Posséder codec des cinq kinds commun S/V ; adaptateur NVS station ici, adaptateur NVS véhicule intégré DEV-13, interface figée par DEV-02. 14 paramètres, courbes globales 35/50, préférence FFB persistée ID11, schéma ordinaire 2, marqueur non clôturé durable relu avant ARM, autosave Enter/750 ms désarmé et confirmation post-SELECT, invalidation qualifications ; tests coupures et rollback sans force. Exposer demande/busy/commit relu/échec et marqueur transactionnel ; tester coupures à toutes frontières, aucune autorisation actionneur. Extension IMU CYD (docs/imu-calibration-cyd.md) : Record IMU kind4 v1 A/B, convention biais/repère, invalidation montage, coupure/commit incertain. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-15 — Navigation depuis le volant
**Difficulté : 3/5** · Profil : ui-logic · Phase : S2 · Dépendances : DEV-06, DEV-14

**Justification de difficulté :** Événements HID et priorité des commandes de sécurité.

**But et travail :** Machine d'états UX v0.2 selon ui-preview.md : cycle D-pad horizontal, sélection verticale, molette, Enter, Rond/Triangle ; profil qualifié armé NORMAL, calibration désarmée ; priorité GT STOP, SELECT désarmement, Carré FFB OFF ; START maintenu ~1 s et interverrouillages. Pas de pilotage via tactile. Migration G29 prioritaire (docs/g27-migration.md) : Vérifier navigation G29 et événements critiques.

**Livrables :** firmware/station-s3/components/menu/, tests/native/menu/

**Acceptation :** Séquences d'événements simulées, cycle/rebouclage, trois pages armé NORMAL, D-pad bloqué en édition, Rond annule, Triangle accueil, START maintenu avec relâchement obligatoire, appuis simultanés et priorité des commandes de sécurité, hausse armée uniquement qualifiée. Tester la priorité STOP/SELECT/Carré et la préférence FFB validée désarmée et autorisation au prochain ARM qualifié selon docs/ui-preview.md. Utiliser les métadonnées communes pour bornes/pas, validation, résolution DIRTY et accès selon état ; aucune écriture à chaque cran. Appliquer docs/driving-profiles.md : switch désarmé atomique et autosave ; switch armé qualifié 500 ms, filtres conservés, DIRTY conservé par profil ; préférence globale et courbes globales ID13/14. Implémenter deux assistants de cinq étapes, service passif isolé, front Enter, refus, timeout, annulation et commit relu selon calibration.md ; aucune activation implicite. START volontaire puis conduite sans bouton maintenu ; les deux palettes sont inactives. Rapides 6 lignes dont 3 autorisées armé NORMAL après qualification ; gain +5/250 ms sans queue, transition profil BUSY, luminosité lisible, courbes désarmées ; PS dégradé sans navigation, priorité Carré/GT/SELECT et nouvel START ; autosave désarmé. Consommer les décisions de sécurité DEV-04 via interface gelée DEV-02 ; aucun second automate ARM/FFB ; afficher confirmation et acquittement. Vérifier navigation ARMED NORMAL Conduite/Rapides/Télémétrie, baisse gain sans qualification de hausse et absence de menu dégradé. Extension IMU CYD (docs/imu-calibration-cyd.md) : Menu Système > Calibration > IMU, 10 étapes DFGT, Enter frais, annulation et refus ; station maître. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-16 — Interface graphique CYD
**Difficulté : 3/5** · Profil : ui · Phase : S1 · Dépendances : DEV-02

**Justification de difficulté :** Mémoire limitée, pilote écran et lisibilité.

**But et travail :** Écran paysage 320×240, cinq pages Conduite, Rapides, FFB avancé, Télémétrie et Système avec diagnostic/calibration ; rendu sur snapshots synthétiques. Driver TFT exact à confirmer selon révision ; mémoire bornée. Migration G29 prioritaire (docs/g27-migration.md) : Revoir calibration et persistance liées au layout G29.

**Livrables :** firmware/dashboard-cyd/components/display/, tests/fixtures/ui/, docs/ui-preview.md

**Acceptation :** Maquettes/screenshots de simulation ou rendu réel identifié ; données inconnues affichées -- ; défaut visible ; build CYD ; pas de vitesse inventée. Rendre les cinq pages, pagination, édition et défaut selon docs/ui-preview.md et docs/ui/cyd-wireframes.svg ; fixtures absentes/extrêmes et texte sans débordement à 320×240. Afficher les réglages et valeurs confirmées conformément à docs/parameters.md ; luminosité minimale qualifiée sans extinction, aucun calcul de sécurité sur CYD. Rendre CAL_WHEEL/CAL_PEDALS step/total, instructions, refus et statut non armable même en réparation FAILSAFE ; aucune valeur normalisée inventée ; respecter overlay STOP. Fournir mires locales en service isolé, aucune disponibilité UI fictive pendant mire. Rendre des snapshots conformes au contrat, aucune commande active depuis CYD. Rendre 6 lignes Rapides avec scroll 4 visibles, droits qualifiés, préférence distincte d'autorisation, dégradé/FFB OFF/SELECT et vérité des faults ; maquette docs/ui/cyd-rapides-v4.svg. Compléter les états UX proposés dans docs/ui/audit-states-v4.svg ; aucune progression fictive ; distinguer non qualifié, verrouillé, indisponible. Utiliser les maquettes V4 complémentaires ; la planche cyd-wireframes.svg est historique pour Rapides/récupération. Extension IMU CYD (docs/imu-calibration-cyd.md) : Rendu CYD 320x240, pictos six faces, progression confirmée, statut périmé et résultat durable. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-17 — UART et firmware CYD
**Difficulté : 3/5** · Profil : embedded-ui · Phase : S2 · Dépendances : DEV-03, DEV-04, DEV-16

**Justification de difficulté :** UART asynchrone, rendu et santé de l'interface.

**But et travail :** Assembler UART CYD (GPIO27 TX, GPIO22 RX, à confirmer sur révision) vers station S3 (GPIO17 TX, GPIO18 RX), parser, snapshots, heartbeat, rendu partiel et gestion de perte liaison. Wi-Fi/BLE désactivés ; pas de commande traction ni couple depuis CYD.

**Livrables :** firmware/dashboard-cyd/main/, tests/integration/dashboard/

**Acceptation :** Build CYD ; trames corrompues/reboot/timeout donnent état indisponible ; aucune fausse confirmation ; heartbeat lié à santé de rendu. Tester la fraîcheur des données selon docs/ui-preview.md. Exposer ui status/capture ui, diagnostic port distinct du lien maître, rendu/status réellement progressant. Consommer parseur/permissions console communs DEV-04 après intégration DEV-04 ; pas de duplication ni autorisation actionneur CYD. SNAPSHOT v4, bit7 réservé zéro ; aucun affichage d'autorisation de présence. SNAPSHOT 109 octets décodés, extension v4 ; retour CYD ne restaure pas FFB ni NORMAL avant SELECT, aucun CYD_OK fictif. Tester le rendu des trois pages armées, lignes interdites et défauts ; maquettes historiques non normatives. Extension IMU CYD (docs/imu-calibration-cyd.md) : UART v5 SNAPSHOT étendu, santé rendu et epoch inchangés, pas de commande CYD vers actionneur.

### DEV-18 — Intégration station S3
**Difficulté : 5/5** · Profil : embedded-safety · Phase : S3 · Dépendances : DEV-04, DEV-07, DEV-09, DEV-12, DEV-14, DEV-15, DEV-17

**Justification de difficulté :** USB, radio, FFB et affichage en concurrence.

**But et travail :** Assembler USB Host natif GPIO19/20, FFB, radio, UI UART GPIO17/18 et sécurité avec tâches non bloquantes, writer unique et traces. Logs USB-UART. États diagnostic et exploitation séparés ; défaut USB/UI/radio neutralise en NORMAL, exception CYD seule en DEGRADED_CYD acquis selon driving-v4.md. Ne pas dépendre d'un mux USB-OTG absent sur la carte N16R8.

**Livrables :** firmware/station-s3/main/, firmware/station-s3/sdkconfig.defaults, tests/integration/station/

**Acceptation :** Build S3 ; simulation périphérique absent, pertes et erreurs ; aucun couple/commande actif sans validation ; temps de boucle et saturation journalisés. Exposer clock/HID/FFB/radio/UART/NVS injectables, même logique de production dans le harnais natif ; vérifier priorité arrêt sur rendu/log. Intégrer console station non bloquante, cache passif, STOP hors file ordinaire et budget logs ; vérifier latences et saturation. Aucune condition de présence maintenue dans ARM/RUN/FFB ; conserver les autres interverrouillages. Calculer courbes i64 station, vérifier axes pré-courbe pour neutralité et FFB ; intégrer marker, qualification, transition, indicateur indépendant après choix matériel approuvé et tests, mode dégradé, journaux v4. Propriétaire de l'adaptateur indicateur et composition des courbes pures i64 ; ne pas inventer de preuve indicateur, ni dupliquer sécurité ou stockage.

### DEV-19 — Rejeu et journaux
**Difficulté : 3/5** · Profil : test-tools · Phase : S2 · Dépendances : DEV-02, DEV-09

**Justification de difficulté :** Reproductibilité du modèle et format des traces.

**But et travail :** Outil hors ligne Python ou C++ de lecture traces CSV/JSONL, relecture du même modèle FFB via exécutable natif, rapports et provenance ; PC de développement seulement. Migration G29 prioritaire (docs/g27-migration.md) : Requalifier intégration station G29.

**Livrables :** tools/replay/, tests/fixtures/traces/, docs/log-format.md

**Acceptation :** Rejeu déterministe de quatre scénarios et trace périmée ; rapport par effet, bornes et saturation ; aucune connexion au véhicule nécessaire. Rejouer les traces FFB v1 à partir du registre figé tests/fixtures/ffb/reference-config-v1.json, journaliser chaque contribution, activité, fraîcheur, saturation et sortie ; comparer référence offline au modèle natif. Reproduire comparaisons profils et stress déterministe 9000 ticks avec référence figée tests/fixtures/profiles/reference-config-v1.json ; rapporter taux de saturation et pics. Définir format JSONL/CSV et provenance, quantiles et timestamps selon docs/simulation.md ; conserver trace, seed, SHA et statut ; reproduire référence préparatoire séparément du replay natif. Implémenter schéma docs/log-format.md, validation JSONL et export/rejeu, provenance, null et redaction ; mesurer débit, compteurs drops et quantiles. Ne pas modifier le modèle de production pour égaler une fixture ; rapporter différences, version et provenance. Validation du format commune avec intégrations DEV-13/17/18. Rejouer référence v4 et traces de transition/qualification/mode/marker ; conserver provenance contract_version et distinguer historique v3. Prévoir rejeu de traces IMU avec déport mesuré et rotations, sans assimiler accélération locale au centre de gravité. Extension IMU CYD (docs/imu-calibration-cyd.md) : Journaliser calibration et preuves sans secrets ; rejouer les cas documentés. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-20 — Tests système virtuels
**Difficulté : 4/5** · Profil : qa · Phase : S4 · Dépendances : DEV-13, DEV-18, DEV-19

**Justification de difficulté :** Injection de défauts multi-composants.

**But et travail :** Harnais simulant station, radio, voiture et CYD sans actionneur ; injection pertes, crash, reconnect, horloge, entrées invalides ; CI reproductible. Migration G29 prioritaire (docs/g27-migration.md) : Requalifier sécurité et FFB G29.

**Livrables :** tests/system/, .github/workflows/ (modification coordonnée DEV-01)

**Acceptation :** Rapport automatisé des scénarios ; aucun armement automatique ; arrêt sur défaut ; tests de charge et couverture des chemins critiques documentés. Exécuter les oracles intégrés S/V/C de tests/fixtures/safety/scenarios-v1.json, frontières temporelles, défauts simultanés et récupération ; ne pas assimiler arrêt logique à preuve physique. Injecter perte IMU locale >=15 ms, âge IMU transmis >=30 ms, dt modèle invalide et vieillissement 40–100 ms ; vérifier STOP latched, absence de reprise et invariants même FFB OFF ; ne pas assimiler simulation en boucle ouverte à stabilité mécanique. Vérifier expo direction et progressivité accél. v4, linéarité à 0, double cap pour les trois profils, frein prioritaire proportionnel uniquement qualifié, aucun reverse ; aucun effet de profil sur courbes, limites ou calibration. Exécuter les 38 oracles comportementaux de calibration/v1.json, y compris première mise en service, invalidation durable, corruption et interverrouillage service/ARM ; tester sans sortie réelle. Construire harnais déterministe C++ avec composants de production et adaptateurs factices selon docs/simulation.md ; reproduire 25 scénarios/56 assertions de tests/fixtures/system/v1.json puis couvrir oracles complets, codecs, horloges indépendantes/wrap, NVS, files, UART et défauts combinés. Rapports PASS/FAIL/SKIP et traces en CI ; référence JS non normative, pas de preuve HIL. Reproduire les 66 cas abstraits et 18 oracles d'intégration diagnostics/v1.json sur composants natifs ; parser incrémental, saturation, STOP prioritaire, lease et absence de commande distante ; aucun test matériel supposé. Comptabiliser oracles exécutés par niveau, sans double comptage ; un SKIP logiciel obligatoire bloque DEV-20 ; les oracles HIL reportés ne bloquent pas DEV-20, ne valent pas PASS et restent exigés aux portes prévues, conserver commandes et traces CI. Reproduire paddles_ignored et RUN sans ancien bit0 ; contrôler les arrêts/timeout et le rejet v1/v2/v3. Exécuter les cas de politique abstraite et les oracles logiciels de l’inventaire v4. Inventorier et reporter les oracles HIL, sans exécution ni validation physique par agent. Courbes i64, 116 oracles paramètres, 69 base sécurité, 41 vecteurs ; couverture mode/PS, marqueur/coupures, transitions et priorité STOP. Exécuter et rapporter individuellement les 116 oracles paramètres, 69 base sécurité et tous les oracles logiciels v4 ; inventorier séparément les oracles HIL reportés ; CI PR verte avant fusion. Exécuter les régressions du record ordinaire complet, gains par profil, échec NVS, DIRTY/SAVE_FAILED et tentative ARM avant résolution ; distinguer modèle JS et code natif. Extension IMU CYD (docs/imu-calibration-cyd.md) : Exécuter oracles IMUC-01..18 applicables en natif/intégration, isoler les essais HIL DEV-21. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-21 — Validation matérielle IMU, radio, PWM et CYD
**Difficulté : 5/5** · Profil : human-hil · Phase : G2 · Dépendances : DEV-08, DEV-13, DEV-18, DEV-20 · **Porte humaine bloquante**

**Justification de difficulté :** Mesures physiques et calibration réelle.

**But et travail :** Propriétaire réalise essais sur banc moteur déconnecté : identifier ESC/servo et carte S3 N16R8, flash/PSRAM, confirmer batterie NiMH 6 cellules, MP1584EN réglé 5,00 V avant connexion, test sous charge factice puis réelle et marge de régulation NiMH, ondulation et température, courant logique et d'appel, fusible 1 A DC, tension sous charge, calibration IMU, UART, radio, GPIO4/5 PWM et niveaux, arrêt NC GPIO6 et neutralisation ; agent fournit fiche et analyse logs. Migration G29 prioritaire (docs/g27-migration.md) : Recette finale G29, support mécanique et arrêts.

**Livrables :** tests/hil/bench/, docs/evidence/DEV-21.md

**Acceptation :** Mesures scope/chronos, rail 5 V stable (4,75–5,25 V, tolérance carte à vérifier), marge à basse tension et température documentées, aucun reset, justification fusible, défauts reproduits, seuils et limites réels documentés ; stop physique accessible ; aucune preuve simulée substituée. Vérifier lisibilité, ergonomie et latence visuelle sur CYD réel avec boîtier V0.7, moteur déconnecté (docs/ui-preview.md). Vérifier accès GT/SELECT et absence d'effet des palettes en position réelle et comportement sécurité sur toutes les pages, moteur déconnecté. Qualifier résolution/signe et arrêt FFB réel, cadence IMU, délai capteur->FFB p95 et effets à faible plafond selon docs/force-feedback.md ; documenter oscillations/saturation et arrêt physique, pas de hausse du cap pour masquer les défauts. Qualifier les trois profils à faible force selon driving-profiles.md ; arrêter sur oscillation ou réponse inattendue, réduire effets au besoin, jamais augmenter cap pour masquer saturation. Exécuter sous autorisation propriétaire calibration servo/ESC/IMU locale, moteur déconnecté, mesures et preuves selon calibration.md ; qualifier lease et coupures physiques avant tout test actif. Appliquer fiches de diagnostic et preuve vierge ; vérifier mesures alimentation, PWM, NC, radio, IMU, CYD et arrêt, qualifier maintien avant essais actifs. Qualifier arrêts et accès GT/SELECT sans maintien de palette. Qualifier indicateur indépendant et perte, retour CYD, frein sans reverse toutes séquences, FFB live et lisibilité ; aucune fonctionnalité non qualifiée accessible ; nouveau matériel soumis au propriétaire. Joindre preuves propriétaire RV2–RV5 (gabarits conjoints, batterie, carrosserie, accessoires, thermiques/RF) et partie banc de RV6 (axes, déport IMU, vibration et arrêt) ; aucune preuve physique inventée. Extension IMU CYD (docs/imu-calibration-cyd.md) : Qualifier sur vrai matériel isolation, immobilité, six faces, lacet, perte liaison et absence d'actionnement ; gate inchangée. Preuves G29 neuves obligatoires ; preuves DFGT historiques uniquement.

### DEV-22 — Audit indépendant de sécurité et intégration
**Difficulté : 5/5** · Profil : reviewer · Phase : G3 · Dépendances : DEV-20, DEV-21

**Justification de difficulté :** Analyse indépendante de défauts et des preuves.

**But et travail :** Revue des PR, code et preuves, vérification interfaces et chemins de défaillance ; interdire la fusion release si anomalie critique ou preuve manquante. Auteur des modules critiques distinct du reviewer.

**Livrables :** docs/reviews/DEV-22.md

**Acceptation :** Liste des risques et corrections résolues, preuve G1/G2 vérifiée, décision explicite go/no-go ; aucune auto-approbation. Revoir indépendamment la conformité à docs/safety-matrix.md et les preuves de neutralisation réelle ESC/arrêt FFB ; si perte PWM/5 V non sûre, protection indépendante et revalidation obligatoires avant G4. Auditer la séparation modèle abstrait, tests natifs et HIL selon docs/simulation.md ; vérifier la couverture des oracles critiques et preuves CI réelles. Auditer séparation maintenance/conduite, lease, absence de bypass/secret, journalisation bornée et preuves physiques. Revue de tous les risques critiques ouverts, des différences référence/natif et du statut des gates, preuve de séparation auteur/relecteur. Revoir le risque résiduel de conduite sans commande de présence, protections indépendantes et preuves avant G4. Auditer CYD seule exemption, preuve indication indépendante, NVS/FFB après coupure, transitions/caps, frein proportionnel et absence de reverse, contrats v4 et gates ; aucune qualification par simple trace. Vérifier interfaces de responsabilité et preuves par oracle ; pas de fusion critique sans revue indépendante. Contrôler indépendamment preuves RV2–RV5 et partie banc RV6 avant G3 ; valider critères et protocole de roulage restant de RV5/RV6, refuser tout GO sans preuves préalables applicables. Extension IMU CYD (docs/imu-calibration-cyd.md) : Auditer cohérence v5, tests, responsabilités et absence de revendication matérielle non prouvée.

### DEV-23 — Essai final à faible vitesse
**Difficulté : 5/5** · Profil : human-hil · Phase : G4 · Dépendances : DEV-22 · **Porte humaine bloquante**

**Justification de difficulté :** Roulage réel et autorisation propriétaire.

**But et travail :** Propriétaire seul autorise essai roues levées puis espace privé dégagé à vue, faible vitesse, avec arrêt physique accessible. Vérifier ressenti, défauts, températures, arrêt, télémétrie ; pas d'optimisation vitesse/portée.

**Livrables :** tests/hil/rolling/, docs/evidence/DEV-23.md

**Acceptation :** Checklist test-plan complète, logs et décision propriétaire ; échec => retour diagnostic, correctifs et nouvel audit ; aucune validation à distance inventée. Valider conduite à vue sans palette, zone dégagée, GT/SELECT et coupures accessibles ; aucune hausse de plafond. Tester uniquement fonctionnalités qualifiées, mode dégradé/FFB OFF après G2/G3 et avec arrêt accessible ; pas de hausse des plafonds. Aucun roulage avant G1/G2/G3 et preuves RV2–RV5 préalables plus RV6 banc ; achever les mesures dynamiques RV5/RV6 en essai contrôlé puis soumettre RV7 au propriétaire. RV7 ne peut précéder les essais qu'elle valide.

### DEV-24 — Livraison firmware v0.1
**Difficulté : 3/5** · Profil : release · Phase : S5 · Dépendances : DEV-23

**Justification de difficulté :** Reproductibilité des builds et documentation de livraison.

**But et travail :** Produire artefacts des trois builds validés, checksums, versions, notes de release, guide flash/câblage/calibration et procédure de retour arrière. Aucun OTA dans MVP.

**Livrables :** docs/user-guide.md, docs/release-checklist.md, workflow release

**Acceptation :** Builds propres reproductibles, SHA et configs identifiés, état usine désarmé, prérequis matériels explicites ; publication seulement après accord humain. Autorisation explicite de publication distincte de G4, conserver SHA des 3 artefacts qualifiés. Inclure LICENSE MIT et notices des dépendances tierces, version wire v5 qualifiée et preuves associées ; publication seulement sur accord. Archiver configuration réelle, preuves RV2–RV7 et décision propriétaire après G4 ; ne pas publier une CAO incomplète comme pack de fabrication complet.


## Snippets d'interface (illustratifs, non compilés)
Les signatures exactes sont à figer par DEV-02, pas à recopier indépendamment. Aucun snippet n'est un firmware prêt à flasher.

```cpp
// Données pures, pas d'accès matériel.
struct WheelSnapshot {
    bool valid = false;
    float steering = 0.0f; // normalisé, signe documenté
    float accelerator = 0.0f;
    float brake = 0.0f;
    uint32_t buttons = 0;
    uint32_t received_ms = 0;
};
struct WheelBackend {
    virtual ~WheelBackend() = default;
    virtual WheelSnapshot latest() const = 0;
    virtual bool connected() const = 0;
    virtual void requestStop() = 0; // priorité, non bloquant
};
```

```cpp
// Exemple de politique pure testable : l'arrêt ne dépend pas du rendu.
enum class Mode { Boot, Disarmed, Armed, Failsafe };
struct Health {
    bool usb_ok, radio_ok, imu_ok, ui_ok, local_stop_clear;
};
constexpr bool healthy(const Health& h) {
    return h.usb_ok && h.radio_ok && h.imu_ok &&
           h.ui_ok && h.local_stop_clear;
}
```

```cpp
// Exemple de test natif : vérifier la validation CRC, pas le véhicule.
CHECK(crc16_ccitt_false("123456789") == 0x29b1);
CHECK(!decodeRadio(truncated_frame).valid);
CHECK(!decodeRadio(corrupted_frame).valid);
```

## Définition de terminé
Tests unitaires et intégration associés ; aucune valeur non mesurée présentée comme réelle ; formats/units/version documentés ; logs sans secrets ; preuve des défauts et des limites ; CI verte ; revue distincte pour code critique. Pour les cartes HIL, joindre mesures, matériel et révision, firmware SHA, méthode et résultat, avec validation propriétaire. Une carte peut être bloquée sans être abandonnée. Ne jamais marquer la release prête si une porte physique reste non validée.

## Hors MVP
Capteur Hall vitesse, effort de direction réel, nouveaux profils avancés, OTA, tactile actif, modifications radio ou vidéo. Aucun ticket d'optimisation de vitesse/portée prévu. Pas de dépendance Raspberry Pi.

## Complément mécanique véhicule (12/12/2026)
[Dossier Rustler 4X4](../hardware/vehicle/README.md) et [roadmap RV0–RV7](../hardware/vehicle/ROADMAP.md) : CAO vidéo V0.4 / commande V0.5, 126 et 148 contrôles numériques. Les portes RV2–RV7 restent ouvertes; leurs preuves sont complémentaires aux portes humaines existantes, notamment avant DEV-21/23 selon périmètre d'essai. Aucun nouveau ticket ni changement du DAG, des vagues ou des contrats. Les agents ne sont pas lancés.
