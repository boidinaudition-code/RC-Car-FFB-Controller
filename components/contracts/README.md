# DEV-02 — Contrats natifs C++17 (candidat S0)

Headers publics dans `include/contracts/` : `types.hpp`, `ports.hpp`,
`validation.hpp`, `parameters.hpp`. Aucun SDK, GPIO, thread, allocation imposée,
I/O ou constructeur qui active une sortie. Ils sont des DTO et des frontières,
**pas un codec ni une machine de sûreté**. Ne jamais sérialiser `sizeof(T)`.
Les durées/âges sont locaux ; `ImuSample` est SI interne, floats finis à vérifier
par son producteur. `valid_imu_*` ne contrôle que le domaine, jamais la session,
la corrélation ou une autorisation.

## Responsabilités et durée de vie

- DEV-03 implémente `WireCodec` avec encodage LE champ par champ et sortie
  absente après rejet. `RadioPayload`/`UartPayload` doivent correspondre au type
  d'en-tête. Les réserves existent uniquement dans le format, zéro à l'encodage.
- DEV-14 implémente `CalibrationCodec`, sélection A/B et stores S ; DEV-13
  adapte le stockage V. `CalibrationContext` sépare identité/attestation/preuve
  du seul CRC. Aucun record absent n'est remplacé par un défaut calibré.
- `request_commit` copie le blob **entier et immuable avant retour**, écrit hors
  boucle critique, puis publie résultat corrélé. `Verified` exige relecture et
  validation complètes ; `Failed` et `Uncertain` ne permettent pas ARM. `poll`
  et `config_check` ne font que lire un cache, sans attente NVS. Révision zéro
  possible au wrap ; absence représentée par `optional`, jamais zéro sentinelle.
- DEV-04 possède `ConsoleParser`, `BenchLease` et la fonction pure sécurité
  (état explicite `SafetyState`). STOP indépendant de la FIFO et du log.
  `prepare/confirm` n'actionnent rien ; tous les guards externes et délais
  doivent être revérifiés par la sécurité avant le writer. Le parseur seul
  n'autorise jamais. Aucun backend fictif « accepte tout » livré.
- DEV-19 possède le schéma JSONL et `LogSink` : appels non bloquants, copies
  avant retour, pertes comptées, <=1024 octets LF compris, inconnus `null`.
  DTO log sans token, paquet brut, texte utilisateur, nonce ni identité brute.
  `boot_pseudonym` et `session_id` ne sont pas les identifiants wire.
  `ImuLog` porte la corrélation locale de service, pas la transaction brute.
  Les types log sont des événements communs minimaux ; DEV-19 complète les
  métriques/versionne le schéma selon `docs/log-format.md`, pas un writer fourni.
- DEV-13/17/18 injectent `Clock`, `Transport`, stores et writers ; DEV-16
  consomme uniquement une copie de `UiModel`. `try_send` copie avant retour.
  `stop()` est prioritaire et purge ; aucun retour ne prouve l'arrêt physique.

## Record ordinaire V2 — représentation candidate figée pour DEV-14

Séparé des records calibration v1 (magic 0x4341/kind1–5 inchangés), du marqueur
FFB, de l'invalidation et du provisioning. Slots locaux `ordinary_v2_a/b`.
Aucun chemin de migration implicite depuis un format antérieur.

| Offset | Champ LE |
|---:|---|
| 0 | schema_version u16 = 2 |
| 2 | payload_len u16 = 24 |
| 4 | revision u32 modulo |
| 8 | profile_id u8 (0..2) |
| 9 | SOFT : gain, center, damping, lateral, yaw, road, six u8 |
| 15 | ROUTE : mêmes six u8 |
| 21 | TERRE : mêmes six u8 |
| 27 | accel_limit_pct u8 |
| 28 | brightness_pct u8 |
| 29 | ffb_preference u8 strict 0/1 |
| 30 | steering_expo_pct u8 |
| 31 | accel_progress_pct u8 |
| 32 | CRC16-CCITT-FALSE u16, couvre octets 0..31 |

Total 34 octets. Tous les domaines/grilles du registre sont exigés ; payload
complet obligatoire, réserves/extensions non admises. IDs10 et12 ne figurent
pas ici (kind1 et kind5), aucune autorisation volatile ARM/RUN/FFB ni mode.
Révision égale divergente ou delta 0x80000000 => ambigu, pas de gagnant.
Le CRC n'est ni attestation ni preuve de commit. A/B, write/commit/relecture,
conservation de l'ancien slot et blocage DIRTY/SAVE_FAILED restent normatifs.
Fixture complète `tests/fixtures/contracts/ordinary-v2.json` : distincte du
wire, attentes de représentation indépendantes du futur codec DEV-14.

## Vérification

```sh
python3 tools/reference/contracts_tables.py --check
cmake -S tests/native -B build/native
cmake --build build/native
ctest --test-dir build/native --output-on-failure
node tools/reference/wire_v5_reference.mjs
python3 tools/reference/ordinary_v2_reference.py
```

La compilation ne prouve aucun comportement de store, console, rendu ou writer.
Les 196 cas STATUS natifs ne sont pas une preuve de transport ni de timer.
Les vecteurs v5 sont indépendants du codec DEV-03 qui reste à développer.
Le registre conserve sa version historique 4 pour les règles de conduite ;
`kWireVersion=5` est la seule cible wire proposée, sans repli v1–v4.
