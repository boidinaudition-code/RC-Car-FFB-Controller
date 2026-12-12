# Environnement DEV-01

Les trois applications sont des fondations sans initialisation de périphérique ni sortie motrice. Elles ne constituent pas un firmware de conduite et ne doivent pas être flashées sur matériel non qualifié.

## Versions et dépendances

- ESP-IDF **v5.4.2**, commit `f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0` ; image CI `espressif/idf@sha256:4317595a911886e04cbc6d731315d5fc2918e510b6733fc7d03381ab2d270082` (manifest multi-architecture). Toolchain Xtensa et RISC-V IDF : `esp-14.2.0_20241119` ; ULP `2.38_20240113`.
- C++17 ; composants internes ESP-IDF uniquement, aucune dépendance tierce additionnelle. Actions checkout et upload-artifact fixées par commit dans le workflow. Runner natif Ubuntu 24.04 : les versions de compilateur/CMake du runner ne sont pas figées ; elles sont imprimées dans les logs.
- Code original sous [MIT](../LICENSE). ESP-IDF est distribué sous Apache-2.0 avec composants tiers et notices propres : consulter `LICENSE`, `components/*/LICENSE*` et les métadonnées de sous-modules de la version exacte avant redistribution ; aucune copie de code GPL ni pilote tiers importée ici.

## Commandes

Dans un shell ESP-IDF v5.4.2 activé, à la racine du dépôt :

```sh
idf.py -C firmware/station-s3 -B "$PWD/build/station-s3" -D IDF_TARGET=esp32s3 build
idf.py -C firmware/car -B "$PWD/build/car" -D IDF_TARGET=esp32s3 build
idf.py -C firmware/dashboard-cyd -B "$PWD/build/dashboard-cyd" -D IDF_TARGET=esp32 build
cmake -S tests/native -B build/native
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

La CI exécute ces commandes en matrice et conserve les journaux comme artefacts `build-*-log` et `native-test-log`. Un workflow ajouté n'est pas une preuve d'exécution CI ; attendre un run vert sur le SHA intégré. Le préflight Node reste dans le workflow existant.

## Cartes et limites

Le profil centralise les GPIO de [BOARD_PROFILE](../hardware/BOARD_PROFILE.md) ; les GPIO CYD sont proposés seulement. Les deux S3 ciblent 16 MiB de flash et PSRAM octale ; l'ESP32 CYD conserve les valeurs IDF par défaut en attendant l'identification. Aucune fréquence n'est imposée par les defaults du projet : IDF 5.4.2 sélectionne actuellement 80 MHz pour S3 et 40 MHz pour ESP32, valeurs **non validées matériellement**. La taille et le mode réels doivent être vérifiés avant flash. Le build ne prouve ni 8 MiB de PSRAM, ni câblage, ni compatibilité électrique.

L'IDF fournit les composants `usb` (host S3) et `esp_lcd`, mais aucune intégration HID, contrôleur LCD CYD ou LSM6DSOX n'est incluse ni validée ici. Identifier la variante LCD et choisir/épingler les pilotes dans les tickets dédiés. L'USB host ne prouve pas l'énumération DFGT ou VBUS ; I2C ne prouve pas le capteur. Aucun test matériel. Les allocations futures pour DMA/ISR et les chemins critiques doivent respecter les capacités IDF et rester en RAM interne ; aucune allocation DMA n'est créée ici.
