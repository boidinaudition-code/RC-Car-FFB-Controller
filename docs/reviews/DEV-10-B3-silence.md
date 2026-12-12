# DEV-10 B3 — silence FIFO pendant REVIEW

Base : `22d91dceb421a56c411885a01df6a979eed06dcb`.
Branche : `dev/DEV-10-b3-silence`. Exécution Hermes native openai-codex.
Référence : revue jean-verif de t_176b1a56, contracts.md §3.2 et baseline IMU §2.

## Correction bornée

`Service::expire` annule uniquement le brouillon en REVIEW lorsque le silence
atteint 15 000 µs. Les cinq entrées convergent sur cette garde : tick, acquire,
imu_status, imu_ready, capture_sample. Ni protocole, ni persistance, ni refactor.
Le moteur en capture conserve son RETRY/SENSOR et ses faces acceptées ; les
lectures de statut/prédicat ne font pas avancer son timer, comme auparavant.
La capture de diagnostic continue de fournir des logs invalides, pas des valeurs
anciennes. Le record chargé (repère et biais distincts) reste inchangé après
expiration et récupération. Aucun stockage n'est appelé par ce composant ;
cela ne constitue pas un essai de persistance NVS réelle.

## RED avant correction produit

Test ajouté à `tests/native/imu/imu_test.cpp`, sur vrai Service et mock FIFO :
six faces, gyro et lacet jusqu'à REVIEW, maintien à 14 999 µs, révocation attendue
à 15 000 µs, puis retour du flux sans nouveau BEGIN et sans Service::configure.
Les cinq entrées échouent avant correction sur la révocation et la conservation
du statut terminal après retour du flux. CTest renvoie 8 (IMU échoue, autres 2/2).

Commandes :

    cmake -S tests/native/imu -B build/b3-imu
    cmake --build build/b3-imu -j2
    ctest --test-dir build/b3-imu --output-on-failure

La sonde jointe a été copiée dans build/b3-proof ; seuls le chemin d'include et
la typo `Lsm6dso*` → `Lsm6dsox` ont été corrigés dans cette copie. L'original
reste intact. Compilation :

    g++ -std=c++17 -Wno-return-type -Ibuild/b3-imu -Ifirmware/car/components/imu/include -Icomponents/contracts/include build/b3-proof/imu_review_silence_probe.cpp build/b3-imu/libimu_under_test.a -o build/b3-proof/probe

Sonde RED : code 1, REVIEW=1, candidate=1 ; GREEN : code 0, REVIEW=0, candidate=0.

## GREEN et régressions exécutées

- Commandes IMU ci-dessus : 3/3 ; exécution directe de imu_test : cinq entrées OK.
- `cmake -S tests/native -B build/b3-native && cmake --build build/b3-native -j2 && ctest --test-dir build/b3-native --output-on-failure` : 7/7.
- `cmake -S tests/native/imu -B build/b3-asan -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined -no-pie'`, build puis `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/b3-asan --output-on-failure` : 3/3, aucun diagnostic sanitizer.
- Build voiture : ELF et binaire générés avec ESP-IDF 5.4.2, commit SDK
  `f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0`, Python 3.13.5, Xtensa
  `esp-14.2.0_20241119`. SDK/tools existants sous t_2c05e224, lecture seule.
  IDF_PATH, IDF_TOOLS_PATH, IDF_PYTHON_ENV_PATH et PATH des compilateurs activés
  explicitement, sans export.sh ni suppression des contrôles de dépendances.

    python "$IDF_PATH/tools/idf.py" -C firmware/car -B "$PWD/build/b3-car" -D SDKCONFIG="$PWD/build/b3-car/sdkconfig" -D IDF_TARGET=esp32s3 build

Journaux locaux non versionnés sous `build/b3-proof/` : red.log, green.log,
probe-red.log, probe-green.log, root.log, asan.log, car.log. Binaire local :
`build/b3-car/car.bin`. Les preuves sont synthétiques, aucune qualification
physique, CI distante, console/transport CYD ou écriture NVS réelle revendiquée.
Station/CYD non reconstruits : aucun composant partagé modifié.

Prêt pour relecture indépendante, pas VALIDATION_OK. Le PM gère la passation.
Aucun push, PR, flash ni modification Kanban.