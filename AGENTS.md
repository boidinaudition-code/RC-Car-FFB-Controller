# AGENTS.md — Instructions de travail

**Migration G27 (18/12/2026) :** le G27 est la cible unique ; les mappings, qualifications et références DFGT ci-dessous sont historiques et ne font pas foi pour le G27. Voir [spécification prioritaire](docs/g27-migration.md). Aucun ARM/FFB avant qualification G27.


Applicables à tous les agents intervenant dans ce dépôt, y compris Hermes, développeurs, intégrateur et relecteurs. À lire avant toute modification. Le projet est en conception : aucun firmware ni montage réel n'est validé au 11 décembre 2026.

## 1. Mission et périmètre non négociable

Livrer le MVP autonome de commande d'une Traxxas Rustler par Logitech Driving Force GT (DFGT) et ses deux pédales, avec retour de force synthétisé à partir de la télémétrie réelle et écran CYD piloté par les boutons du volant.

- Deux ESP32-S3 N16R8 identiques (station et voiture) et un ESP32-2432S028 (CYD). Pas de Raspberry Pi, de passerelle Linux, de PC requis en exploitation ni de repli sur une autre architecture. PC permis pour développement, captures et tests.
- Station : seule propriétaire des entrées USB DFGT, du modèle FFB, de la configuration/NVS, de la navigation et des commandes radio. Voiture : IMU, commande servo/ESC, sécurité locale et télémétrie. CYD : rendu et santé de l'IHM via UART 3,3 V ; pas de décision de conduite, pas de tactile actif, pas de Wi-Fi/BLE.
- ESP-NOW unicast chiffré, appairage au banc, canal fixe à valider. Vidéo Caddx existante indépendante ; ne pas la modifier.
- Garder le DFGT intact et son bloc d'alimentation d'origine. Le gyro ne pilote jamais le servo. Pas de vitesse fictive, de mesure fictive d'adhérence ou de couple mécanique.
- Hors MVP : marche arrière, conduite autonome, capteur de vitesse, OTA, changement radio, optimisation vitesse/portée, tactile, profils avancés. Ne pas élargir le périmètre sans accord du propriétaire.
- CAO V0.7 approuvée pour prototypage uniquement. Intégration véhicule vidéo V0.4 + commande V0.5 documentée, portes RV2–RV7 ouvertes. Ne pas modifier le modèle mécanique sans demande ; ne pas confondre validation numérique et essais physiques.

## 2. Sources de vérité et arbitrages

Lire [README.md](README.md), puis les documents ci-dessous avant de commencer. Ne pas se fonder sur le seul README, un ancien ticket, une réponse de chat ou un exemple de code.

