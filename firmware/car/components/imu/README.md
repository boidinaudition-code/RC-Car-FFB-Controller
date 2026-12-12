# IMU véhicule — DEV-10

Composant C++17 passif, sans tâche lancée, sortie servo/ESC, FFB, radio, stockage
ni initialisation matérielle au boot. Références normatives :
[FFB](../../../../docs/force-feedback.md),
[calibration](../../../../docs/calibration.md),
[baseline de conception](../../../../docs/imu-calibration-baseline-v1.md).
Les seuils sont implémentés comme critères de **conception**, non qualifiés.

## Interfaces et responsabilités d'intégration

- `IdfI2c::open(address)` utilise exclusivement les GPIO du `board_profile`
  (SDA8/SCL9), 400 kHz, adresse 0x6a/0x6b **attestée** ; pas de scan. Pullups
  externes et adresse à vérifier. `close()` explicite ; instance non copiable.
- `Lsm6dsox::configure()` : WHO_AM_I=0x6c, reset borné (32 lectures maximum),
  BDU/incrémentation, accel/gyro 208 Hz, ±16 g / ±2000 °/s, FIFO non compressée
  continue et batching sans décimation. Chaque écriture de configuration est
  relue. Transactions I²C avec timeout demandé de 1 ms ; ce n'est pas une
  mesure de latence, notamment sous la granularité FreeRTOS à qualifier.
