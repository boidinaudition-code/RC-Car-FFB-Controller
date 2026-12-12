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
  non qualifiées. `out` est vidé avant toute tentative. Pas d'interpolation.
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

Six fenêtres statiques distinctes de 3 s, stabilité vectorielle maximale,
cônes 10°, séparation/bijection unique parmi les 24 rotations droites, biais
par paires opposées et résidu transversal <=0,5 m/s². Gyro : estimation 3 s
puis contrôle indépendant 3 s disjoint, chaque résiduel strict <1°/s, sans
réestimation. Lacet : immobilité initiale 3 s, attente, rampe positive <=0,5 s,
mouvement 0,5..4 s, trapèzes depuis le sample précédent le franchissement
1°/s, 30..90°, transverse borné en intégrant sa norme, inversion refusée,
confirmation finale +Z de 3 s. Les intégrales de mouvement sont figées au
début du bloc final accepté, pas après ses 3 s. Pas de garde statique pendant
rampe/mouvement ; santé, rails, séquence et temps restent obligatoires.

`candidate()` ne rend le DTO kind4 (biais quantifiés au plus proche) qu'en
REVIEW/étape10, jamais un succès de commit. DEV-11 possède session, requêtes,
dédoublonnage, priorités STOP/NC, conditions d'accès, timers 60/300 s globaux
(dont attentes entre captures), statuts wire et issue de transaction. Son
annulation doit appeler `cancel()` avant toute requête tardive ; `tick(false)`
est une protection additionnelle, pas une alternative à ces interlocks.
DEV-14 possède A/B, CRC, commit/relecture. Aucun ARM, SAVE, COMMITTED ou
transaction_id inventé par ce moteur.

## Diagnostic et mémoire

Pour `imu status` (console DEV-13), lire `identity()/configured()/overruns()`
du driver et `calibrated()/transform()/attitude_initialized()/observed_odr_hz()`
du pipeline, puis `diagnostic()` pour état, âge, erreur et six mesures aux unités
wire. Cadence observée = intervalles réellement traités / durée d'acquisition
(après >=1 s), optionnelle, jamais une qualification automatique. `Capture`
sert `capture imu 1..10` seulement après autorisation de service isolé ;
annulation immédiate sur perte d'autorisation, au plus 5 entrées/s, sans buffer
non borné ni écriture bloquante. Les mesures invalides sont absentes
(`wire_values=nullopt`) et doivent être sérialisées `null`, pas zéro/ancienne
mesure. DEV-19 possède enveloppe JSONL, provenance, compteurs de drops, débit
et sink ; le composant n'imprime jamais dans le chemin critique. Ce dépôt
n'intègre pas encore le parseur/routeur console voiture.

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

La suite compile les **sources de production** `imu.cpp/calibration.cpp`.
La traduction JSON→header ne calcule aucun attendu ; elle lit les 11 contrôles
figés `imu-gravity-v1.json` et `six_faces.json`. Contrôles supplémentaires :
I²C erreur/timeout/identité/configuration/FIFO/rails, réponse des filtres à
8/12/25/40/60 Hz, initialisation/warm-up/âge15ms, 24 repères det+1 et biais en
repère brut, gyro indépendant, lacet positif/négatif/transverse, interruptions,
stabilité vectorielle et horloge wrap. Quatre mutations compilables sont
rejetées : signe gyro, fc, âge inclusif, résiduel gyro strict.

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
portes restent ouvertes. Les tests natifs et les oracles idéaux ne sont ni
une validation matérielle ni le PASS global des familles IMUC.
