# Registre des décisions et audit de cohérence — 11/12/2026

**Migration G29 (18/12/2026) :** le G29 est la cible unique ; les mappings, qualifications et références DFGT ci-dessous sont historiques et ne font pas foi pour le G29. Voir [spécification prioritaire](g27-migration.md). Aucun ARM/FFB avant qualification G29.


Statut : audit documentaire préparatoire, pas validation matérielle ou logicielle. Périmètre : documents de conception actifs du README, instructions agents, manifeste des 24 tickets, nomenclature/guide d'achat, notices mécaniques V0.7. Les anciennes révisions restent historiques. Pas de nouvel essai, compilation, analyse de solides ou vérification externe des références commerciales. Les décisions utilisateur priment ; voir AGENTS.md.

## Décisions acquises (ne pas rouvrir sans demande)

| ID | Décision | Autorité |
|---|---|---|
| DEC-01 | Deux S3 N16R8 identiques station/voiture et CYD ESP32 ; aucun Pi/PC en exploitation ; Caddx indépendant | architecture.md, BOARD_PROFILE.md v0.6 |
| DEC-02 | ESP-NOW unicast chiffré, UART 3,3 V pour CYD ; maître propriétaire de l'IHM et FFB, voiture propriétaire des sorties et sécurité locale | protocol.md, dashboard.md |
| DEC-03 | NiMH 6 cellules 7,2 V, MP1584EN ajusté 5 V, fusible logique initial 1 A à mesurer, BEC séparé ; VBUS OTG à vérifier avant G29 | BOARD_PROFILE.md, wiring.md |
| DEC-04 | MVP sans marche arrière, vitesse inventée, autonomie, OTA, tactile actif ni changement radio ; IMU n'agit pas sur le servo | ROADMAP.md, architecture.md |
| DEC-05 | UX v0.2 : cinq pages, D-pad/molette/Enter, GT STOP, SELECT désarmement, palettes réservées sans effet (décision DEC-09), START maintien, Carré FFB OFF ; affectations logiques approuvées, rapports HID non prouvés | ui-preview.md |
| DEC-06 | Plafond FFB 0,05 initial banc, 0,15 maximum après validation ; gain initial 30 % relatif, accélération <=20 % course calibrée ; aucun réarmement automatique | dashboard.md, force-feedback.md, protocol.md |
| DEC-07 | Boîtier V0.7 compact, support U fixe deux appuis + sangles, antenne arrière basse ; géométrie approuvée, pas de validation physique | hardware/enclosure/v0.7/README.md |
| DEC-08 | 24 tickets, DAG canonique JSON, G1 DEV-08/G2 DEV-21/G4 DEV-23 portes humaines, G3 DEV-22 indépendant, release DEV-24 sur accord | ROADMAP.md, dev-tasks.json, HERMES.md |

## Corrections documentaires certaines

| ID | Écart identifié et correction | Fichiers |
|---|---|---|
| AUD-01 | Libellé profil matériel v0.5 dans README et rubrique alimentation v0.5 dans architecture alors que révision courante v0.6. Corriger les libellés, conserver l'historique explicite. | README.md, architecture.md |
| AUD-02 | Modèle FFB indiquait Umax=0,15 comme paramètre initial alors que banc =0,05. Clarifier plafond initial et maximum conditionnel ; le gain utilisateur borne la sortie, réduction de limite immédiate et STOP hors slew. | force-feedback.md |
| AUD-03 | Mention d'un comportement marche arrière en V1 dans FFB, alors que MVP sans marche arrière. Reporter ce comportement éventuel hors MVP. | force-feedback.md |
| AUD-04 | Schéma d'arborescence roadmap décrivait car comme ESP32 (ambigu avec ESP32 classique) ; cible esp32s3 explicite. Diagnostic CYD du plan de tests évoquait UART ou USB série alors que transport cible UART remappé, USB-UART réservé diagnostic/flash. | ROADMAP.md, test-plan.md |
| AUD-05 | Critères UX ajoutés au JSON non tous repris dans les cartes détaillées roadmap (DEV-02/06/08/14/15/16/17/21), et objectif DEV-08 plus précis dans roadmap. Conserver l'union des exigences déjà écrites, aligner ces champs, sans ID/DAG supplémentaire. | ROADMAP.md, dev-tasks.json |
| AUD-06 | BOM ID22 et guide d'achat décrivaient inserts M3 comme fixation du boîtier alors que V0.7 prévoit deux M4, vis M2,5, patins et sangles. Actualiser les indications de quincaillerie selon notice, longueurs à vérifier sur coupon ; coût inconnu du nouveau lot. | hardware/BOM.csv, hardware/SHOPPING.md |
| AUD-07 | Porte G1 sans boîtier doit rester possible ; aucune force avec boîtier monté avant contrôle de retenue/dégagement hors tension. La mention d'interdiction FFB avant validation mécanique globale pourrait faire dépendre M9 de lui-même. Préciser précontrôle M8 avant essai FFB de M9 ; G2/G4 selon gates existantes. | hardware/enclosure/README.md, test-plan.md |