| Domaine | Référence |
|---|---|
| Ordonnancement, IDs et critères d'acceptation | [docs/ROADMAP.md](docs/ROADMAP.md), [docs/dev-tasks.json](docs/dev-tasks.json) |
| Décisions et ambiguïtés ouvertes | [docs/decisions.md](docs/decisions.md) |
| Conduite v4 | [docs/driving-v4.md](docs/driving-v4.md), [oracles v4](tests/fixtures/v4/behavior-v1.json) |
| Orchestration | [docs/HERMES.md](docs/HERMES.md), [lancement](docs/launch-hermes.md), [dispatch par ID](docs/dispatch-plan.json) |
| Architecture | [docs/architecture.md](docs/architecture.md) |
| Cibles, GPIO et alimentation | [hardware/BOARD_PROFILE.md](hardware/BOARD_PROFILE.md), [docs/wiring.md](docs/wiring.md), [hardware/BOM.csv](hardware/BOM.csv) |
| Radio, UART, interfaces et vecteurs | Cible v5 stricte à geler en DEV-02 : [extension IMU CYD](docs/imu-calibration-cyd.md). Socle historique de régression v4 : [contrats](docs/contracts.md), [fixtures v4](tests/fixtures/contracts/v4.json), [protocole](docs/protocol.md). |
| IHM, UART et commandes DFGT | [docs/dashboard.md](docs/dashboard.md), [docs/ui-preview.md](docs/ui-preview.md) (UX v0.2 approuvée) |
| Paramètres et persistance | [config/parameters.json](config/parameters.json), [docs/parameters.md](docs/parameters.md), [oracles](tests/fixtures/parameters/scenarios-v1.json) |
| Sécurité normative et oracles | [docs/safety-matrix.md](docs/safety-matrix.md), [scénarios](tests/fixtures/safety/scenarios-v1.json) |
| Diagnostic local et journaux | [docs/diagnostics.md](docs/diagnostics.md), [docs/log-format.md](docs/log-format.md), [fixtures](tests/fixtures/diagnostics/v1.json) |
| Simulation et rejeu | [docs/simulation.md](docs/simulation.md), [scénarios système](tests/fixtures/system/v1.json) |
| Calibration et service local | [docs/calibration.md](docs/calibration.md), [fixtures](tests/fixtures/calibration/v1.json) |
| Profils et courbes | [docs/driving-profiles.md](docs/driving-profiles.md), [comparaisons](tests/fixtures/profiles/comparison-v1.json) |
| Retour de force | [docs/force-feedback.md](docs/force-feedback.md), [traces modèle](tests/fixtures/ffb/model-v1.json), [contrôles IMU](tests/fixtures/ffb/imu-gravity-v1.json) |
| Validation et preuves | [docs/test-plan.md](docs/test-plan.md), critères du ticket |
| Mécanique | [Volant](hardware/enclosure/README.md), [roadmap volant](hardware/enclosure/ROADMAP.md), [véhicule](hardware/vehicle/README.md), [roadmap véhicule](hardware/vehicle/ROADMAP.md) |
| Références externes | [docs/prior-art.md](docs/prior-art.md), [docs/references.md](docs/references.md) |

Les décisions explicites du propriétaire et contraintes de sécurité priment ; les spécifications spécialisées et révisions approuvées priment sur les résumés obsolètes. Les tickets définissent le travail, pas une permission de changer un contrat. DEV-02 gèle et fait revoir les interfaces v5 strictes, dont la calibration IMU CYD, puis publie les types communs et les vecteurs v5. Les contrats et vecteurs v4 sont des références historiques de régression. Après validation, suivre les artefacts versionnés. Les snippets de roadmap ne sont pas normatifs.

En cas de contradiction, noter les fichiers/sections, conséquences et proposition dans le ticket ; bloquer uniquement le travail dépendant. Ne pas choisir silencieusement une valeur critique, abaisser une protection, ni modifier un contrat pour faire passer un test. Arbitrage par l'intégrateur et revue sécurité ; accord propriétaire pour changement de périmètre, matériel, UX approuvée ou limite critique. Une mesure réelle peut invalider une hypothèse : documenter, corriger la spécification et revalider avant de poursuivre.

## 3. Orchestration Hermes et Git

