# Codec wire DEV-03 — v5 strict

Implémentation C++17 de `contracts::WireCodec`, sans SDK, heap, horloge, transport,
NVS ni actionneur. `Codec` encode chaque champ little endian explicitement ;
les DTO ne sont jamais copiés comme des blocs mémoire. CRC16-CCITT-FALSE,
COBS borné, sept types radio et quatre types UART, dont IMU_CAL_REQ/STATUS et
SNAPSHOT 97 octets de payload / 125 décodés. Les paramètres et validateurs IMU
proviennent des contrats DEV-02 ; aucune seconde table de paramètres.

## Utilisation

- Inclure `wire/codec.hpp` et instancier `rc::wire::Codec`.
- `decode_radio(Bytes, Direction)` reçoit la trame radio entière.
- `decode_uart(Bytes, Direction)` reçoit **COBS sans le séparateur** final.
- `encode_uart` écrit COBS **avec** séparateur ; maximum 130 octets.
- Les helpers COBS sont limités à 128 décodés / 129 encodés sans séparateur.
- Les buffers doivent être des vues mémoire valides pendant l'appel ; les
  codecs rejettent les pointeurs nuls et longueurs incompatibles. `crc16` est
  une primitive sur une vue valide (vide autorisée), pas un parseur de pointeur.
- Résultat accepté : `error=None`, `value` présente. Rejet : `value` absente.
  Les encodeurs/décodeurs COBS ne modifient pas le buffer de destination en
  cas d'échec. Pas de clamp ni de normalisation silencieuse d'une donnée rejetée.
- `UartReceiver::feed(octet, direction)` collecte au plus 129 octets. Un résultat
  n'apparaît qu'au séparateur ; un séparateur vide est ignoré. Après overflow,
  tous les octets sont ignorés jusqu'au prochain zéro, qui retourne Length.
  `reset()` purge un fragment à la perte de lien/changement d'epoch. Une instance
  appartient à un seul lien et son appelant assure la sérialisation des appels.

Seule la version 5 est acceptée ; aucune option v4, négociation ou traduction.
Les fixtures v4 restent intactes et leur référence historique continue à passer.
Un COMMAND STOP/DISARM conserve sa priorité structurelle sur ARM/RUN contradictoires,
mais ne contourne pas intégrité, réserves, sens ou plages wire. Les politiques
applicatives d'édition et qualifications matérielles ne sont pas prouvables par
les seuls octets ; les domaines structurels suivent le gel DEV-02/B2.

## Responsabilité des consommateurs DEV-12 / DEV-17

Le codec contrôle format, sens, réserves, sentinelles, domaines et combinaisons
structurelles. **Un succès n'est ni une session acceptée, ni une permission de
sortie, ni un événement de santé.** Aucun appel n'a accès à un timer. Le transport
vérifie pair/chiffrement, tuple actif, séquence modulo, historique/âge/progression
ACK et corrélation des requêtes avant acceptation applicative. Le propriétaire
UART vérifie epochs, ordre, snapshot rendu et compteurs. Les types IMU ne doivent
jamais rafraîchir les délais de conduite/ACK, même si décodés avec succès. Les
machines temporelles, l'effacement à 300/500 ms et les sorties sûres restent aux
tickets propriétaires ; les tests du codec ne sont pas des preuves d'intégration.

## Tests

Depuis la racine :

```sh
cmake -S tests/native/wire -B build/wire
cmake --build build/wire -j2
ctest --test-dir build/wire -V
cmake -S tests/native/wire -B build/wire-sanitized -DCMAKE_BUILD_TYPE=Debug \
  '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer' \
  '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined'
cmake --build build/wire-sanitized -j2
ctest --test-dir build/wire-sanitized --output-on-failure
```

Le sous-répertoire est aussi utilisable par `add_subdirectory(wire)` depuis
`tests/native/CMakeLists.txt`. Ce raccordement est demandé à l'intégrateur :
le fichier partagé n'est pas modifié sans arbitrage (hotspot S1). Tant que ce
raccordement n'est pas intégré, le CTest natif global **n'exécute pas** ces tests.
Le composant IDF est découvert par `EXTRA_COMPONENT_DIRS` existant ; cela ne
prouve pas encore sa compilation sur les trois cibles.

Résultats et limites de l'exécution locale :
[preuves de tests](../../tests/native/wire/README.md).
