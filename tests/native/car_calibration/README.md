# Store voiture inerte — mandat t_e6d2c254

Périmètre PC seulement. Au commit d’import `31066f7e`, les deux fichiers
`firmware/car/main/car_calibration_store.hpp/.cpp` étaient identiques octet pour
octet à ceux de DEV-13 (`4996522bd809ab1bc526cb680a5bdef528d31cb2`, bundle
historique `DEV-13-assemblage.bundle`). Cet import ne modifiait ni le journal/codec
ni les contrats de la base `e91f8794ecb6a939166c3051ad5d276dd7c54f36`.
La capture du cache, les gardes, la provenance de la copie et le suivi par
ticket/génération sont des ajouts locaux postérieurs, pas du code de DEV-13.
Aucun enregistrement dans le CMake firmware, aucun consommateur actif.

Provenance des tests :

- `store_test.cpp` : test historique inchangé, chemin d'origine
  `tests/integration/car_services/store_test.cpp` au même SHA DEV-13.
- `probe.cpp` : sonde inchangée de l'archive
  `t_b0a39f71/DEV19-sonde-stockage-voiture.tar.gz`. Fichiers POSIX, `fsync`,
  compteurs I/O ; `run_probe.py` fournit un répertoire neuf par exécution.
- `proof_test.cpp` : complément synthétique utilisant le double mémoire
  existant `settings/memory_nvs.hpp`. Six erreurs injectées sur
  record write/commit/read puis marqueur write/commit/read, refus du même
  propriétaire pour Record/Invalidate des deux kinds, maintien de l'ancien
  handle Uncertain, baseline durable et ambiguïté A/B.

Commandes depuis la racine, avec des répertoires de build hors dépôt :

    cmake -S tests/native -B /chemin/prive/native-debug -DCMAKE_BUILD_TYPE=Debug
    cmake --build /chemin/prive/native-debug -j 4
    ctest --test-dir /chemin/prive/native-debug --output-on-failure
    ctest --test-dir /chemin/prive/native-debug -V -R '^car_calibration_'

Pour ASan/UBSan, configurer un second répertoire Debug en ajoutant :

    -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie"
    -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined -no-pie"

Les assertions restent actives (`-UNDEBUG`). La sonde POSIX exige un hôte
compatible ; ce n'est pas un backend firmware. `config_check` consulte un
cache et ne restitue pas le profil effectivement appliqué. Un autre
propriétaire peut relire des octets valides après un commit ambigu sans
acquitter l'ancien handle ni autoriser une reconstruction à chaud.
Le vrai CarBlobIo sans SDK retourne `open=false` et les deux kinds
Uncertain, jamais une absence physiquement attestée.

Les doubles mémoire et fichiers n'attestent ni atomicité NVS, ni coupure
physique, ni identité/montage calibrés. Le chemin ESP_PLATFORM/NVS, les
workers FreeRTOS, la concurrence complète, les consommateurs, le matériel
et la CI distante ne sont pas qualifiés ici. Aucune modification de garde,
aucun GO ; revue critique indépendante requise avant toute intégration.