- Les 24 IDs DEV-01 à DEV-24 et le DAG de docs/dev-tasks.json sont canoniques. Joindre le complément docs/dispatch-plan.json à chaque carte ; les trois dépendances approuvées sont intégrées, aucun autre lien sans accord. DEV-01 seul prêt au lancement, DEV-02 gèle les interfaces et résout les arbitrages avant S1. Lire les outils Kanban de la version Hermes réellement installée ; le JSON n'est pas une API d'import.
- Découvrir les profils disponibles, assigner selon role/difficulty, créer une fois par ID avec le corps complet, garder le mapping ID local -> ID Hermes. Créer les vraies dépendances selon depends_on ; une relance met à jour, jamais de doublons. Ne pas ajouter de tickets ou modifier le DAG sans décision explicite.
- L'orchestrateur prépare, répartit et suit les cartes, coordonne contrats, intégration et revues ; ne se substitue ni aux agents assignés ni au propriétaire. DEV-01 établit l'environnement, DEV-02 verrouille les contrats avant travaux parallèles. Respecter les dépendances, ne pas contourner les portes en déclarant un succès fictif.
- Avant chaque tâche : vérifier branche, état de travail, derniers commits, périmètre et critères ; partir du main à jour ou du commit d'intégration approuvé contenant les dépendances. Une branche par ticket : dev/DEV-XX-description. Ne pas écraser le travail d'autrui, rebaser de force ou modifier les branches d'autres agents sans coordination.
- Ne toucher qu'aux fichiers nécessaires. Les composants partagés, schémas, configuration de build et contrats sont coordonnés par l'intégrateur. Pour une modification transverse, obtenir l'arbitrage avant édition et mettre à jour consommateurs et tests ensemble.
- Commits ciblés : DEV-XX: description. PR avec ID, but, changements, fichiers, dépendances, commandes réellement exécutées, résultats, limites et preuves. Revue indépendante obligatoire pour code critique ; jamais de fusion automatique critique. Pas de publication release sans accord humain.
- Si bloqué : conserver l'état, expliquer le blocage, citer le test ou la mesure manquante, proposer une prochaine action ; marquer les dépendants bloqués. Ne pas déplacer une porte humaine ou contourner un contrôle.

## 4. Organisation et conventions

