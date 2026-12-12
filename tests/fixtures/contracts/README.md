# Contract fixtures

**Cible candidate de production : v5 strict**, sans repli v1–v4. `v5.json`
contient 311 vecteurs synthétiques (214 acceptés / 97 refusés) pour radio et
UART : tailles, CRC, COBS, sens, réserves, versions, domaines STATUS et CAL_IMU.
Les verdicts sont des attentes explicites de conception, pas les réponses d'un
codec testé. Générateur offline `tools/reference/make_contracts_v5.py` (struct
LE + CRC stdlib), vérificateur indépendant `wire_v5_reference.mjs` (CRC bit à bit
+ décodage COBS par curseur). Aucun import du futur codec DEV-03 ; ne jamais
régénérer les attentes pendant son test. Les octets de nonce sont synthétiques.
La revue indépendante au SHA exact reste requise avant gel/S1.

`v4.json` reste **intact** : 41 régressions et 16 mutations via
`node tools/reference/wire_v4_reference.mjs`. SHA-256 :
`be00714027c5a8f0a60514200474b06139b7aebf6a05ef07dfda3e1937de00dd`.
Ce n'est pas une cible de production. `v3.json` est aussi historique.
`ordinary-v2.json` est un record station complet séparé (34 octets), sans
calibration/plafond/marqueur ni état de conduite ; ce n'est pas une trame wire.

Les fixtures ne testent ni tuple actif, corrélation/déduplication, timers de
conduite/service, projection périmée, stores A/B, sorties ou rendu. Ces niveaux
restent aux tickets propriétaires et à DEV-20. Aucun résultat physique.
