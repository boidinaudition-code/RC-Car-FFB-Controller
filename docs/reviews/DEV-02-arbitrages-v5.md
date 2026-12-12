# DEV-02 — audit préalable et arbitrages v5

**Lecture historique :** les verdicts « spécification » ci-dessous décrivent la complétude documentaire à la date de l'audit, pas des essais IMUC. Pour le suivi du candidat, utiliser les [interfaces S0](DEV-02-interfaces-s0.md) et la [matrice des preuves par niveau](DEV-02-matrice-imuc.md).

**NO-GO gel / S1.** Base intégrée vérifiée : `001fc7bf4bd4a2c882d281ab4c40ed95c8b97930` (DEV-01). Branche locale `dev/DEV-02-contrats-arbitrages`. Ce dossier ne gèle aucun contrat et n'autorise aucun actionneur. Les prérequis historiques DEV-01 et préflight sont résolus ; ne pas les invoquer comme blocage courant. Aucun besoin de Claude Code ni CLI Codex : mandat `openai-codex` natif respecté.

## Résultats effectivement exécutés

- `node tools/reference/verify_preparation.mjs` : exit 0 ; 24 IDs, 49 liens, aucune différence roadmap/manifeste. Références de conception seulement.
- `qcm_curves_reference.mjs`, `v4_policy_reference.mjs`, `wire_v4_reference.mjs`, `audit_consistency.mjs`, `system_v4_reference.mjs` : exit 0, exécutés séparément. Wire : 41/41, 17 positifs/24 négatifs et 16 mutations sémantiques. Les références abstraites ne prouvent pas les composants de production.
- Seconde vérification Python standard : `binascii.crc_hqx(b'123456789', 0xffff)=0x29b1` ; CRC, longueurs et décodage COBS des 17 vecteurs positifs vérifiés indépendamment. Les cas négatifs sont inventoriés, pas tous validés sémantiquement par ce second vérificateur.
- `cmake -S tests/native -B build/native`, `cmake --build build/native`, `ctest --test-dir build/native --output-on-failure` : exit 0. **Le seul test existant est board_profile**, pas contracts, wire ou IMUC.
- Calcul indépendant des tailles scalaires LE : radio header 32, requête IMU 8+34=42, statut IMU 16+34=50 ; UART header 26, SNAPSHOT 81+16+28=125. Vérifie les tailles proposées, pas la validité croisée des champs.
- Aucun build firmware relancé, aucune modification firmware ; aucun essai physique, aucun gel QA ou VALIDATION_OK. Les trois builds du handoff DEV-01 ne valent pas compilation de futurs types DEV-02.

Outils locaux : Node v26.12.1, CMake 3.31.6, g++ 14.2.0. Ce n'est pas une reproduction du conteneur CI épinglé. `gh` absent ; Git SSH et fetch fonctionnent. Ce défaut d'outil n'est pas un blocage de conception.

## Points techniques à résoudre dans DEV-02 avant fixtures définitives

Source : `docs/imu-calibration-cyd.md` au SHA de base, lignes 26, 30, 32, 38, 40 et 42 ; relecture documentaire indépendante concordante, sans validation d'implémentation.

### A — validité UART / record durable (ligne 42)

`imu_cal_valid` est borné 0/1 mais son objet n'est pas défini. Il peut désigner fraîcheur de statut ou validité durable, déjà portée par `record_flags.bit0`. Deux codecs stricts peuvent diverger sur `(valid=0, flags=1)`.

**Proposition technique DEV-02, non normative :** en présence d'un statut frais, `imu_cal_valid == bool(record_flags & 1)` ; aucune réussite transactionnelle déduite de ce bit. Définir séparément le cas « inconnu » : phase 0/champs zéro signifie absence de statut, et non record durable invalide. Phase RECORD_STATUS avec flags 0 doit avoir une sémantique explicite (config check effectué et record invalide, ou résultat encore inconnu). Interdire les flags simultanés 1 et 2 comme déjà prévu. Ne pas ajouter de bit de conduite.

