# Preuves DEV-03 — codec, hors matériel

## Correctif du replay COBS après c54b2a4

Les résultats ci-dessous décrivent l'implémentation initiale ; le raccordement
CTest et les builds ont depuis été exécutés sur `c54b2a4` (dossier Kanban).
Le correctif présent ne change que le banc natif : `cobs_missing_delimiter`
est transmis intégralement au vrai `UartReceiver::feed`, sans retirer d'octet.
Le probe exige zéro résultat avant `00`, un seul SNAPSHOT à son arrivée et un
réencodage identique au témoin `snapshot_absent`. Il vérifie ensuite 125 préfixes
tronqués, un COBS incomplet et un overflow avec suffixe ignoré : chaque rejet
reste sans valeur et est suivi d'une reprise sur le témoin exact.

Régression démontrée : l'assertion de conservation des octets échoue avec
l'ancien `framed_hex[:-2]` (CTest exit 8), puis passe avec le replay de flux.
CTest commun **6/6**, wire autonome ASan/UBSan **2/2** ; les 416 cas v5,
1 360 verdicts et 151 480 corruptions/troncatures restent verts. La fixture v4
reste intacte ; référence historique **41/41 (17/24), plus 16 mutations**.
La graine des adverses demeure `0xdeb03`.

Aucune preuve de timer produit n'est déduite des rejets du flux. Selon arbitrage
intégrateur, l'admission ARM/RUN sans ACK admissible et la santé radio restent
à DEV-12, les timers UART à DEV-17. Contrats, fixtures, codec et firmware
inchangés ; revue indépendante sur la carte aval `t_6ff6686b`, aucun push.
Les journaux et le SHA exact du candidat sont joints au handoff Kanban.

Base approuvée : `aa8a5062a339c44b4d70ce82e3140503073a9202` (DEV-02 intégré).
Branche : `dev/DEV-03-codec-radio-uart`. Moteur Hermes `openai-codex`, outils
natifs uniquement ; aucune CLI Codex/Claude imbriquée. Date de l'essai : 12/12/2026.

## Résultats réels sur l'hôte

GCC 14.2.0, CMake 3.31.6, Python 3.14.9. Compilation C++17 avec
`-Wall -Wextra -Werror -pedantic`. Pas de dépendance de test additionnelle.

- Premier lien du probe avant implémentation : **échec attendu**, fonctions
  Codec non définies (preuve de test préalable limitée à l'absence du codec,
  pas un RED sémantique).
- `cmake -S tests/native/wire -B build/wire`, build, puis CTest : **2/2**.
- Même suite en Debug avec AddressSanitizer + UndefinedBehaviorSanitizer : **2/2**,
  aucune erreur remontée.
- `check_fixtures.py` lit les attentes versionnées indépendantes **sans appeler
  de générateur** : **416 vecteurs v5**, 260 acceptés / 156 rejetés. Chaque
  positif est aussi testé dans les trois sens interdits. Les négatifs restent
  testés dans leur sens spécifié (un négatif « mauvais sens » pourrait être
  structurellement valide dans le bon sens). Réencodage exact des positifs.
- Les **41 vecteurs v4**, y compris les 17 historiques valides, sont tous
  rejetés dans les quatre sens par la production v5. Total avec v5 : **1360
  verdicts**. Empreinte v4 vérifiée SHA256
  `be00714027c5a8f0a60514200474b06139b7aebf6a05ef07dfda3e1937de00dd`.
- **151480 corruptions bit-à-bit / préfixes tronqués** des 260 positifs v5 sont
  rejetés ; entrée vide testée séparément en C++.
- C++ : CRC ASCII `123456789` = **0x29b1** ; COBS 516 motifs (129 longueurs,
  quatre motifs) avec tailles insuffisantes sans écriture partielle ; formes
  malformées, pointeurs nuls des codecs, réserves, versions 0..4 avec CRC valide,
  bits COMMAND réservés sur CRC valide, variant de payload erroné, wrap des
  séquences et horloge u32 ; champs signés / nonces / révisions / extension
  IMU vérifiés à des offsets connus indépendants du roundtrip.
- C++ : **20000 buffers pseudo-aléatoires** déterministes (graine 0xdeb03),
  chacun présenté aux deux décodeurs, plus 20000 mutations COMMAND avec CRC
  recalculé ; toute acceptation de COMMAND est réencodée octet pour octet.
- Récepteur UART : octet par octet, séparateur vide, overflow de 200 octets,
  rejet au séparateur, reprise sur deux trames complètes, reset d'un fragment.
- Suite native préexistante `cmake -S tests/native -B build/native`, build,
  `ctest --test-dir build/native --output-on-failure` : **4/4** (n'inclut pas
  encore le sous-répertoire wire).
- `node tools/reference/verify_preparation.mjs` : vert.
- `node tools/reference/wire_v5_reference.mjs` : **416/416** (260/156), référence
  hors produit ; le README des fixtures annonce encore l'ancien total 311.
- `node tools/reference/wire_v4_reference.mjs` : **41/41** (17/24) et 16
  mutations sémantiques ; référence historique, aucune compatibilité v4 produit.
- `ruff check tests/native/wire/check_fixtures.py` : vert.

## Limites / gates avant livraison finale

- **Raccordement CTest/CI global en attente d'arbitrage intégrateur** : une seule
  ligne terminale `add_subdirectory(wire)` proposée dans `tests/native/CMakeLists.txt`.
  Aucun fichier hors des deux domaines d'écriture du dispatch modifié.
- Trois builds ESP-IDF **non exécutés localement** : `idf.py` absent du PATH,
  IDF_PATH/IDF_TOOLS_PATH vides et `/opt/esp/idf/export.sh` absent. Docker CLI
  existe mais `docker info` échoue : daemon inaccessible. Le CMake composant
  est fourni ; la CI trois cibles reste requise sur le candidat intégré.
- Pas de run CI distant, push, PR ni fusion produits ici. Revue indépendante
  Jean Vérif et `VALIDATION_OK` exigés avant tout push. Ne pas libérer DEV-12/17
  sur la seule présence de ce dossier.
- Aucun test matériel, flash, radio réelle, délai de traitement mesuré ou
  actionnement. Pas de chiffrement, MAC, handshake actif, filtre de séquence,
  historique ACK, service IMU, timers de santé, NVS ou rendu implémentés ici.
  Les règles « ne rafraîchit pas les timers » se traduisent ici par un codec
  pur sans horloge ; leur intégration effective appartient à DEV-12/17/20.

## Fichiers

`components/wire/{CMakeLists.txt,codec.cpp,include/wire/codec.hpp,README.md}` ;
`tests/native/wire/{CMakeLists.txt,fixture_probe.cpp,adversarial_test.cpp,
check_fixtures.py,README.md}`. Contrats, fixtures et anciennes références inchangés.
