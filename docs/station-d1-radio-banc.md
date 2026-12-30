# Station G29/CYD — banc radio D1 sans actionnement

**Mise à jour du 30 décembre 2026.** Le propriétaire a observé le dialogue ESP-NOW sur ses deux cartes. La révision appairée et les journaux ne sont pas joints. Ce profil reste limité aux consignes nulles. Voir [la suite du travail sur la direction](direction-d1.md).

Ce profil de la **station ESP32-S3** vérifie la liaison avec un D1 ESP8266 de banc. Il ne qualifie ni la conduite, ni le volant, ni le véhicule. Le G29 reste **sans alimentation moteur 24 V** ; traction, ESC et servo restent déconnectés. Aucune commande ci-dessous ne flashe de carte. Les validations VBUS, électriques et matérielles et la revue indépendante restent obligatoires.

## Construire une image distincte

Depuis la racine, dans l’environnement [ESP-IDF 5.4.2](toolchain.md), avec un répertoire **et un sdkconfig neufs**, hors du dépôt :

```sh
b=$(mktemp -d "${TMPDIR:?}/station-d1.XXXXXXXX")
timeout 120 idf.py -C firmware/station-s3 -B "$b/idf" \
  -D IDF_TARGET=esp32s3 -D "SDKCONFIG=$b/sdkconfig" \
  -D RC_PROTOTYPE=ON -D RC_D1_RADIO_BENCH=ON \
  -D RC_CONTROLS_QUALIFIED=OFF -D RC_FFB_QUALIFIED=OFF \
  -D RC_PAIRING_DIR= reconfigure
timeout 900 cmake --build "$b/idf" -j 2
```

Cette commande construit **sans appairage** : aucune émission radio. Pour une construction appairée autorisée, `RC_PAIRING_DIR` désigne uniquement le chemin absolu du répertoire local d’appairage hors dépôt, jamais le contenu du fichier. Ne pas publier les images appairées. Sans identité locale conforme, attestation d’isolation, canal fixe et pair unicast ESP-NOW chiffré disponible, la radio reste indisponible. Aucun pair de secours, broadcast ni mode en clair. Le pilote reste responsable du chiffrement ; un CRC et un ACK ne constituent pas une preuve radio physique.

`RC_D1_RADIO_BENCH` est désactivé par défaut. CMake refuse le banc hors prototype S3, avec l’une des deux qualifications, un autre banc ou une injection moteur. Le prototype conserve son **prévol USB interne** ; ne pas sélectionner `RC_FFB_PREFLIGHT` séparément. La bannière `RC_D1_RADIO_BENCH G29/CYD radio=… RAM only; ARM/RUN/service/FFB OFF` identifie l’image. `radio=1` indique un pair configuré, pas un ACK.

## Ce qui peut sortir de la station

- La session reçoit `inhibit_driving(true)` avant son premier cycle. Le contrôle de sécurité existant fournit les événements : PS/STOP prioritaire sur Share/DISARM, y compris si l’appui est relâché dans le même lot HID. Au repos, une commande **neutre** est prévue toutes les 20 ms lorsque la session et l’émetteur le permettent. Un arrêt urgent invalide la session ; maintenir Share ne redemande pas un DISARM à chaque cycle. Une émission impossible invalide le lien plutôt que de mettre la commande en attente.
- [La frontière d’envoi](../firmware/station-s3/main/d1_bench.hpp) redécode les octets v5 juste avant le backend. Seuls `HELLO`, `CONFIRM` et les commandes de drapeau exactement nul, STOP seul ou DISARM seul passent. Pour les trois commandes, **direction, accélérateur et frein sont tous nuls**. Drapeaux combinés, ARM, RUN, service IMU et trames invalides sont refusés, même via un appel direct à la session.
- L’hôte USB G29 conserve l’initialisation native et les arrêts USB. Aucune autorisation de force, publication de consigne, édition ou calibration (volant, pédales, IMU). La croix directionnelle permet de consulter les pages. Le pilote USB non qualifié refuse aussi une autorisation de force injectée. Les watchdogs tâche et RTC ne sont alimentés que si la tâche USB progresse.
- Le CYD conserve l’UART v5 à 115200 bauds, TX 17 / RX 18. Le drapeau `BENCH` masque la direction non qualifiée. Les pédales affichées proviennent des rapports HID frais avec les repères RAM par défaut, pas d’une calibration sauvegardée. L’état local `Failsafe` / `ConfigInvalid` est attendu ; `FFB_LOCKED` reste actif. Les indications génériques de configuration du CYD n’autorisent pas la calibration.

## STOP NC : défaut mémorisé, pas niveau de D5

Le D1 traite l’ouverture de D5 localement, invalide sa session et refuse les échanges tant que la fermeture n’est pas stable depuis 30 ms. Même fermé au démarrage, le contact n’est pas encore qualifié pendant cette période. `d1/src/safety.cpp` publie les défauts actifs **ou mémorisés** : `STOP_NC` peut donc rester présent après fermeture. La télémétrie v5 ne transporte ni le niveau de D5 ni son compteur de fronts. Consulter **sur le D1** `NC=STOP` / `NC=CLOSED` et `edges` ; un ACK ou une reprise radio ne prouve pas la fermeture.