Arborescence cible (à créer par les tickets prévus, ne pas supposer qu'elle existe) :

- firmware/station-s3 : USB, DFGT, FFB, radio, menus, configuration.
- firmware/car : IMU, radio, sorties PWM, sécurité locale.
- firmware/dashboard-cyd : UART, rendu, surveillance du rendu.
- components : contrats, codecs, sécurité pure, FFB mathématique, transport commun.
- tests/native, tests/fixtures, tests/integration, tests/system, tests/hil ; tools/replay ; docs/evidence.

ESP-IDF natif, C++17, FreeRTOS et CMake selon DEV-01. Préférer composants petits, responsabilités uniques, interfaces explicites, dépendances injectables (horloge, transport, stockage, sorties) et logique pure testable sur PC. Pas de framework supplémentaire sans justification et revue. Épingler toolchain et dépendances ; vérifier licences et provenance (aucun code GPL importé sans décision de licence, conserver les notices). Pas de secrets, clés radio réelles, identifiants privés ni fichiers locaux de provisioning dans Git.

Conventions proposées pour le code nouveau : types/classes PascalCase ; fonctions, variables et fichiers snake_case ; constantes kPascalCase. Suivre une convention existante compatible plutôt que renommer en masse. Unités explicites dans les noms (timeout_ms, pwm_us, yaw_rad_s) ; types de largeur fixe sur les messages, états typés, conversions explicites. Centraliser GPIO, limites, versions, unités et valeurs par défaut au propriétaire du contrat ; pas de constantes dupliquées entre firmwares. Commenter le pourquoi, les invariants et les contraintes matérielles. Documentation en français ; identifiants et API techniques en anglais.

## 5. Compilation, tests et CI

DEV-01 doit rendre les commandes ci-dessous reproductibles et écrire docs/toolchain.md avec versions exactes, environnement et instructions. Elles sont indicatives tant que les projets CMake n'existent pas : ne pas annoncer un build réussi sur la base de cette liste. Utiliser ensuite les commandes normatives de DEV-01, l'environnement ESP-IDF activé et des répertoires de build indépendants.

```sh
idf.py -C firmware/station-s3 -B build/station-s3 -D IDF_TARGET=esp32s3 build
idf.py -C firmware/car -B build/car -D IDF_TARGET=esp32s3 build
idf.py -C firmware/dashboard-cyd -B build/dashboard-cyd -D IDF_TARGET=esp32 build
cmake -S tests/native -B build/native
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

- Ne pas commiter build, sdkconfig local, caches, artefacts générés ou binaires hors procédure prévue ; conserver sdkconfig.defaults et fichiers de verrouillage utiles à la reproductibilité.
- Pour chaque modification, tester la logique touchée (nominal, bornes, erreur, régression), puis consommateurs affectés. Pour changement commun : trois builds et suite native, intégration et tests système applicables. Exiger CI verte avant fusion ; si outil absent, dire précisément ce qui n'a pas été exécuté.
- Utiliser des horloges simulées déterministes, fixtures identifiées avec provenance, tests wrap de compteurs, paquets invalides/tronqués/rejoués, saturation, NaN, déconnexion/reboot et défauts simultanés selon domaine. Les tests de sécurité vérifient les sorties, pas seulement les états.
- Aucun test matériel ne se déclenche depuis CI ; pas de flash, d'actionneur ou de couple sur matériel réel sans procédure et autorisation propriétaire. Les données synthétiques et captures réelles restent distinguées.

## 6. Invariants de sécurité

Les spécifications détaillées restent celles de contracts.md, safety-matrix.md, protocol.md, force-feedback.md, dashboard.md, ui-preview.md et test-plan.md. Appliquer les priorités et transitions de la matrice, notamment le délai inclusif, la récupération V puis S et les oracles de test. Ne jamais affaiblir les valeurs de sécurité pour faciliter un test.

- BOOT, DISARMED, ARM_PENDING et FAILSAFE : aucune traction ni couple FFB actif en fonctionnement normal. Armement volontaire uniquement après neutre 500 ms et interverrouillages ; START maintenu environ 1 s depuis Conduite sans édition ou mode dégradé explicitement acquis. Pas de réarmement automatique après perte, reconnexion ou reboot.
- GT STOP prioritaire, SELECT désarmement immédiat, Carré FFB OFF ; commandes actives sur toutes les pages. Le mappage HID réel reste à valider. Le contrat v4 définit STOP et DISARM distincts ; ne pas inventer de bit radio supplémentaire. Aucun bouton de présence maintenu en conduite ; palettes inactives. Aucun contournement des autres interverrouillages. CYD seul exempté après STOP et PS volontaire qualifié, FFB OFF ; préférence persistée ne permet aucun effet avant ARM neuf confirmé et santé. Les essais de banc gardent leur lease local distinct. Arrêt physique accessible obligatoire.
- Timeout commande véhicule 120 ms ; télémétrie/ACK station 150 ms selon contrat ; snapshot CYD indisponible après 500 ms ; rendu sain CYD absent >=1000 ms -> STOP (heartbeat seul insuffisant). La sécurité locale ne dépend pas de la radio ou de l'écran. Utiliser horloge monotone locale avec wrap géré.
- Failsafe : ESC au neutre calibré, recentrage direction à pente bornée, force nulle avec arrêt prioritaire (sans slew limiter). Ne pas prétendre que le véhicule est immobilisé ou que la commande distante est confirmée si la liaison est perdue. Pas de freinage automatique supposé ni de marche arrière MVP.
- Plafond initial FFB 0,05 en banc, 0,15 maximum uniquement après validation ; limite accélération 20 % de course calibrée. Gain UI relatif au plafond et non au moteur. Réduction immédiate autorisée armé NORMAL ; hausse gain/profil/luminosité seulement qualifiés selon driving-v4.md ; effets individuels/courbes/plafonds désarmés ou service. Configuration invalide -> défauts prudents et interverrouillage conforme au contrat validé.
- Aucun PWM/FFB d'essai implicite au boot ou à l'édition de réglages. Essais actifs uniquement dans une procédure de banc explicite, bornée, avec traction moteur déconnectée lorsque requis. Watchdogs et brownout actifs ; priorité aux arrêts même si file pleine.
- Boucles critiques non bloquantes : files bornées, dernière donnée pour flux continus, writer USB unique, pas de PWM/I2C bloquant dans callbacks radio, logs et rendu hors chemin critique. Buffers DMA/ISR et chemins critiques en RAM interne selon contraintes IDF. Définir priorités et délais ; mesurer, ne pas prétendre atteindre les objectifs de timing sans preuve.
- Sérialisation explicite little endian, CRC, version et taille vérifiées, plages et flags validés, MAC/session/séquence contrôlées. Pas de transmission de struct brute ; CRC n'est pas authentification. NVS versionnée, écriture sur validation désarmée, pas à chaque cran.

## 7. Contraintes matérielles et portes humaines

Le profil matériel v0.6 décrit des cartes génériques de type DevKitC-1, non des schémas confirmés. Station/voiture : esp32s3 N16R8 (16 MiB flash, 8 MiB PSRAM attendus) ; CYD : esp32. Respecter BOARD_PROFILE.md : station GPIO19/20 USB natif, GPIO17/18 UART ; voiture GPIO8/9 I2C, 4/5 PWM, 6 STOP NC, 7 LED, 10 buffer optionnel. Ne pas utiliser GPIO35/36/37 de PSRAM octale ni anciens GPIO de carte abandonnée.

VBUS OTG, révision des cartes, niveaux, ESC/servo, CYD et HID non confirmés : ne pas les déclarer compatibles avant mesure. Batterie NiMH 6 cellules 7,2 V ; buck MP1584EN réglé 5,00 V, fusible logique 1 A initial à valider. BEC servo séparé, masses communes, aucune réinjection USB. Aucun branchement DFGT avant validation VBUS/protection et aucun raccordement traction sans contrôles prescrits.

DEV-08 (G1), DEV-21 (G2), DEV-23 (G4) sont des portes humaines. DEV-22 (G3) requiert une revue indépendante ; DEV-24 est conditionné à G4 et à l'accord de publication. Les gates mécaniques M8/M9 restent ouvertes tant que les essais physiques ne sont pas attestés. Les agents peuvent fournir les procédures et scripts, analyser les preuves remises, mais ne peuvent pas simuler leur exécution réelle.

Pour chaque preuve HIL : date, opérateur, matériel/révision, SHA firmware, configuration, instrument et méthode, données brutes, résultat, anomalies, décision explicite du propriétaire dans docs/evidence/DEV-XX.md. Toute anomalie critique bloque les étapes aval et impose revalidation après correction.

## 8. Définition de terminé et compte rendu

Un ticket terminé satisfait tous les critères d'acceptation du manifeste/roadmap, respecte les contrats et limites, fournit tests associés, documentation à jour, preuves vérifiables et revue requise. Une compilation, simulation ou CI verte ne vaut jamais validation physique. Ne jamais marquer une tâche terminée si une preuve obligatoire manque.

Compte rendu de chaque PR/ticket :

1. ID / branche / SHA ; objectif et périmètre.
2. Changements et décisions (avec référence aux spécifications).
3. Commandes exécutées et résultat réel ; tests non exécutés et raison.
4. Risques, hypothèses restantes, limites et liens vers preuves.
5. État (prêt pour revue / bloqué / terminé après validation), prochaine action et dépendances.

L'agent doit privilégier une implémentation simple, fiable, vérifiable et cohérente au MVP plutôt qu'une multiplication de fonctions ou une optimisation prématurée.

Licence MIT du projet original ; notices tierces obligatoires. Préflight Node v4 réussi exigé sur SHA retenu avant dispatch. Aucune action matérielle/agent lancée par mise à jour documentaire. DEV-02/22 revoient les règles v4 et l'indicateur indépendant reste à qualifier avant mode dégradé.

Les portes RV2–RV7 de l'intégration véhicule sont des contrôles matériels complémentaires. Le modèle RX déporté à 44 mm n'est pas un plan constructeur du 6724. Ne pas considérer les deux platines compatibles tant que les gabarits n'ont pas été testés ensemble. Les rapports CAO n'autorisent ni ARM ni essai roulant.

Complément audit 12/12 : les preuves RV2–RV5 préalables et RV6 banc doivent être revues avant roulage ; les parties dynamiques RV5/RV6 et RV7 sont achevées sous DEV-23 puis archivées DEV-24. Suivre hardware/vehicle/artifacts-manifest.json pour les fichiers effectivement publiés. Une archive vérifiée n'est ni une preuve de montage ni un GO. Aucun dispatch implicite.