- `read_pair(timing,out)` consomme au plus deux mots FIFO, refuse débordement,
  plein, tags/cycles incompatibles, rail >=98 %, erreur/timeout et métadonnées
  non qualifiées. Entre deux paires acceptées, le driver exige la séquence
  suivante (u32 modulo) et un temps strictement croissant avec dt ∈ [3,15[ ms.
  `out` est vidé avant toute tentative, même si seule la seconde lecture
  échoue. Une FIFO sans paire ne change pas la dernière référence. Pas d'interpolation.
  Les registres/unités ont été vérifiés contre DS12814 Rev4 et le header du
  [pilote ST v3.3.1](https://github.com/STMicroelectronics/lsm6dsox-pid/tree/82e615e799f2683f2e6562c4df7d6193313b15df)
  ; aucun code ST ni dépendance tierce n'est importé.
- **Le timestamp fourni doit être celui de l'acquisition appariée, jamais celui
  du poll I²C, ni une reconstruction arbitraire `n/208`.** `sequence`,
  `consecutive`, `healthy`, `cadence_qualified` viennent du backend qualifié de
  service FIFO/horloge. Les flags sont faux par défaut. Le compteur de tag
  modulo 4 ne suffit pas à exclure quatre cycles perdus. L'association réelle
  des deux capteurs, le tag counter et l'horodatage FIFO restent à qualifier
  DEV-21 ; sans cette preuve, `cadence_qualified=false`, aucune sortie valide.
- `AcquisitionClock` étend un compteur µs u32 avec wrap, rejette doublon/saut
  arrière ou ambigu (>=demi-plage). Appeler plus souvent que la demi-plage et
  invalider acquisition/attitude sur tout rejet ; il ne détecte pas un reset
  matériel qui ressemble à une petite progression. Un reboot ouvre un nouvel
  epoch et reconstruit les objets, sans reprise de conduite.
- `Pipeline::calibration()` reçoit seulement un DTO kind4 déjà décodé/validé
  par DEV-14 (CRC, révision, identité et marqueur relus). Il revérifie identité,
  montage attesté et det+1 ; biais en repère brut, soustraction **avant** R.
  Aucun codec/persistance concurrent.
- `initialize_flat()` : 3 s continues à plat +Z, santé/cadence/continuité,
  contrôles bruts et corrigés, résiduel gyro strict <1°/s, écarts vectoriels
  maximaux. Après succès, cesser de l'appeler et passer à `process()`.
  Attitude volatile, puis warm-up >=200 ms ; aucun ARM/RUN n'est décidé ici.
- `process()` : compensation gravité du contrat, puis deux biquads Butterworth
  12 Hz/208 Hz par canal, états indépendants, avant lecture à 50 Hz par DEV-13.
  Sur **toute** erreur du driver/backend, l'intégrateur appelle immédiatement
  `invalidate(error)` ; ne pas conserver une dernière valeur après I²C invalide.
  FIFO vide n'est pas un nouvel échantillon : lire la fraîcheur sans renouveler
  les timestamps. Toute discontinuité perd l'attitude et exige à nouveau le
  contrôle immobile ; jamais de réarmement implicite.
- `reading(now_us)` doit être appelée à chaque tick de sécurité et au TX même
  sans données nouvelles. Âge basé sur dernier échantillon traité, pas retard
  filtre. À >=15 ms local, temps futur ou état invalide : pas de mesure valide,
  état/filtres réinitialisés. La garde distante >=30 ms reste indépendante.
  Ne jamais utiliser le seul bool de `process()` comme autorisation de conduite.

## Mesures de calibration CYD

`Calibration` est le moteur de mesure voiture, **pas** la transaction v5.
`start()` exige montage/identité attestés. `capture(step,now_us)` exige une
nouvelle action explicitement validée par DEV-11, étapes 2..9 dans l'ordre.
Pendant toute capture appeler `feed(sample,now_us)` et `tick(now_us,interlocks)`
à chaque tick, même sans I²C. Une fenêtre interrompue passe RETRY, progression
zéro, nouvel Enter obligatoire, faces précédentes conservées. Un refus de
revue finale de repère détruit le brouillon. `cancel()` détruit tout accès au
candidat. Perte d'interlocks : annulation, pas de simple retry.

- **Contrat v5** : captures 2..9 sur Enter frais, dans l'ordre `+Z, -Z, +X,
  -X, +Y, -Y`, puis gyro à plat et lacet manuel à gauche. Aucun échantillon
  acquis avant la demande de capture ne peut compter, même s'il est encore frais.
- **Baseline v1 relue pour la conception** (`docs/contracts.md`, §9) :
  fenêtres de 3 s continues, gyro brut <=5°/s, norme brute g±0,5 m/s²,
  écarts vectoriels maximaux à la moyenne <=0,25 m/s² et <=1°/s. Orientation :
  cône de 10°, séparation opposée >=160° et inter-axes >=70°, bijection parmi
  les 24 repères droits et comparaison au montage attesté. Biais par paires
  opposées, demi-différence g±0,5, résidu transversal corrigé <=0,5 m/s².
  Gyro : estimation puis contrôle disjoint de 3 s, norme accel corrigée
  g±0,5 et résiduel gyro de chaque sample strictement <1°/s au contrôle.
  Lacet : départ et retour à plat de 3 s chacun ; franchissement de 1°/s,
  puis >5°/s en <=0,5 s ; mouvement de 0,5..4 s, intégration trapézoïdale de
  30..90°, transversal <=10° et <=25 % du lacet ; rejet à <=−1°/s ou à
  >=1° d'inversion intégrée. Pas de garde statique pendant rampe/mouvement ;
  santé, rails, séquence et temps restent obligatoires. Intégrales figées au
  début du bloc final accepté, pas à la fin de ses 3 s.
- **Intégration UI à acter en revue DEV-11/15/17, sans nouveau champ v5** :
  à l'étape 9 `CAPTURING`, `progress_pct < 50` signifie « rester à plat » ;
  `>= 50` signifie « pivoter à gauche, puis rester immobile à plat ». La
  moitié initiale est acquise, le mouvement n'apporte aucun pourcentage et
  la moitié finale reflète l'immobilité en cours. Un bloc final interrompu
  retombe à 50 ; un RETRY retombe à 0. Seul `REVIEW` à 10 confirme la mesure.
  Utiliser un statut corrélé frais, jamais une minuterie locale déduite.
- **Qualification DEV-21 encore ouverte** : tester ces seuils sur le montage
  identifié (cônes/gabarit, stabilité, dérive, cadence, geste/signe et
  vibrations). Aucune nouvelle valeur physique à figer dans ce lot ; si la
  qualification invalide une borne, documenter puis arbitrer et revalider
  avant tout changement. Ne pas traiter la baseline comme une preuve physique.

`candidate()` ne rend le DTO kind4 (biais quantifiés au plus proche) qu'en
REVIEW/étape10, jamais un succès de commit. DEV-11 possède session, requêtes,
dédoublonnage, priorités STOP/NC, conditions d'accès, timers 60/300 s globaux
(dont attentes entre captures), statuts wire et issue de transaction. Son
annulation doit appeler `cancel()` avant toute requête tardive ; `tick(false)`
est une protection additionnelle, pas une alternative à ces interlocks.
DEV-14 possède A/B, CRC, commit/relecture. Aucun ARM, SAVE, COMMITTED ou
transaction_id inventé par ce moteur.

## Diagnostic et mémoire

`imu/service.hpp` raccorde le driver, le pipeline et le moteur CYD, dans une
seule tâche propriétaire. Appeler `Service::configure()` pour (ré)initialiser ;
`acquire()` lit une paire et ne transmet au moteur CYD que le brut frais en
service isolé. `tick()` tourne même sans paire ; une erreur I²C/FIFO/rail
invalide immédiatement le pipeline. Une FIFO vide seule n'est pas une panne
avant l'échéance locale. Les paires datées au plus tard au défaut ou à la
reconfiguration ne servent jamais à la reprise.

Routage pour DEV-13 : `imu status` lit `imu_status(now)` ; `capture imu N`
appelle `capture_imu(now,N,isolated_passive)` puis `capture_sample()` en service
isolé, au plus 5 Hz, annulation à la perte d'autorisation. `LogSample` porte
les champs nommés du log IMU : booléen `valid`, âge, mesures en cm/s², dixièmes
de °/s et compteur FIFO. Champ absent → `null`, jamais la dernière mesure.
Le statut distingue ODR nominale de l'observation calculée après >=1 s ;
celle-ci n'est pas une qualification. Pas d'E/S console, de JSONL, de
stockage ni d'accès aux actionneurs dans le composant.

`imu_ready()` est uniquement le prédicat IMU local (fraîcheur <15 ms, attitude
et warm-up, prêt hors service isolé) ; `imu_rx_ready()` exige validité explicite
et âge transmis <30 ms. DEV-13 doit les combiner aux interlocks et à la
fraîcheur de liaison/session à chaque évaluation. Aucune transition ARM/RUN,
réactivation automatique, attestation ou timestamp produit par ce service.
Le main passif, le routeur console et la machine d'armement ne sont pas
montés ici ; côté CYD, les transports et le rendu restent aux tâches aval.

`Pipeline` et `Calibration` ont chacun un buffer fixe d'environ 48 KiB :
les allouer statiquement ou explicitement en RAM interne, **pas sur la pile
FreeRTOS**, pas en ISR/callback radio. Aucune allocation dynamique dans les
algorithmes. Mesurer RAM restante, temps de clôture des fenêtres, watchdog et
latences sous DEV-13/21 ; le natif ne démontre aucun budget temps embarqué.

## Tests et limites

```sh
cmake -S tests/native/imu -B build/imu
cmake --build build/imu
ctest --test-dir build/imu --output-on-failure
python3 tests/native/imu/mutation_probe.py
```

La suite compile les **sources de production** `imu.cpp/calibration.cpp/service.cpp`.
La traduction JSON→header ne calcule aucun attendu ; elle lit les 11 contrôles
figés `imu-gravity-v1.json` et `six_faces.json`. Contrôles supplémentaires :
I²C erreur/timeout/identité/configuration/FIFO/rails, réponse des filtres à
8/12/25/40/60 Hz, initialisation/warm-up/âge15ms, 24 repères det+1 et biais en
repère brut, gyro indépendant, lacet positif/négatif/transverse, interruptions,
stabilité vectorielle et horloge wrap. Les mocks de bout en bout passent
par le FIFO jusqu'aux diagnostics, au prédicat IMU et au brouillon CYD.
Cinq mutations compilables sont rejetées : signe gyro, fc, âge inclusif,
résiduel gyro strict et absence d'invalidation de service sur timeout.

La suite est autonome : l'ajout `add_subdirectory(imu)` au CTest racine doit être
coordonné par l'intégrateur (hotspot S1 signalé), de même que son exécution CI.
Ni le CMake racine partagé ni le main voiture ne sont changés ici.

Build car ESP-IDF **v5.4.2 exécuté avec succès** pendant la reprise de revue :
compilation réelle de `imu.cpp`, `calibration.cpp` et `idf_i2c.cpp`, génération
ELF et binaire ; aucun header IDF simulé. SDK au commit
`f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0`, Python 3.13.5 et toolchain
Xtensa `esp-14.2.0_20241119`. L'environnement Python 3.14 initial n'avait pas
les dépendances ; le venv IDF 3.13 existant les valide. `export.sh` échoue
encore sur GDB/OpenOCD absents : build sans matériel via `tools/idf.py`,
avec le venv, les compilateurs et les variables IDF explicitement activés,
sans désactiver les vérifications de dépendances/version. Les journaux et la
commande hôte sont remis dans la carte DEV-10 ; ils ne prouvent pas la CI
sur le candidat final. Station/CYD inchangés. Aucun flash, capteur ou sortie active.

[Implantation V0.5](../../../../hardware/vehicle/README.md) : fixation IMU
rigide, axes/déport/point de référence/incertitude **non mesurés**. Les 44 mm
sont un entraxe de fixation, pas un bras IMU. Accélération locale au point
capteur, aucune compensation de bras de levier, estimation de vitesse ou
adhérence. DEV-21/RV6 relève le montage et les rotations instrumentées,
qualifie cadence réelle, warm-up, seuils, vibrations et signe ; toutes ces
portes restent ouvertes ([protocole DEV-21](../../../../docs/reviews/DEV-10-protocole-qualification-DEV-21.md)). Les tests natifs et les oracles idéaux ne sont ni
une validation matérielle ni le PASS global des familles IMUC.