## Questions à arbitrer avant gel des contrats (DEV-02, point 3 de la préparation)

Ce tableau n'autorise aucun changement de protocole ou de plafond. Les propositions sont des directions de travail, non des décisions validées.

| ID | Gravité | Ambiguïté / risque | Livrable attendu et responsable |
|---|---|---|---|
| OPEN-01 | Critique | STOP bit2 seul, mais SELECT demande un désarmement volontaire distinct ; ARMED->DISARMED et ARMED->FAILSAFE existent. | DEV-02/04 : sémantique explicite et priorité simultanée, acquittement/retour état, pas de bit inventé. Préférer arrêt conservateur si distinction impossible ; aucun réarmement. |
| OPEN-02 | Critique | ARM est un front unique dans une liaison non fiable ; session fraîche station mais reboot voiture, séquence initiale, ACK initial et détection de wrap non entièrement définis. | DEV-02/03/04/12 : négociation au repos, identités boot, traitement perdu/dupliqué/rejoué, renouvellement sécurisé, fenêtre modulo et ACK ; aucun ARM différé ou implicite. |
| OPEN-03 | Critique | Fraîcheur USB : périphérique potentiellement événementiel ; heartbeat de tâche seul insuffisant. FFB : si transport USB bloqué ou alimentation station coupée, STOP logiciel non garanti. | DEV-02/05/07/08 : définir santé distincte d'activité, invalider à erreur/reset, preuve réelle arrêt/expiration et coupure 24 V accessible. |
| OPEN-04 | Critique | Station affiche un état véhicule confirmé mais radio perdue : un état unique ne distingue pas demande locale, dernier état véhicule, fraîcheur et force réellement appliquée. | DEV-02/04/15/16/17 : états locaux/distants séparés, validité explicite, défauts simultanés et absence de fausse confirmation. |
| OPEN-05 | Critique | Contrat radio commande/télémétrie ne contient ni configuration véhicule ni protocole de calibration à distance ; UX propose calibration servo/ESC, limite accélération et appairage. | DEV-02/11/13/14/15 : propriétaire des calibrations, stockage local véhicule, contrôle local de plafond, méthode de provisioning/validation. Ne pas ajouter de commande PWM distante générique, ni permettre calibration moteur actif. Si fonction non implémentable sans extension, écran verrouillé explicite et procédure banc documentée, soumettre au propriétaire. |
| OPEN-06 | Élevée | Snapshot UART actuel ne contient pas mode d'édition, motif refus/verrouillage, candidat/valeur validée, tous champs système, boutons bruts, PWM, versions, validité individuelle. UI_CONFIG révision/ordre de réception incomplets. | DEV-02/03/14/15/16/17 : contrat typé, identifiants, validité par champ, cohérence révision/boot, trames <=128 octets décodées ou segmentation versionnée ; règles de reprise et santé de rendu. |
| OPEN-07 | Critique | Fault radio uint8 : liste de bits sans positions exactes ; motifs locaux USB/CYD/NVS/STOP/IMU distincts, défauts multiples non hiérarchisés. Timeout ACK, télémétrie, entrée et heartbeat doivent être indépendants. | DEV-02/04 : table bits/états, règles de priorité, conditions de retour désarmé, temporisations inclusives/exclusives et horloge simulée ; matrice de sécurité point 4. |
| OPEN-08 | Élevée | Gain FFB et coefficients UI : plages et conversion physique normalisée non figées ; échelle ffb_permille et effets à zéro, motion_gate, dérivée, dt irrégulier, reset de filtres et bruit non définis précisément. | DEV-02/09/14 : définir unités, bornes, plafonds, conversion, clamp/slew, constantes/filtres et scénarios ; points 5–7. Ne jamais dépasser 0,05 initial / 0,15 conditionnel. |
| OPEN-09 | Élevée | Filtrage IMU au véhicule et au poste : risque double filtrage, aliasing lors de décimation 208->50 Hz ; telemetry az corrigée gravité vs az_highpass ; attitude/biais et saturation à définir. | DEV-02/09/10/19 : propriété des filtres, bande passante anti-alias, signaux bruts/corrigés, conversion ddeg/s->rad/s, fixtures et trace versionnée. |
| OPEN-10 | Critique | Sorties sûres lorsque véhicule redémarre, perd 5 V, PWM absent ou ESC reste actif ; logiciel ne garantit pas coupure traction. Frein sous neutre peut provoquer marche arrière. | DEV-11/13/21 : comportement ESC exact, mode sans reverse ou frein=neutre, seuils et mesures ; si perte PWM non sûre, protection indépendante obligatoire avant roulage. |
| OPEN-11 | Élevée | Tension batterie télémétrie réservée, aucun ADC ni diviseur dans profil matériel actif ; fault voltage ne peut pas annoncer une mesure absente. | DEV-02/10/13/16 : MVP tension inconnue 0xffff/-- V, ne pas inventer ADC ou % ; distinguer brownout/alimentation et mesure accu ; ajout matériel sur accord. |
| OPEN-12 | Élevée | Luminosité, profils, plage volant, calibration/NVS : propriété, révision, limites et récupération transactionnelle à figer ; restauration et réactivation FFB ne doivent pas armer. | DEV-02/14/15/17 : schéma persistance, profil, reset, invalidité, révision et étapes de calibration. |
| OPEN-13 | Moyenne | RTT écho/ACK et pertes : pas de synchronisation des horloges, méthodes p95 et âge de télémétrie non complètement définies. | DEV-02/12/19/20 : méthodes d'écho/mesure, données absentes, latence aller-retour vs latence capteur->FFB, pas de soustraction naïve d'horloges. |
| OPEN-14 | Moyenne | Stack/version ESP-IDF, pilote TFT et dépendances ; licence dépôt non choisie. | DEV-01 : preuve 3 builds, versions épinglées, CI et docs/toolchain.md. Propriétaire décide licence avant réutilisation incompatible ou publication ; pas de copie GPL. |

