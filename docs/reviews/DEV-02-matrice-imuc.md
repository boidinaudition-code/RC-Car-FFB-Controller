# DEV-02 — Matrice d'acceptation IMUC par niveau

Source des 18 familles : [DEC-12 et spécification IMU-CYD, §5 au SHA intégré](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/blob/001fc7bf4bd4a2c882d281ab4c40ed95c8b97930/docs/imu-calibration-cyd.md#5-vérifications-et-répartition-hermes) ; précision codec/session : [contrat v5 candidat](../contracts.md) et [interfaces S0](DEV-02-interfaces-s0.md). Ce registre remplace le tri documentaire de l'[audit préalable](DEV-02-arbitrages-v5.md) pour le suivi des preuves : une clause écrite n'est jamais un PASS produit. Aucun parcours produit IMUC complet dans ce lot ; compilation et sous-domaines natifs uniquement (preuves ci-dessous).

## Lecture et verdict

- **R** référence hors produit : vecteurs/attentes indépendants (DEV-02/03/20). **N** natif : composant C++ de production avec données/horloge/ports factices (ticket propriétaire + DEV-20). **I** intégration : composants S/V/C de production, harnais déterministe et injections, sans actionneur réel (DEV-20). **H** HIL : mesures sur montage identifié, sous responsabilité humaine DEV-21, jamais lancées par agent. DEV-22 relit.
- Chaque cellule donne l'artefact attendu. Pour ce niveau, **PASS** = artefact disponible au SHA exact et toutes les assertions qui lui sont affectées satisfaites, y compris les témoins négatifs ; **FAIL** = essai exploitable contredit une assertion de la ligne ou l'invariant partagé (pas d'activation pendant le service), même partiellement ; **SKIP** = aucune preuve recevable (N/I/R : candidat, politique ou harnais indisponibles ; H : porte humaine non exécutée) ou niveau marqué `—` (non applicable, restera SKIP). Les assertions non exécutées restent SKIP, ne pas promouvoir un résultat partiel ; enregistrer sous-cas séparés si un niveau mélange exécutions et SKIP. Tous les niveaux applicables sont **SKIP actuellement** ; la seule arithmétique 42/50/125 n'est pas la vérification IMUC-15.
- Fiche par famille/niveau et sous-cas : SHA code/fixtures, commande/cas ou procédure, environnement/config, données et assertion utile, observé, verdict et raison du SKIP le cas échéant. En H : opérateur/date, matériel/instrument/révision et données brutes, isolation, décision propriétaire. Toute sortie inattendue ou défaut de sûreté ⇒ FAIL quel que soit l'état affiché ; preuve de décision logique ≠ preuve d'arrêt mécanique. Un SKIP logiciel obligatoire bloque DEV-20, un SKIP HIL ne bloque pas DEV-20 mais ne franchit pas DEV-21.

| Famille, oracle et critère observable (PASS si satisfait, FAIL si contredit) | R — référence | N — natif | I — intégration | H — physique |
|---|---|---|---|---|
| IMUC-01 — §1, matrice sûreté : ARMED/ARM_PENDING/DEGRADED, NC ouvert ou autre faute critique refusent BEGIN sans changer d'état sûr ni alimenter lease. | table interlocks, témoin nominal | table d'états et sorties espionnées | BEGIN sur chaque état et traces S/V | traces NC et refus sous isolation |
| IMUC-02 — §1, calibration §1 : défaut initial seulement IMU réparable, autres conditions saines ; autorise service passif, garde FAILSAFE et masque réel ; défaut distinct refuse/annule. | table des causes et combos | masques et décision de garde | trace S/V/C avec overlay et refus parallèle | — |
| IMUC-03 — §1–2 : sans attestation ni front Enter frais, aucun BEGIN ; + neutre >=500 ms, effectue un BEGIN, aucune progression avant statut V ; l'attestation n'est pas une mesure électrique. | événements Enter + frontières 499/500 | capture gesture et garde | requêtes émises/états avec retransmission | parcours opérateur isolé, sans déduire isolation du log |
| IMUC-04 — §2–3 : ordre +Z/−Z/+X/−X/+Y/−Y, fenêtres 3 s continues, puis gyro à plat et lacet gauche manuel validés ; pas de saut ni SAVE précoce. | traces SI et attendu permutation/biais/phase | séries distinctes et résultat dans tolérances validées | progression six faces + gyro + lacet jusqu'à REVIEW | captures brutes et référence indépendante de l'orientation/lacet |
| IMUC-05 — §2–3 : mauvaise face, mouvement, gap/FIFO, saturation rejettent la fenêtre (progression à zéro, cause), conservent faces acceptées, retry frais même étape. | traces positives et une mutation par cause | test de fenêtre et bitmap avant/après | injection et observation S/V/C RETRY + Enter | captures de refus et reprise sûrs ; fautes non réalisables au banc couvertes logiciel |
| IMUC-06 — §3 et record kind4 : rejet det−1, axe dupliqué, ambiguïté ou conflit identité/montage ; pas de transform arbitraire. | matrices + jeux près des seuils validés | validation repère et identité | revue refusée, aucune écriture | orientation mesurée comparée au manifeste |
| IMUC-07 — §3 : demi-différence/résidus hors limite, biais/gravité invalides, gyro résiduel ou lacet signé/amplitude/durée/transverse invalides : pas de REVIEW réussie ou commit. | jeux SI de part et d'autre des seuils validés | assertions métriques (dont fenêtre gyro indépendante) | brouillon invalidé et NVS non appelée | captures/mesures de référence signe, gravité et résidu |
| IMUC-08 — §2/4 : Enter tenu/double en capture ne saute rien, mauvaise étape/ID rejetés, relâchement nouveau requis, une seule capture. | chronologie edges, états/requêtes | tests de gestes et machine d'étapes | comptage CAPTURE et appels acquisition sous répétition | parcours boutons réels et vidéo/trace |
| IMUC-09 — §4 : duplicate exact idempotent sans capture/commit/délai renouvelé ; mauvais tuple, ancien ou futur rejeté ; même ID contenu différent erreur/annulation, jamais réouverture tardive. | vecteurs et déroulé demandes/séquences | codec distinct du test d'état | pertes, reorder, retry, réutilisation et preuves de compteurs | — |
| IMUC-10 — §1/4 + sûreté : GT/SELECT/NC prioritaires à chaque phase (dont SAVE), aucun ARM/RUN/FFB/bench ; commande contradictoire annule sans sortie active. | table d'événements simultanés | sortie sûre au tick, priorité hors file pleine | injections S/V, SEND et writers espionnés | traces scope/log synchronisées, aucune sortie active et inhibition mesurée |
| IMUC-11 — §2/4 : couper radio/ACK/CYD/USB, rebooter chaque pair ; à échéance incluse annuler de manière autonome, jamais de reprise ni action différée ; status ne rafraîchit pas conduite. | timeline seuil−1/seuil/seuil+1, wrap | horloges indépendantes pour 120/150/300/500/1000 ms, 60/300 s applicables | traces pertes/reboot, activité opérateur vs retries et absence de reprise | délais et traces défauts physiques applicables |
| IMUC-12 — §3 + calibration §5 : avant commit irréversible garde ancien valide ; après commit avant/relecture réponse peut perdre preuve, sans rollback promis ; QUERY de nouvelle session donne état actuel sans conclure ancien succès. | carte des points de coupure et réponses | A/B factice, CRC et sélection après redémarrage | injection write/commit/relecture/ACK perdu, QUERY et absence de réécriture | preuves de coupures autorisées et lectures du record complet |
| IMUC-13 — §3, calibration v1 kind4 : CRC/identité invalides ou déplacement déclaré + marqueur durable maintiennent invalidité/ARM interdit jusqu'à remplacement vérifié. | blobs (80 octets) et manifeste de test | codec et invalidation/relecture | config check/reboot + ARM refusé avec cache périmé | attestation renouvelée, contrôle du repère et persistance du marqueur |
| IMUC-14 — §2–4 : succès seulement COMMITTED frais corrélé au même ID et révision relue ; EXIT → session neuve, neutre/santé, START relâché puis neuf ; jamais réarmement automatique. | table passage SAVING/COMMITTED/EXIT | vérification corrélation, statut non durable refusé | trace bouton, transaction, commit puis nouvelle session/recovery | confirmation opérateur et preuves de lecture, sorties sûres, aucun roulage |
| IMUC-15 — §4 et contrat v5 : tailles 42/50 radio, 97/125 snapshot, CRC/COBS/sens, rejet v4/v5 croisé et champs illégaux même CRC correct ; conservation des timers de conduite. | octets attendus produits indépendamment, fixtures v4 intactes | codecs positifs/négatifs et transport à horloge factice | mélanges de versions en service et frontières de fraîcheur/ACK | — |
| IMUC-16 — §2/4 : rendu 320×240, six pictos distincts, progression acceptée uniquement, masque FAILSAFE conservé, statut périmé = résultat inconnu et aucun ancien succès affiché. | attentes visuelles/états attendus | captures framebuffer ou renderer de production | snapshot frais/périmé et trace de rendu, y compris QUERY 0/0 | photos annotées et mesures lisibilité/réactivité |
| IMUC-17 — §3/4, matrice §2 : NVS lente et buffers saturés ne retardent pas la décision sûre ; reset/watchdog sans reprise ; aucun accroissement de limite temporelle. | chronologie attendue avec worker bloqué | horloge et worker suspendus, sorties espionnées | injecter contention puis STOP/NC et timeout, preuve latence logique | traces scope et horodatages sous charge, neutre <=140 ms depuis dernière commande valide lorsque applicable, pas une mesure d'immobilité |
| IMUC-18 — §1/3/5 et DEV-21 : isolation effective confirmée, aucune activation pendant tout le parcours, signe et vibrations conformes aux critères instrumentés approuvés ; aucune extrapolation dynamique hors portes. | — | — | — | fiche opérateur, preuve d'isolation distincte de l'Enter, traces scope/IMU et mesures documentées avec SHA/config et validation propriétaire |

Pour IMUC-04/05/06/07, la [baseline numérique v1](../imu-calibration-baseline-v1.md) est désormais arrêtée au niveau conception et relue au SHA `3add9e8d3447a8de0309bdda941245523a4de7b9` ; elle n'est pas physiquement qualifiée. Une sous-preuve ne devient jamais un PASS global. IMUC-18 est exclusivement HIL.

## Exécution du candidat S0 — verdicts actuels

Le tableau précédent conserve **les critères complets à démontrer**, pas des
résultats. Ci-dessous, chaque verdict concerne la famille entière au niveau
indiqué. **SKIP ne signifie pas échec observé** ; les sous-preuves réellement
PASS sont séparées. Aucun FAIL exploitable après correction locale des fixtures ;
aucun PASS global IMUC. Le SHA exact soumis est celui du handoff de
`t_4b7fc41d` vers `t_97290c89`, sur `dev/DEV-02-contrats-arbitrages` ; ne pas
employer le SHA de la baseline comme SHA du candidat. Toutes les références
locales ci-dessous sont versionnées dans le même candidat ; reproduction dans
[DEV-02-candidat-s0.md](DEV-02-candidat-s0.md).

Preuves :
- **E1** `node tools/reference/wire_v5_reference.mjs` : PASS 311 vecteurs
  indépendants (214+/97−), tailles radio 42/50 et UART 97/125, CRC/COBS/sens,
  versions v1–v4 refusées, réserves, phases, miroir, QUERY 0/0. C'est une
  référence, pas le codec DEV-03 ; aucun timer n'y existe.
- **E2** `ctest --test-dir build/native-dev02 --output-on-failure` : PASS 4/4,
  dont `contracts_tables_and_status` : 196 cas de **domaine STATUS seulement**,
  table compilée 14 IDs/15 constantes/3 profils, interface abstraite compilée.
  Pas de decode, machine d'état/corrélation ni I/O de production.
- **E3** `python3 tools/reference/imu_calibration_baseline_v1.py` : PASS 8/8
  synthétiques : statique vectorielle, cônes/bijection, gyro disjoint/résidu
  strict, lacet amplitude/durée/transverse, rampe/t0 et ses refus. Ce sont
  fonctions de référence, pas un composant DEV-10 complet ni six captures réelles.
- **E4** `node tools/reference/verify_preparation.mjs` : PASS comparaisons
  exactes des builders historiques calibration/diagnostics/FFB/IMU/profils/
  système, registre numérique et DAG. `v4_policy_reference.mjs` : PASS 86 cas,
  `system_v4_reference.mjs` : PASS 33 checks abstraits session/politique. Ne
  prouvent pas le service IMU v5.
- **E5** `node tools/reference/wire_v4_reference.mjs` : PASS 41/41 + 16 mutations,
  hash fixture intact et comparaison au blob DEV-01. V4 n'est pas la production.
- **E6** `python3 tools/reference/ordinary_v2_reference.py` : PASS record
  complet V2 34 octets/CRC/domaines ; aucun store, A/B ou reprise après coupure.

| Famille | R — verdict et preuve/résiduel | N — verdict et motif | I — verdict et motif | H — verdict et porte |
|---|---|---|---|---|
| IMUC-01 | SKIP — table BEGIN et sorties non exercée ; E4 historique seulement | SKIP — garde sécurité v5 absente | SKIP — harnais S/V absent | SKIP — opérateur/NC/instruments DEV-21 absents |
| IMUC-02 | SKIP — causes IMU réparables v5 non exercées | SKIP — garde/masques runtime absents | SKIP — overlay/refus S/V/C absents | SKIP — non applicable |
| IMUC-03 | SKIP — Enter/isolation/499–500 non exercés | SKIP — gestes et garde absents | SKIP — émission BEGIN non intégrée | SKIP — parcours opérateur DEV-21 absent |
| IMUC-04 | SKIP — E3 sous-cas PASS numérique, parcours et acquisition continus non couverts | SKIP — acquisition DEV-10 absente | SKIP — progression six faces absente | SKIP — captures/référence orientation DEV-21 absentes |
| IMUC-05 | SKIP — E3 sous-cas stabilité/cônes/rampe PASS ; gap/FIFO/saturation et retry complets absents | SKIP — fenêtre/bitmap runtime absents | SKIP — injection RETRY non intégrée | SKIP — refus/reprise physiques DEV-21 absents |
| IMUC-06 | SKIP — E3 sous-cas bijection PASS ; identité/montage/det−1 complets absents | SKIP — validateur complet/identité absent | SKIP — revue et NVS non intégrées | SKIP — manifeste/repère mesuré DEV-21 absent |
| IMUC-07 | SKIP — E3 gyro/résidu/lacet PASS ; chaîne six faces/biais/gravité complète absente | SKIP — acquisition/validation complète absente | SKIP — invalidation brouillon/NVS absente | SKIP — captures instrumentées DEV-21 absentes |
| IMUC-08 | SKIP — E1 domaine action/step PASS ; edges/relâchement non couverts | SKIP — machine gestes absente | SKIP — compteurs CAPTURE non intégrés | SKIP — parcours boutons DEV-08/21 absent |
| IMUC-09 | SKIP — E1 domaines ID/step/ACK PASS ; duplicate/tuple/seq/cycle non couverts | SKIP — E2 domaines STATUS PASS seulement ; machine absente | SKIP — pertes/reorder/retry non intégrés | SKIP — non applicable |
| IMUC-10 | SKIP — E1 interdictions snapshot/flags PASS ; priorité événements/sorties non couverte | SKIP — sécurité/writers service absents | SKIP — injections pendant SAVE absentes | SKIP — scope/isolation DEV-21 absents |
| IMUC-11 | SKIP — E4 timers conduite historiques PASS ; service300/60s/300s non couvert | SKIP — horloges/service runtime absents | SKIP — pertes/reboots v5 non intégrés | SKIP — mesures délais DEV-21 absentes |
| IMUC-12 | SKIP — E1 QUERY structure PASS ; points de coupure non couverts | SKIP — store/A/B absent | SKIP — write/commit/relecture/ACK perdu non intégrés | SKIP — coupures autorisées DEV-21 absentes |
| IMUC-13 | SKIP — E4 blobs calibration historique PASS ; identité/invalidation scénario v5 absent | SKIP — codec record et marqueur absents | SKIP — config/reboot/ARM non intégrés | SKIP — attestation/montage DEV-21 absents |
| IMUC-14 | SKIP — E1 COMMITTED flags/révision/QUERY PASS ; corrélation/sortie/session neuve non couvertes | SKIP — E2 domaine PASS ; corrélation/retour conduite absent | SKIP — transaction/commit/recovery non intégrés | SKIP — opérateur/relecture/sorties DEV-21 absents |
| IMUC-15 | SKIP — E1/E5 PASS tailles/CRC/COBS/sens/domaines ; conservation des timers service et croisement via vrais codecs non couverts | SKIP — E2 domaine PASS ; codec DEV-03 absent | SKIP — versions/fraîcheur/ACK runtime non intégrés | SKIP — non applicable |
| IMUC-16 | SKIP — E1 projection fraîche représentable PASS ; visuels/péremption non éprouvés | SKIP — renderer absent | SKIP — fraîcheur/rendu/QUERY non intégrés | SKIP — photos/lisibilité/réactivité DEV-21 absentes |
| IMUC-17 | SKIP — chronologie worker bloqué v5 absente | SKIP — workers/sorties non implémentés | SKIP — contention/STOP/délais non intégrés | SKIP — scope sous charge DEV-21 absent |
| IMUC-18 | SKIP — non applicable, exclusivement HIL | SKIP — non applicable | SKIP — non applicable | SKIP — aucune isolation mesurée, vibration ou mesure d'actionnement DEV-21 |

Les SKIP N/I relèvent des tickets propriétaires et de DEV-20 avant leurs
acceptations ; ils ne sont pas un échec de compilation des contrats S0. Les
portes DEV-08/G1, DEV-21/G2 et DEV-23/G4 n'ont pas été franchies par cette
livraison ; DEV-22/G3 indépendant reste requis. Ni attestation Enter, ni log,
ni trame acceptée, ni compilation ne prouve l'isolation ou l'arrêt physique.
