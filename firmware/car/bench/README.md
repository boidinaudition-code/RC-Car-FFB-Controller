# Banc voiture : lire le LSM6DSOX sur la console USB

Ce projet ESP-IDF distinct ne pilote rien. `firmware/car` reste la fondation inerte ; sélectionner **`firmware/car/bench`** construit l’application de lecture. Pas de NVS, de radio, d’ARM, de FFB ni d’initialisation des sorties ESC/servo. Les seules écritures de l’application sont les registres volatils de l’IMU et la console. Ce profil ne valide ni le câblage, ni la calibration, ni la conduite.

## Compiler seulement

Dans l’environnement [ESP-IDF v5.4.2 épinglé](../../../docs/toolchain.md), depuis la racine du dépôt, partir de répertoires de build neufs :

```sh
idf.py -C firmware/car/bench -B "$PWD/build/car-bench" -D IDF_TARGET=esp32s3 -D SDKCONFIG="$PWD/build/car-bench/sdkconfig" -D CAR_IMU_ADDRESS=0x6a build
idf.py -C firmware/car -B "$PWD/build/car" -D IDF_TARGET=esp32s3 -D SDKCONFIG="$PWD/build/car/sdkconfig" build
python tests/native/imu/check_car_elf.py car-imu-bench build/car-bench/car_imu_bench.elf
python tests/native/imu/check_car_elf.py car build/car/car.elf
```

[Profil](../../../hardware/BOARD_PROFILE.md) : I²C0, SDA GPIO8, SCL GPIO9, 400 kHz, pull-ups externes attendues. [Breakout Adafruit #4438](../../../docs/wiring.md) : adresse 7 bits `0x6a` par défaut. Pour le strap alternatif **déjà identifié**, construire avec `-D CAR_IMU_ADDRESS=0x6b`. Ni scan, ni bascule automatique. L’adresse de build ne prouve pas l’adresse montée.

## Interpréter le texte

Sortie standard sur le contrôleur **USB Serial/JTAG natif du S3** (port CDC ACM côté hôte, pas le pont USB-UART ni un hôte USB). Pas de protocole d’entrée ni de commande de contrôle. Les lignes applicatives commencent par `bench` ; les logs du SDK sont distincts. Aucune commande de flash ou de manipulation matérielle n’est nécessaire aux vérifications ci-dessous.

- `probe addr=… who_am_i=… result=… sample=none` : le pilote a tenté WHO_AM_I ; `unknown` signifie qu’aucun octet n’a été lu, pas que l’identité vaut zéro. `0x6c` est attendu. `ok` implique aussi configuration et relecture réussies. Une autre identité arrête la tentative avant configuration.
- `accel_m_s2=x,y,z gyro_rad_s=x,y,z` : axes du **capteur**, accélération spécifique (gravité incluse) en m/s², vitesse angulaire en rad/s. Ni rotation vers le véhicule, ni correction de biais. Le pilote configure 208 Hz, ±16 g, ±2000 °/s ; le banc met ensuite la FIFO en bypass. Il écarte les registres de sortie précédents, attend 10 ms, exige les deux bits de données nouvelles et lit les deux triplets sous BDU. Ces triplets ne sont **pas** une paire FIFO horodatée ou qualifiée pour la conduite.
- Une fenêtre de lecture atteignant 50 ms, ou un bit de disponibilité manquant, donne `error=stale sample=none`. Dans une fenêtre fraîche, un seul axe suffit à retirer **les deux triplets** : `error=saturation sample=none` si sa valeur absolue atteint 98 % du rail numérique (32 113 points ou plus) **ou** 98 % de la plage physique (1 960 °/s pour le gyro, 15,68 g pour l’accéléro). Au gain de 0,070 °/s par point, ±27 999 points restent admissibles ; ±28 000 sont rejetés. Une nouvelle fenêtre suit une pause de 200 ms, sans rattrapage : **au plus 5 lignes de mesure/s**, pas une garantie de débit ni de latence USB.
- `io`, `timeout`, `identity` ou `configuration` : aucun chiffre de remplacement ; erreur d’ouverture, de probe ou arrêt du lecteur, sans nouvelle tentative automatique. Chaque transaction demande 1 ms (tick FreeRTOS de 1 ms) ; le reset du pilote est borné à 32 lectures. Une erreur de fermeture est signalée séparément.
- Une ligne de mesure décrit uniquement sa fenêtre. `sample=none` retire toute mesure précédente ; en cas de silence ou déconnexion, ne pas maintenir la dernière ligne comme valeur courante. Une console texte ne peut pas effacer l’historique du terminal.

## Vérifier sur PC

```sh
cmake -S tests/native -B build/native
cmake --build build/native
ctest --test-dir build/native --output-on-failure
ctest --test-dir build/native -V -R '^imu_bench_console$'
```

Le test imprime le texte du vrai lecteur/pilote avec registres et horloge simulés : absence, mauvaise identité, lecture, perte pendant la seconde moitié d’une lecture, données non renouvelées et expiration. Les octets de test ne font pas partie du firmware. Ni ce test, ni le lien Xtensa, ni l’inspection ELF ne prouvent une mesure physique, la qualité des pull-ups ou la réception du texte sur un port USB réel.