## Inconnues physiques et conditions de déblocage

| ID | État non confirmé | Preuve / porte |
|---|---|---|
| HW-01 | Clone N16R8 : révision, flash/PSRAM, ports natif/UART, VBUS/CC/protection/anti-retour, référence exacte antenne externe | DEV-08, DEV-21, BOARD_PROFILE.md |
| HW-02 | G29 : descripteurs, trois pédales, embrayage, levier, palettes, format HID, boutons, signe et arrêt/expiration FFB, accessibilité SELECT | DEV-08 ; pas de remappage implicite |
| HW-03 | Rustler : variante, ESC/servo/BEC, prises, PWM neutre et limites, freinage/perte PWM | DEV-21 moteur déconnecté |
| HW-04 | MP1584EN : marge à basse tension, ondulation, température, courant d'appel, fusible, absence réinjection | DEV-21 ; aucune garantie 3 A ou 5 V à 4,5 V entrée |
| HW-05 | IMU #4438 achat non confirmé, identité, axes, stabilité et fréquence réelle | DEV-10/21 |
| HW-06 | CYD : révision, driver, GPIO22/27 disponibles, rendu et santé réelle | DEV-16/17/21 |
| HW-07 | V0.7 : SMA/RP-SMA/U.FL, passage coaxial/OTG, taraudages, sangles, mains, évents, température et RF | M8/M9 + DEV-08/21 selon montage |
| HW-08 | Portée ESP-NOW et interférences Caddx/moteur, délai et pertes, neutralisation et roulage | DEV-21 puis DEV-23 ; pas d'optimisation portée MVP |

