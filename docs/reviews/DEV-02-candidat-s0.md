# DEV-02 / S0 — Candidat types et vecteurs pour revue indépendante

**Prêt pour revue de cette phase seulement ; NO-GO intégration/S1.**
Branche locale `dev/DEV-02-contrats-arbitrages`, base documentaire
`5859a63f738bff0bda7989784bc9957ddfda9185`, elle-même sur DEV-01 intégré
`001fc7bf4bd4a2c882d281ab4c40ed95c8b97930`. Le SHA assemblé exact est fourni
au handoff Kanban `t_4b7fc41d` → `t_97290c89` (Jean Vérif) après commit et
rejeu ; ne pas substituer la validation de baseline `3add9e8` à cette revue.

## Livrables et décisions candidates

- `components/contracts/include/contracts/{types,ports,validation,parameters}.hpp` :
  DTO wire/natifs, états, unités, défauts, entrées/événements, santé et état
  sécurité explicites, FFB (âges RX/IMU distincts, stop_requested), snapshot,
  requête/statut IMU ; ports abstraits calibration/stockage, ordinaire,
  console/lease, log, horloge/transport/writers/rendu, aucun backend permissif.
- `parameters.hpp` généré déterministement depuis `config/parameters.json`,
  vérifié au source **et après compilation** : 14 IDs avec types/unités/bornes/
  grilles/defaults/scopes/access/persistence, 15 constantes, 3 profils.
  Validation de domaine seulement ; contexte/qualification toujours séparés.
- [Record ordinaire V2](../../components/contracts/README.md) fixé pour DEV-14 :
  en-tête schema u16/len u16/revision u32, payload24 (profil actif, trois tuples
  complets et globaux 3/4/11/13/14), CRC2, total34. Pas de cap/calibration,
  plage ni état volatile. Fixture complète distincte ; stockage non implémenté.
- `tests/fixtures/contracts/v5.json` : **311 cas, 214+/97−** ; tous types radio/
  UART, requêtes/9 phases STATUS, QUERY hors service, phase0 et miroir, refus de
  versions v1–v4 sur les deux transports, sens/tailles/CRC/COBS/réserves/domaines.
  Attentes explicites établies offline par `make_contracts_v5.py` (struct LE et
  CRC stdlib), contrôlées par `wire_v5_reference.mjs` (algorithmes distincts).
  Aucun résultat de codec produit utilisé comme oracle. Le générateur ne lit
  pas v4. Ne jamais le lancer pour adapter les attendus à un codec défaillant.
- Fixtures v4 octet pour octet, SHA-256
  `be00714027c5a8f0a60514200474b06139b7aebf6a05ef07dfda3e1937de00dd` ;
  41/41 régressions + 16 mutations. Historique, jamais cible de production.
- `docs/contracts.md`, `protocol.md`, `dashboard.md`, `calibration.md` et
  `imu-calibration-cyd.md` : renvois historiques subordonnés à v5 ; exception
  QUERY 0/0 frais <300 ms, miroir de validité et absence de statut explicites.
- [Matrice IMUC](DEV-02-matrice-imuc.md) : 18 familles × R/N/I/H, critères
  intacts, sous-preuves PASS explicitement bornées et résiduels SKIP motivés.
  Aucun PASS global d'une famille, aucun HIL, aucun FAIL final observé.
- CI préflight étendue aux vecteurs v5, tables, ordinaire et baseline ; CTest
  étendu aux contrats. C'est du YAML livré, **pas une CI distante exécutée**.

## Reproduction hôte

Linux, GCC 14.2.0, CMake 3.31.6, Python 3.14.9, Node v26.12.1 observés.
Pas de package ajouté, pas de CLI imbriquée ; moteur Hermes `openai-codex`.
Depuis la racine d'un checkout au SHA soumis :

```sh
python3 tools/reference/verify_contracts_candidate.py
# Détail compilé (sorties utiles même en cas de CTest vert) :
python3 tests/native/check_contracts.py \
  build/native-dev02/contracts_test build/native-dev02/contracts_domain_probe
# Comparaison octet pour octet avec le blob intégré DEV-01 :
git show 001fc7bf4bd4a2c882d281ab4c40ed95c8b97930:tests/fixtures/contracts/v4.json \
  | cmp - tests/fixtures/contracts/v4.json
git diff --check 5859a63f738bff0bda7989784bc9957ddfda9185..HEAD
```

Le runner lance séparément préflight, wire4, wire5, courbes, politique v4,
cohérence, système v4, table `--check`, ordinaire et baseline, puis CMake/build/
CTest. **Tous exit 0**. Préflight appelle réellement les builders historiques
FFB/IMU/profils/calibration/système/diagnostics et compare leurs sorties aux
fixtures ; lancer seulement leurs fichiers exporteurs ne ferait pas ce test.
Rapport JSON complet généré dans `build/dev02-host-results.json` (non versionné,
transmis en pièce jointe au handoff). Il n'est jamais utilisé comme attente.

Résultats précis :
- natif C++17 `-Wall -Wextra -Werror -pedantic` : **4/4 CTest** ; 196 cas de
  **domaine STATUS**, tables compilées exactes et interfaces abstraites compilées ;
- référence v5 **311/311** ; `123456789` CRC 0x29b1 ; tailles 42/50/125 et COBS,
  y compris mutations sémantiques recalculées avec CRC correct ;
- référence v4 **41/41 + 16 mutations**, fixture intacte ;
- baseline numérique IMU **8/8 synthétiques** ;
- préflight registre/DAG **24 IDs, 49 liens** (inchangés), 89 cas paramètres ;
- politique v4 **86 cas / 238 assertions / 109 contrôles rampe** ; système v4
  **33 checks abstraits**, audit cohérence **27 cas / 71 assertions** ;
- ordinaire V2 : **34 octets**, CRC et contenu complet/domaines vérifiés.

## Limites et portes restantes

**Non implémenté/testé** : codecs de production wire/records (DEV-03/14),
calibration et machine V (DEV-10/11), session/ACK/déduplication/timers service
(DEV-12), sécurité/console/lease runtime (DEV-04), stores/commit A/B et marqueurs,
projection temporelle et rendu (DEV-15/16/17), schéma/writer log complet
(DEV-19), harnais intégré (DEV-20). Les ports sont les contrats demandés, pas
ces implémentations aval. DIRTY/SAVE_FAILED interdit ARM par spécification ;
référence v4 passée, **aucune machine de sûreté native revendiquée ici**.

Les 196 STATUS ne testent ni CRC/COBS ni corrélation ni refresh de timers ;
les 311 références wire ne prouvent pas ces machines. `record_flags=1` et une
révision ne suffisent jamais à confirmer SAVE ou permettre conduite.

**Builds firmware/CI distante SKIP** : `idf.py` absent, `IDF_PATH` absent ;
alternative tentée via Docker, échec réel :
`Cannot connect to the Docker daemon at unix:///var/run/docker.sock`.
Aucun contournement du build ni faux run vert. La portée de cette sous-carte
reste compilabilité hôte ; l'intégrateur doit obtenir les builds/CI sur le
candidat assemblé avant intégration/S1 selon le mandat parent.

**HIL SKIP** : aucun matériel touché, ni mesure, flash, ARM, actionneur ou essai.
DEV-08/G1, DEV-21/G2 et DEV-23/G4 restent portes humaines ; DEV-22/G3 indépendant.
Qualification de la baseline reste DEV-21. Nouvelle revue exigée si le diff ou
le SHA change ; aucun push avant `VALIDATION_OK`, aucune intégration ni S1 ici.
