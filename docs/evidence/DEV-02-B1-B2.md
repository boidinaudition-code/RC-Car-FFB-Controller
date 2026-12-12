# DEV-02 — Corrections localisées B1/B2

Base revue : `d40a172de5f1de0ec50a898c9ee22d0471363083`.
Branche : `dev/DEV-02-b1-b2-review-fix`. Le SHA corrigé est le commit contenant
ce rapport (consultable avec `git log -1 -- docs/evidence/DEV-02-B1-B2.md`).
Demande : DEV-02 `t_4b7fc41d`, revue `DEV-02-revue-d40a172.md`.

## Périmètre

- B1 : `types.hpp`, `contracts_test.cpp`, §5.1 de `docs/contracts.md` : contexte
  page/édition propre, epoch d'entrée mémorisable, identité de demande ARM émise,
  tuple courant et confirmation corrélée avec métadonnées d'historique TX.
  Défauts invalides ; producteurs, fraîcheur et invalidations explicites.
- B2 : oracle Node hors produit, générateur et fixture v5 : plage/grille volant,
  champs inactifs à zéro, EDIT ID/candidat/grille pour les 14 IDs, grille du cap.
  Les choix qualifiés et permissions applicatives ne sont pas prouvés par le wire.
- Aucun codec/session réseau, machine DEV-04, cible externe ou essai matériel.
  Aucun changement de DAG, dépendance, layout wire ou fixture v4. Aucun Kanban/push.

## RED réellement exécuté avant correction

Après ajout des premiers témoins, avant ajout des DTO et corrections de domaine :

- `node tools/reference/wire_v5_reference.mjs` : exit 1, verdicts divergents,
  notamment `domain_wheel_bad_1`, `domain_view_id`, `domain_edit_unknown_15` et
  candidats hors grille ID13. Le runner a été rendu exhaustif pour lister les
  divergences, sans modifier la sémantique du vérificateur à ce stade.
- `g++ -std=c++17 -Wall -Wextra -Werror -pedantic -Icomponents/contracts/include
  -fsyntax-only tests/native/contracts_test.cpp` : exit 1 ; membres admission,
  session, arm_confirmation, input_epoch et arm_request absents.
- Sorties intégrales locales : `build/dev02-b1-b2-red.json`.

Contre-épreuve après finalisation des 105 nouveaux témoins : ancien vérificateur
chargé par `git show d40a172:tools/reference/wire_v5_reference.mjs`, seul son runner
remplacé en mémoire pour énumérer les verdicts divergents, exécuté via
`node --input-type=module`. Exit 1, 58 divergences ; les quatre mutations exactes
B2 sont présentes : `domain_wheel_bad_1`, `domain_view_id`,
`domain_edit_unknown_15`, `domain_edit_expo_36`.
Rapport local : `build/dev02-b2-red-final.json`.

## GREEN réellement exécuté

Commandes :

    python3 tools/reference/make_contracts_v5.py
    python3 tools/reference/verify_contracts_candidate.py --build-dir build/native-b1-b2 --report build/dev02-b1-b2-green.json
    git diff --check
    git show d40a172:tests/fixtures/contracts/v4.json | cmp - tests/fixtures/contracts/v4.json

Résultats :

- Runner complet : 13/13 processus exit 0 (préflight, wire v4/v5, courbes,
  politique v4, audit, système v4, tables, ordinaire V2, baseline IMU, CMake,
  build et CTest). CTest : 4/4 réussis.
- V5 : 416/416, dont 260 acceptés et 156 refusés. Ajout : 105 témoins,
  46 positifs et 59 négatifs. Tous les 311 cas antérieurs comparés par nom
  sont strictement identiques aux données de la base revue.
- Fixture générée comparée au résultat de `build()` chargé par `runpy` : identique.
- V4 : comparaison octet pour octet exit 0 ; SHA-256 imposé et vérifié par le runner :
  `be00714027c5a8f0a60514200474b06139b7aebf6a05ef07dfda3e1937de00dd`.
- `git diff --check` : exit 0.

Les rapports JSON locaux de build sont des artefacts ignorés, pas des fichiers à
committer. Le runner inscrit HEAD comme source_sha : s'il est lancé avant commit,
ce champ est la base et non une prétention de tester un arbre propre. Le rejeu
post-commit permet de l'ancrer au SHA corrigé.

## Limites / remise à la revue

Les tests B1 vérifient représentation et défauts, pas une décision de sûreté
exécutée : DEV-04 doit tester les gardes, priorités et sorties. B2 est une preuve
de domaines de référence, pas du futur codec produit ni de permissions UI.
Aucun build firmware ESP-IDF ni validation physique revendiqué ; aucun flash,
ARM, PWM, FFB ou réseau réel. Pas de gel des interfaces ni ouverture S1 déduits.

État : corrections prêtes pour nouvelle revue indépendante de Jean Vérif.
Pas de `VALIDATION_OK` revendiqué ; aucun push autorisé par cette preuve.
La demande explicite interdit tout changement Kanban : remise du SHA et des
preuves au chef de projet dans le compte rendu, sans commenter la carte.