## Contrôles effectués et suite

- Lecture des documents actifs et de la notice V0.7 ; comparaison des responsabilités, versions, statuts, GPIO, états, paramètres, critères de tickets et nomenclature. Les révisions historiques signalées ne sont pas des conflits si explicitement supplantées.
- Analyse JSON : 24 IDs uniques, toutes dépendances résolues, ordre topologique complet sans cycle ; portes humaines DEV-08, DEV-21, DEV-23. Comparaison des objectifs, livrables et acceptations des cartes avec la roadmap. Le DAG et les ID restent inchangés.
- Vérification arithmétique radio : enveloppe 24 octets CRC compris ; commandes 8/32, télémétrie 24/48 octets cohérents. UART : enveloppe 12 octets décodée, longueur <=128 ; format détaillé à compléter DEV-02.
- Aucun firmware ou essai physique exécuté ; les fichiers CAO n'ont pas été recalculés. Pas d'audit complet de code/STEP ou des archives, ni de vérification des prix/liens marchands.
- Point suivant : figer les contrats (docs/contracts.md et vecteurs de référence), résoudre OPEN-01 à 13 selon leur responsabilité, sans présumer les mesures HW. Les décisions de calibration/FFB/profils/simulation et diagnostics seront précisées aux étapes suivantes. Ne pas marquer une porte humaine ou une release validée sur la base de cet audit.

Registre vivant : ajouter date, source, décision, impact, tests et approbation lorsque chaque OPEN est résolu. Conserver l'historique ; aucune nouvelle fonctionnalité implicite.

## Arbitrages point 3 — contrat v2, 11/12/2026

[Contrat commun v2 historique](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/blob/f36178406276d788785a2200654a80047fbe6a7f/docs/contracts.md) et [vecteurs historiques](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/blob/f36178406276d788785a2200654a80047fbe6a7f/tests/fixtures/contracts/v2.json) rédigés avant DEV-02, revue indépendante requise. Décisions de conception nouvelles proposées dans le cadre du MVP : STOP distinct de DISARM, tuple nonce station/epoch voiture avec renouvellement après arrêt et ARM confirmé avant RUN ; calibration véhicule/IMU et appairage locaux sur banc, limitation accélération station + plafond indépendant véhicule ; FFB verrouillé au boot jusqu'à réactivation explicite désarmée. Aucun changement de limites, matériel, 24 IDs ou DAG. L'interface conserve les cinq pages mais affiche instructions/état pour les procédures locales ; si calibration entièrement distante exigée, soumettre extension distincte.

| OPEN | Avancement après point 3 |
|---|---|
| 01/02 | Spécifiés : flags, handshake, ACK, ARM_PENDING, RUN, renouvellement session ; tests et revue DEV-02/04/12 requis |
| 03 | Interface de santé et interdiction ARM définies ; preuve USB/FFB physique DEV-08 ouverte |
| 04/06 | Spécifiés : états séparés, validités, snapshot complet, diag, séquences et rendu sain |
| 05 | Arbitrage MVP local véhicule, limite station + cap local ; procédure et calibration réelles points 8/10 et DEV-21 |
| 07 | Bits, codes et timers spécifiés ; matrice exhaustive point 4 ouverte |
| 08 | Unités, IDs, limites et interface fixés ; coefficients et filtres points 5–7 ouverts |
| 09 | Propriété filtres et unités fixée ; paramètres anti-alias/filtrage à préciser point 6 |
| 10 | Règles sûres conservées ; ESC/perte PWM à vérifier DEV-21 |
| 11 | Batterie inconnue MVP, aucun ADC ni pourcentage inventé |
| 12 | Propriété NVS et schéma transactionnel conceptuel fixés ; paramètres/defaults/calibration points 5/8 |
| 13 | RTT local sur ACK progressant, âge RX/IMU séparés ; méthode de mesure physique et tests DEV-19/20/21 ouverts |
| 14 | Inchangé, DEV-01 et décision licence |