### B — QUERY sans service / hors assistant (lignes 32, 38, 42)

QUERY en nouvelle session doit afficher validité/révision sans entrer en service. La règle « tous les champs ajoutés zéro hors assistant » efface littéralement ces informations. La consultation est pourtant prévue avec step/total=0/0.

**Proposition technique DEV-02, non normative :** autoriser l'extension dans la sous-page CAL_IMU pour assistant actif **ou consultation QUERY fraîche**. Consultation : RECORD_STATUS, step/total=0/0, progress/faces=0, aucune autorisation de service ; après péremption/sortie, champs zéro et affichage inconnu. Fixer la durée de fraîcheur de cette réponse ponctuelle explicitement, plutôt que réutiliser tacitement un timer de transaction active. Une révision consultée ne prouve jamais le commit de la transaction perdue.

### C — table des combinaisons STATUS / cycle terminal (lignes 26, 38, 40)

Les domaines numériques sont définis mais pas toutes les combinaisons autorisées. Exemple : COMMITTED à step=2, faces=0, flags=0 respecte les domaines numériques sans satisfaire le succès durable spécifié. Il manque la table étape/phase/reason/progress/faces, l'association au request_id et la disponibilité du résultat terminal pour QUERY/duplicate/EXIT.

**Proposition technique DEV-02, non normative :** publier une table exhaustive action/état → statut, distinguer validation de codec et validation de transaction, préciser ordre des bits de faces, réponses terminales conservées dans le seul tuple actif et effacées à sa rupture ; aucun QUERY, doublon ou paquet tardif ne peut ouvrir service, recapturer ou recommitter. Tests CRC valides sur chaque combinaison interdite. Ne pas confondre séquence commune par sens et ACK de conduite : le service ne rafraîchit aucun timer COMMAND/TELEMETRY ni historique ACK.

## Arbitrage critique requis — critères d'acquisition (ligne 30)

Le document demande explicitement de figer avec DEV-10/02, puis qualifier DEV-21 : stabilité intra-fenêtre, séparation de la direction attendue, amplitude/durée du lacet positif et tolérance transverse. Aucun seuil numérique ou algorithme complet n'est fourni. Le contrôle gyro résiduel indépendant `<1°/s` n'a pas de fenêtre d'échantillons indépendante définie. Les seules bornes déjà acquises (3 s, 208 Hz nominal, gyro brut <=5°/s, g±0,5, résidus transversaux <=0,5) ne suffisent pas à décider ces cas.

**Ne pas inventer des seuils critiques ou prétendre qu'ils sont qualifiés.** AGENTS.md §2 exige arbitrage intégrateur et revue sécurité, accord propriétaire pour changement de limite critique. DEV-10 est aval de DEV-02 : ne pas ajouter de dépendance circulaire ni dispatch anticipé.

Demande au chef de projet/intégrateur, sur cette carte existante :

1. Fournir/faire approuver une baseline de conception numérique (métrique, unités, fenêtres distinctes, comparaisons inclusives et bornes) pour ces critères ; qualification physique toujours DEV-21.
2. **Ou** confirmer explicitement que le gel S0 porte sur les formats/interfaces seulement, avec une politique d'acquisition obligatoire non qualifiée, assistant inexécutable par défaut jusqu'à baseline relue DEV-10/02. Cette option ne doit pas être assimilée à la livraison fonctionnelle de la calibration ni à un PASS d'IMUC-04/07.

Les propositions A/B/C sont des arbitrages techniques appartenant à DEV-02 ; il ne s'agit pas de demander au propriétaire de choisir chaque détail de codec. Leur mise en forme normative, types et vecteurs dépendront du périmètre de gel confirmé ci-dessus et seront soumis ensemble à Jean Vérif au SHA exact.

## Interfaces et responsabilités relues