La [matrice de sécurité, §3](safety-matrix.md) impose de poursuivre le diagnostic sans répéter STOP pour une même cause. Or l’invalidation vide l’observation radio : lire son masque vide comme une disparition du défaut créait un nouveau front à chaque reconnexion. **Uniquement dans `RC_D1_RADIO_BENCH`**, [le contrôle station](../firmware/station-s3/main/proto_control.hpp) conserve en RAM la dernière indication `STOP_NC` entre deux observations valides (session, télémétrie et progression d’ACK fraîches). La première indication déclenche STOP prioritaire et invalidation ; le même bit au retour permet le flux neutre et les ACK, toujours en `Failsafe`, sans effacer les défauts. Hors liaison, l’état distant reste inconnu. PS/STOP, Share/DISARM et les autres causes gardent leurs propres priorités.

Seul un masque valide sans le bit, suivi de sa réapparition, permet à la station de distinguer un nouveau front NC. Une réouverture physique pendant que le bit reste mémorisé **n’est pas distinguable à distance** ; elle reste prioritaire sur le D1. Un redémarrage de la station perd cette mémoire et traite de nouveau la première indication. Cette règle ne s’applique pas au prototype ordinaire.

## NVS préservée

Dans cette variante, [la station](../firmware/station-s3/main/proto_station.cpp) ne compile ni initialisation, ni ouverture, ni lecture, ni écriture NVS, ni tâche de sauvegarde. Aucun enregistrement valide n’est simulé. Le prérequis NVS du prototype ordinaire ne s’applique pas à ce profil : `components/radio/prototype.cpp` utilise déjà `wifi.nvs_enable=false` et `WIFI_STORAGE_RAM`.

Le [complément sdkconfig](../firmware/station-s3/sdkconfig.d1-bench) s’ajoute **uniquement** au banc. Vérifier dans le `sdkconfig` généré que `CONFIG_ESP_WIFI_NVS_ENABLED`, `CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE` et `CONFIG_ESP_PHY_INIT_DATA_IN_PARTITION` sont désactivés. Avec IDF 5.4.2, `esp_phy/src/phy_init.c` effectue alors la calibration RF complète sans charger ni réécrire de données NVS. Le composant `esp_phy` conserve une dépendance transitive `nvs_flash` dans l’SDK ; sa présence au build n’implique pas l’initialisation de la partition.

CMake contrôle la configuration résolue, pas seulement les valeurs par défaut, et exige aussi le maintien de la PHY USB, des watchdogs et du brownout. Le compilateur refuse les macros de persistance ou de qualification incompatibles. En cas de cache incompatible, repartir d’un répertoire neuf, **sans effacer la NVS**.

## Lire `RCCHK1 S <ms> <masque>`

Chaque valeur doit rester vraie pendant toute la fenêtre d’une seconde. Un trou d’échantillonnage supérieur à 50 ms relance la fenêtre. Il s’agit d’un masque décimal, pas d’un feu vert de conduite.

| Valeur | Condition sur la station de banc |
| ---: | --- |
| `1` | Session valide, état et télémétrie reçus, dernière télémétrie et dernière progression d’ACK âgés de **moins de 150 ms**. Indépendant de la qualification, du G29, du CYD et des capteurs distants. |
| `2` | Rendu CYD confirmé et en progression depuis moins de 500 ms. |
| `4` | G29 natif C24F/6401, rapports valides et frais, arrêt USB confirmé pour l’époque courante et transport au repos. |
| `8` | Configuration persistante vérifiée : **toujours absent** sur ce banc. |

Sur ce banc, une interruption CYD (`HELLO` d’une nouvelle époque, `UI_STATUS.render_fault`) reste transmise à la sécurité. Elle ne suffit pas à déclarer la radio perdue : la sonde distingue la perte radio avant de lire l’UART, vérifie la fraîcheur sur l’observation reçue et exige que **la même session** soit encore valide après l’émission et les décisions d’arrêt. Elle ne rétablit pas l’observation effacée par la sécurité. Avec G29 sain, un rendu en défaut et des ACK qui progressent donnent donc `5`. Si un refus d’émission, STOP/DISARM, une expiration ou une autre invalidation survient dans cette fenêtre, même au même cycle que l’erreur de rendu, le masque tombe à `4`.

Un D1 en `Failsafe`, `validity=0`, `local_accel_cap_pct=0` peut donc donner `1` seul ou `7` avec les deux périphériques locaux. L’état distant, son défaut, l’âge et le RTT disponible sont rapportés sans inventer d’IMU, de batterie, de RSSI, de PWM ni de plafond valide. Si l’ACK se fige, le lien expire, l’état distant redevient inconnu et `6` reste possible avec USB et CYD sains. Le contrôle de première installation du prototype normal n’est pas un critère d’acceptation du banc.

## Tests natifs sans périphérique

```sh
b=$(mktemp -d "${TMPDIR:?}/station-d1-tests.XXXXXXXX")
timeout 40 cmake -S tests/integration/station -B "$b" -DCMAKE_BUILD_TYPE=Release
timeout 160 cmake --build "$b" -j 2
timeout 95 ctest --test-dir "$b" --no-tests=error --output-on-failure -j 2
```

Les mêmes tests sont inclus dans `tests/native`. Ils exercent les branches CMake avec enregistrement IDF simulé, la frontière d’envoi, le pilote USB sur faux SDK et la vraie boucle `app_main()` sur horloge, UART, HID et transport simulés. Le pair synthétique utilise la session commune, **pas** le firmware ESP8266. Les [régressions `station_d1_nc*`](../tests/integration/station/nc_test.cpp) rejouent les observations station à froid, après ouverture sur lien établi et en absence de liaison au démarrage, puis les pertes, la reprise et les nouveaux fronts. Ces tests ne mesurent ni le temps réel, ni la préservation sur flash physique, ni l’interopérabilité ou le chiffrement sur les ondes.