Les 21 vecteurs synthétiques ont été générés avec deux formulations CRC concordantes, COBS vérifié en aller-retour ; aucun codec firmware, test de machine d'états ou test matériel exécuté. La revue DEV-02 reste une condition du gel d'implémentation.

## Arbitrages point 4 — matrice de sécurité, 11/12/2026

[Spécification](safety-matrix.md) et [69 oracles synthétiques](../tests/fixtures/safety/scenarios-v1.json). OPEN-07 est désormais spécifié (17 bits, priorité de Reason, délais inclusifs, états et réactions multiples) ; implémentation et revue restent DEV-02/04/20/22. OPEN-01/02/04/10 complétés par la récupération séquentielle V puis S, l'invalidation session à l'arrêt, l'état inconnu après perte et l'interdiction de présumer l'arrêt mécanique.

Arbitrages de conception à vérifier par le propriétaire/QA : délai expiré prioritaire sur une trame reçue au même instant ; déplacement physique des axes pendant ARM_PENDING annule ARM ; Carré + START refuse ARM pour ce maintien, Carré seul autorise conduite sans FFB ; aucune reprise FFB implicite ; neutralité station vérifiée avant plafond accélération ; véhicule récupère sur 500 ms de commandes neutres dans une nouvelle session avant station ; START relâché vérifié uniquement à la station ; côté véhicule STOP_GT désigne demande STOP reçue sans prétendre en connaître l'origine. Pas de changement des tailles, codes wire, plafonds, matériel, 24 IDs ou DAG. Causes actives et latched séparées, journal historique conservé. FFB banc actif et seuils santé IMU/USB exacts restent à spécifier aux points 6/8/10 et valider matériellement.

69 oracles de test, pas de tests firmware exécutés. Si perte PWM ou alimentation logique ne neutralise pas réellement ESC, protection indépendante obligatoire avant roulage ; coupure physique 24 V accessible pour le volant. Les portes DEV-08/21/23 restent ouvertes.

## Arbitrages point 5 — paramètres, 11/12/2026

[Registre JSON](../config/parameters.json), [sémantique](parameters.md), [98 oracles](../tests/fixtures/parameters/scenarios-v1.json). OPEN-08/12 avancent : IDs, bornes, pas, defaults, propriétaire, accès, conversion et persistance définis. Choix de conception non encore éprouvés : gain SOFT 30 %, effets 50/30/40/30/20 % des anciennes pleines échelles (coefficients appliqués réduits), luminosité 80 % et 0 = minimum lisible qualifié, plage 360° par pas de 30° parmi les valeurs qualifiées, zones mortes de départ 2/3 % accessibles en calibration locale. Profil SOFT par défaut, ROUTE/TERRE seeds provisoires (gains 50/40 %, effets communs), différenciation point 7. Cap FFB >50 réservé service avec preuve ; FFB OFF au boot et après FAILSAFE, pas de réactivation implicite ; gain direct RAM, commit désarmé ; profil DIRTY nécessite résolution explicite. Aucun défaut de calibration HID/PWM/IMU inventé, null interdit ARM. Les constantes de sécurité sont immuables, aucune extension wire ni DAG.

Point 6 : paramètres de filtrage, seuils motion_gate et modèle FFB ; point 7 : profils distincts et courbes ; point 8 : étapes de calibration, normalisation et enregistrements persistés exacts. Oracles non exécutés sur firmware, validation physique et revue toujours ouvertes.

## Arbitrages point 6 — modèle FFB v1, 11/12/2026

[Modèle](force-feedback.md), config/parameters.json/ffb_model, références offline tools/reference/ffb_reference.mjs et imu_reference.mjs, fixtures tests/fixtures/ffb. OPEN-08/09 : filtres, cadence, activité, unités, dérivée, limites et quantification spécifiés ; OPEN-03 santé IMU proposée (15 ms local, 30 ms âge transmis, 200 ms retour sain), USB et HID restent à qualifier. Aucun changement de formats wire, plafonds, matériel, 24 IDs ou DAG.