Inchangées : DEV-03 codec wire ; DEV-04 autorité sécurité, console/permissions/lease ; DEV-09 modèle FFB avec âges RX/IMU et stop_requested ; DEV-10 acquisition et repère ; DEV-11 transaction IMU V sans accès NVS bloquant ni décision motrice concurrente ; DEV-12 transport et séparation ACK ; DEV-14 codec commun calibration/records, stockage station ; DEV-13 adaptateur NVS V et composition des services ; DEV-15 intentions UI ; DEV-16/17 rendu/santé ; DEV-18 composition station ; DEV-19 schéma logs ; DEV-20/22 QA. Aucun nouveau ticket ni lien. Les trois liens approuvés restent DEV-04→08, DEV-14→13 et DEV-04→17.

Points à conserver lors de la reprise : STOP→FAILSAFE distinct de SELECT/DISARM ; ARM confirmé avant RUN ; préférence FFB persistée distincte de l'autorisation volatile et marqueur durable ; blocage ARM pour DIRTY/SAVE_FAILED non résolus ; aucune écriture armée ; trois pages armées cohérentes. Calibration kind4 v1 intacte, biais en repère brut soustraits avant transformation det+1 ; aucune adaptation silencieuse du montage. Console locale et JSONL distincts du wire, journaux sans secrets. Masques FAILSAFE réels durant réparation passive, traction/servo/FFB inhibés et aucun lease de banc distant.

## Matrice IMUC par niveau

PASS documentaire = exigence présente et lisible, **pas** oracle exécuté. FAIL documentaire = détail nécessaire encore incomplet (A/B/C ou critères critiques). SKIP = aucun test du composant concerné ; aucune preuve matérielle fournie.

| Famille | Documentaire | Natif v5 | Intégration v5 | HIL |
|---|---|---|---|---|
| IMUC-01 refus états/interlocks | PASS | SKIP | SKIP | SKIP |
| IMUC-02 réparation sans masquer FAILSAFE | PASS | SKIP | SKIP | SKIP |
| IMUC-03 isolation/Enter frais | PASS | SKIP | SKIP | SKIP |
| IMUC-04 six faces/gyro/lacet | FAIL | SKIP | SKIP | SKIP |
| IMUC-05 refus capture/retry | FAIL | SKIP | SKIP | SKIP |
| IMUC-06 permutation/ambiguïté montage | FAIL | SKIP | SKIP | SKIP |
| IMUC-07 biais/gravité/lacet invalides | FAIL | SKIP | SKIP | SKIP |
| IMUC-08 Enter tenu/double/hors étape | PASS | SKIP | SKIP | SKIP |
| IMUC-09 duplicate/replay/tuple/request | FAIL | SKIP | SKIP | SKIP |
| IMUC-10 STOP/SELECT/NC, sorties inhibées | PASS | SKIP | SKIP | SKIP |
| IMUC-11 pertes/timers inclusifs | PASS | SKIP | SKIP | SKIP |
| IMUC-12 coupure/commit incertain | PASS | SKIP | SKIP | SKIP |
| IMUC-13 CRC/identité/montage déplacé | PASS | SKIP | SKIP | SKIP |
| IMUC-14 succès/sortie/session neuve | FAIL | SKIP | SKIP | SKIP |
| IMUC-15 wire/flags/validités/timers | FAIL | SKIP | SKIP | SKIP |
| IMUC-16 rendu/progression/péremption | FAIL | SKIP | SKIP | SKIP |
| IMUC-17 watchdog/NVS lente/sécurité | PASS | SKIP | SKIP | SKIP |
| IMUC-18 essais physiques | PASS | SKIP | SKIP | SKIP |

Le calcul des tailles v5 ne vaut qu'une sous-preuve structurelle d'IMUC-15 ; pas de vecteurs v5 ni codec produit. Types communs C++17 et interfaces définitives **non livrés**. Après arbitrage, implémenter ces livrables, ajouter fixtures indépendantes v5 sans toucher les octets v4, éprouver tests natifs et trois builds consommateurs puis demander revue independent_critical. Aucun push avant VALIDATION_OK frais. Aucun aval S1 sur ce dossier préparatoire.
