# Environnement DEV-01

Les trois applications sont des fondations sans initialisation de périphérique ni sortie motrice. Elles ne constituent pas un firmware de conduite et ne doivent pas être flashées sur matériel non qualifié.

Le [profil voiture de banc IMU vers USB](../firmware/car/bench/README.md) est une quatrième cible, distincte et volontaire ; la commande de build voiture ordinaire reste inerte.

## Versions et dépendances

- ESP-IDF **v5.4.2**, commit `f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0` ; image CI `espressif/idf@sha256:4317595a911886e04cbc6d731315d5fc2918e510b6733fc7d03381ab2d270082` (manifest multi-architecture). Toolchain Xtensa et RISC-V IDF : `esp-14.2.0_20241119` ; ULP `2.38_20240113`.
- C++17 ; composants internes ESP-IDF uniquement, aucune dépendance tierce additionnelle. Actions checkout et upload-artifact fixées par commit dans le workflow. Le job natif utilise la même image IDF immuable par digest que les firmwares, et imprime `cmake --version` et `c++ --version` dans son journal : leurs versions exactes dans l'image restent à relever lors du premier run CI, non exécuté ici. Le runner hôte et son noyau restent mouvants ; le digest fige le système de fichiers de l'image, pas l'hôte ni l'architecture choisie. Le résultat local sur hôte n'est pas une reproduction du conteneur.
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

Dans l'image ESP-IDF épinglée, CMake est déjà installé via `idf_tools.py`. Le job natif doit activer l'environnement avec `. /opt/esp/idf/export.sh` pour le rendre disponible, puis utiliser le compilateur hôte `c++`, sans sélectionner les compilateurs Xtensa/RISC-V ni réinstaller CMake.

## Cartes et limites

Le profil centralise les GPIO de [BOARD_PROFILE](../hardware/BOARD_PROFILE.md) ; les GPIO CYD sont proposés seulement. Les deux S3 ciblent 16 MiB de flash et PSRAM octale ; l'ESP32 CYD conserve les valeurs IDF par défaut en attendant l'identification. Aucune fréquence n'est imposée par les defaults du projet : IDF 5.4.2 sélectionne actuellement 80 MHz pour S3 et 40 MHz pour ESP32, valeurs **non validées matériellement**. La taille et le mode réels doivent être vérifiés avant flash. Le build ne prouve ni 8 MiB de PSRAM, ni câblage, ni compatibilité électrique.

## Disponibilité logicielle étudiée, sans intégration matérielle

- **USB Host / HID S3.** L'[API USB Host IDF 5.4.2 pour ESP32-S3](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/usb_host.html) fournit la couche hôte. Le composant séparé [usb_host_hid 1.0.4](https://components.espressif.com/components/espressif/usb_host_hid/versions/1.0.4/readme) (licence [Apache-2.0](https://components.espressif.com/components/espressif/usb_host_hid/versions/1.0.4/license)) documente `usb_host_install`, `hid_host_install`, la réception de rapports bruts et `hid_class_request_set_report` pour les interfaces HID classe 0x03. Les handlers décodés sont limités au boot protocol ; cela ne démontre ni les rapports propriétaires DFGT, ni le transport OUT, ni sa réénumération ou VBUS. Cette version est une référence étudiée, pas une dépendance retenue ni une compatibilité IDF/DFGT testée ici.
- **LCD CYD.** L'[API SPI LCD IDF 5.4.2](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32/api-reference/peripherals/lcd/spi_lcd.html) fournit `esp_lcd_new_panel_io_spi` et le pilote ST7789 `esp_lcd_new_panel_st7789`. L'[exemple IDF v5.4.2](https://github.com/espressif/esp-idf/tree/f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0/examples/peripherals/lcd/spi_lcd_touch) montre ILI9341 via un composant externe ; [esp_lcd_ili9341 1.2.0](https://components.espressif.com/components/espressif/esp_lcd_ili9341/versions/1.2.0/readme) est publié sous [Apache-2.0](https://components.espressif.com/components/espressif/esp_lcd_ili9341/versions/1.2.0/license). Ce sont des pistes, pas l'identification du contrôleur CYD ni une preuve de compatibilité de ce composant avec notre image. Révision, initialisation, SPI et rétroéclairage restent à confirmer. Aucun pilote supplémentaire ni tactile actif n'est inclus.
- **LSM6DSOX.** Le [pilote C indépendant de plateforme ST v3.3.1, commit 82e615e799f2683f2e6562c4df7d6193313b15df](https://github.com/STMicroelectronics/lsm6dsox-pid/tree/82e615e799f2683f2e6562c4df7d6193313b15df) nécessite des callbacks `read_reg` / `write_reg` et un adaptateur I2C ou SPI ; il est sous [BSD-3-Clause](https://github.com/STMicroelectronics/lsm6dsox-pid/blob/82e615e799f2683f2e6562c4df7d6193313b15df/LICENSE). Référence étudiée seulement, non importée ni compilée dans ces fondations ; identité, câblage et lecture du capteur restent à vérifier.

Les versions de ces références ne sont pas des dépendances de build : un choix ultérieur devra les tester avec IDF 5.4.2, les verrouiller et conserver leurs licences et notices avant redistribution. Les allocations futures pour DMA/ISR et les chemins critiques doivent respecter les capacités IDF et rester en RAM interne ; aucune allocation DMA n'est créée ici. Aucun test matériel.