Choix de conception : Butterworth ordre 4 à 12 Hz/208 Hz avant radio 50 Hz ; FFB 100 Hz, rappel progressif et modulation d'activité, LPF 10/12 Hz, texture 5–12 Hz, gate à hystérésis, décroissance dynamique 40–100 ms, arrêt RX 150 ms conservé, garde assistance, dynamique <=60 % du plafond et texture <=25 %, slew limité uniquement en montée, baisse immédiate. Normalisateur texture 10->5 m/s² après simulation initiale sous résolution. 14 traces/2 754 pas, 18 assertions FFB et anti-alias, 11 contrôles gravité sur vecteurs idéaux exécutés offline. Référence figée séparément du registre futur. La saturation fréquente en virage au plafond SOFT initial (96/241 ticks) et texture faible (1 millième) restent des points d'optimisation au point 7 ; ne pas augmenter cap pour les masquer. Stabilité mécanique, résolution HID, cadence et latence capteur->FFB, qualité réelle des effets et santé USB/IMU à qualifier DEV-08/10/21. Aucun firmware compilé, aucune mesure physique.

## Arbitrages point 7 — profils et courbes, 11/12/2026

[Spécification](driving-profiles.md), registre canonique, tools/reference/profiles_reference.mjs et fixtures tests/fixtures/profiles. Choix de conception : SOFT 30/25/20/15/10/30, ROUTE 50/40/35/30/15/15, TERRE 40/25/30/20/20/70 (gain, recentrage, amortissement, latéral, lacet, bosses). Modèle v1, pleines échelles et plafonds inchangés ; pas de compression douce. 42 replays/8262 ticks, 34 assertions et 9000 ticks de stress exécutés offline ; saturation virage modéré 96->0 pour SOFT, rotation rapide 132->46 sur 221, texture TERRE pic 5 millièmes contre SOFT 2 et ROUTE 1. Les profils ne garantissent pas la stabilité mécanique ; cap 150 du stress purement hypothétique. Ajuster sur banc, pas de relèvement du cap. Les profils ne modifient que le FFB ; direction linéaire et accélérateur linéaire plafonné, frein prioritaire, aucune courbe par profil. Expo direction 35 % et mélange quadratique accélérateur 50 % étudiés offline uniquement, exclus du firmware MVP en attente d'accord propriétaire après essais. Aucun nouvel ID, format wire, matériel, ticket ou dépendance. Calibration point 8, simulation système point 9, preuves physiques DEV-08/21/23 toujours ouvertes.

## Arbitrages point 8 — calibration v1, 11/12/2026

[Spécification](calibration.md), config/parameters.json/calibration et fixtures calibration/v1.json. Choix de conception : 5 étapes volant et 5 pédales, fenêtres 500 ms/10 observations distinctes, tolérances relatives au domaine HID qualifié, normalisation entière i64 et zones mortes 2/3 %. Service passif isolé pour réparer CONFIG_INVALID initial sans masquer FAILSAFE ; aucune RUN/ARM, FFB OFF. Calibration véhicule/IMU locale, moteur déconnecté ; essai actif dédié avec lease 250 ms, renouvellement <=100 ms et activation <=5 s, uniquement après qualification. PWM mesurés, aucun neutre supposé ; forward_limit = pleine course qualifiée, cap indépendant. IMU six orientations et biais, warm-up inchangé. Cinq kinds de records binaires CRC, identité matériel et invalidation durable avant changement de plage. Les seuils, mécanisme d'autorisation de banc et identité doivent être validés DEV-08/21 ; point 10 détaille interface service. Aucun changement de wire, IDs, DAG, limites ou matériel. 43 calculs exécutés, 10 vecteurs records et 38 scénarios comportementaux spécifiés ; pas de firmware ou mesure physique.

## Arbitrages point 9 — simulation système v1, 11/12/2026

[Spécification](simulation.md), référence tools/reference/system_reference.mjs, fixtures tests/fixtures/system. Choix de conception : scheduler déterministe, horloges injectées, adaptateurs factices et composants C++ de production dans futur harnais natif ; référence JS séparée, objets radio typés, horloge unique 1 ms, délais radio illustratifs 4 ms et UART 2 ms, nonces synthétiques, IMU synthétique à émission télémétrie. 25 scénarios, 92 725 ticks, 56 assertions réussies, 123 pertes injectées et 135 rejets, aucun invariant instrumenté violé. STOP perdu -> décision sûre V 120 ms après dernière commande valide. Pas de preuve de codecs/chiffrement, wrap, NVS, rendu réel, santé USB/IMU, charge ni mécanique ; limites détaillées dans simulation.md. Le harnais C++ et tous les oracles précédents restent obligatoires DEV-19/20. Aucun changement de wire, IDs, limites, matériel, 24 tickets ou DAG ; aucun firmware compilé, aucune porte humaine validée.

## Arbitrages point 10 — diagnostic v1, 11/12/2026

[Console et procédures](diagnostics.md), [format JSONL](log-format.md), tools/reference/diagnostics_reference.mjs et tests/fixtures/diagnostics/v1.json, modèle de preuve vierge. Choix de conception : console locale ASCII 115200 8N1, lignes <=128 octets, STOP prioritaire, service passif isolé, aucun ARM/RUN/PWM brut ou commande distante ; presets préqualifiés et lease 250 ms/5 s inchangé, préparation 10 s et token/seq volatil, maintien local qualifié, aucun script auto-renouvelant. Journaux JSONL <=1024 octets, budget proposé 6000/8000 octets/s, cache et file bornée non bloquante, provenance, null pour inconnues, aucun secret ; token de préparation transitoire exclu des logs. 36 cas syntaxiques, 15 autorisations abstraites, 15 scénarios lease exécutés, 3 exemples sérialisés et 18 oracles d'intégration non exécutés. Parseur incrémental, concurrence, qualification physique et interface de maintien encore à implémenter/valider. Aucun nouveau wire/ID, matériel, ticket ou dépendance. Aucune preuve physique.

## Arbitrages point 11 — passation Hermes, 11/12/2026

[Passation et prompt](launch-hermes.md), [complément dispatch](dispatch-plan.json), [audit](reviews/preparation-audit-v1.json). Revue des 24 cartes et de leurs critères ; 46 liens canoniques, DAG acyclique, 10 vagues, front théorique maximal 8, 35 références de cartes présentes. Six modèles exécutables reproduisent leurs fixtures ; 71 cas paramètres numériques et 15 vecteurs wire valides recontrôlés. Trois liens proposés, non appliqués faute d'accord explicite : DEV-04 -> DEV-08 (lease G1), DEV-14 -> DEV-13 (codec calibration), DEV-04 -> DEV-17 (console commune). Graphe proposé 49 liens, mêmes vagues, aucun nouveau ticket. DEV-02 doit arbitrer avec propriétaire avant S1 ; DEV-01 peut être lancé indépendamment. Clarification responsabilités, preuves, merge, compte rendu, ARM_PENDING et rendu sain CYD. Aucune preuve physique, aucun build ESP-IDF ni CI native exécuté, aucun accès Kanban Hermes ou profil vérifié. Préparation terminée, développement non lancé par cette étape.

## DEC-09 — suppression du deadman de conduite, 11/12/2026

Décision explicite propriétaire : suppression complète du système de présence maintenue en conduite, pas de réglage optionnel ou de simulation d'un bouton pressé. Palettes gauche/droite réservées (diagnostic HID seulement). ARM volontaire START >=1000 ms, neutralité >=500 ms, confirmation voiture et tous autres interverrouillages inchangés. Après ARM, autorisation conservée sans maintien jusqu'à SELECT/GT/NC/défaut. Le risque de poursuite de conduite si le pilote lâche les mains avec une commande valide est à revoir avant G4 ; ne pas présenter SELECT comme équivalent à une détection automatique. Aucun changement de plafonds/délais/DAG. Contrat v3 radio/UART strict (v1/v2 rejetés) ; anciens bit0 COMMAND, bit2 fault_mask, motif 2 et bit7 SNAPSHOT réservés, sans renumérotation des autres codes. Le lease indépendant d'essai sur banc reste, sans palette imposée. Les mentions v2 et anciens résultats des arbitrages historiques ci-dessus sont supplantés ; consulter l'historique Git pour les anciennes fixtures. Aucune validation matérielle ou firmware.

## DEC-10 — QCM final et contrat v4, 11/12/2026

Propriétaire a approuvé 15 réponses puis 7 arbitrages. [Spécification v4](driving-v4.md), [archive QCM](reviews/qcm-final-v4.md), [registre](../config/parameters.json). Gain +/- armé qualifié (hausse 1 pas/250 ms), profil et luminosité armé qualifiés, 5 effets désarmés, transition 500 ms/0,05/s, expo 35 % (0..70) et progressivité 50 % (0..100), pas 5, globales, plage 270° conditionnelle, frein proportionnel qualifié sans reverse, future marche arrière hors MVP. IMU toujours bloquante. CYD : STOP puis PS 2 s + relâchement et nouvel START, indication indépendante qualifiée, FFB OFF, seule faute CYD exemptée explicitement. Préférence FFB persistée, marqueur de session durable et verrou après défaut/coupure, autosave désarmé/750 ms, confirmation post-SELECT. Contrat v4 strict, 14 IDs, SNAPSHOT 109, 41 vecteurs. DAG 49 liens (DEV-04->08, DEV-14->13, DEV-04->17), 24 tickets et mêmes gates. Licence MIT approuvée ; notices tierces, attribution projet/contributeurs. Préflight Node réel avant lancement ; identifier matériel en parallèle. Les règles v3 correspondantes sont supplantées, traces historiques conservées. Aucune qualification physique ni agent lancé ; revue indépendante DEV-02 requise. Indicateur matériel et méthode de preuve restent à identifier/approuver.

## DEC-11 — dossier d'intégration mécanique véhicule, 12/12/2026

[Référence courante](../hardware/vehicle/README.md) : Rustler 4X4 6723 (éclatés REV 190606-R11), Walksnail Avatar Moonlight existant, vidéo V0.4 et commande V0.5. Interface vidéo obtenue de trois STL tiers attribués, quatre points 33/44,70 et 39,50 mm. Interface commande obtenue du modèle de boîtier RX **déporté** à 44 mm, distincte du 6724 d'origine dont l'entraxe n'est pas confirmé; estimation 71 mm abandonnée, trous Ø2,6 non utilisés. Socle IMU/buck, plateau ESP32 démontable. 126/126 et 148/148 contrôles locaux archivés, pas de test châssis ni thermique. Retenir la paire V0.4/V0.5 comme référence de prototypage numérique, non homologuée. Tester gabarits simultanés, carrosserie, batterie, transmission, arrêt, faisceaux, thermique et EMI. Rail vidéo indépendant inchangé, minimum annoncé 7,4 V à qualifier vis-à-vis du NiMH 7,2 V. [Roadmap mécanique](../hardware/vehicle/ROADMAP.md); aucun changement architecture firmware, paramètres, DAG, limites de sécurité, ni lancement d'agents.

## DEC-12 — Calibration IMU guidée depuis le CYD (12/12/2026)

Décision propriétaire : lancement, captures, contrôle et sauvegarde IMU par menu CYD/G29 sans ordinateur. Le véhicule conserve la responsabilité des mesures, validations, NVS et interverrouillages. Exception passive strictement bornée : aucune commande servo/ESC, traction, cap, appairage ou provisioning distant. [Spécification d'évolution](imu-calibration-cyd.md) : six faces, gyro, lacet, validation explicite, annulation et récupération sûre. Choix technique proposé v5 (radio + UART, incompatibilité v4), à geler par DEV-02 avec fixtures indépendantes et revue des interfaces avant S1. Les 14 paramètres, records v1, 24 tickets, limites et portes humaines restent inchangés ; aucune preuve firmware/matérielle, aucun dispatch.
