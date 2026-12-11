# Simulation système — spécification v1.0

Point 9, 11/12/2026. La simulation prépare DEV-19/20 et les intégrations DEV-13/18. Références normatives : contracts.md, safety-matrix.md, parameters.md, force-feedback.md, driving-profiles.md, calibration.md. Aucun changement de wire, de limites ou de DAG. Aucun résultat virtuel ne valide les portes humaines.

## Deux niveaux distincts

1. **Référence de préparation exécutable** : tools/reference/system_reference.mjs et tests/fixtures/system/v1.json. Modèle événementiel simplifié des sessions, de l'armement, des transports, de la sécurité et du rendu. Réutilise la référence mathématique FFB existante. Sert à éprouver des scénarios, pas à prouver la conformité des codecs/firmwares. Les paquets sont des objets typés, pas des octets radio réels ; les nonces sont des compteurs déterministes réservés au simulateur ; aucune clé, aucun accès matériel. Les seuils de santé, sorties et états sont logiques.
2. **Harnais natif cible (DEV-20)** : compiler les mêmes composants C++17 de production (codecs, sécurité, sessions, configuration, UI, FFB, mapping sorties) avec adaptateurs factices, et non une deuxième implémentation de la sécurité. Les firmwares et drivers IDF sont livrés par leurs tickets. Comparer les résultats aux oracles indépendants ; ne jamais utiliser la référence JS comme code embarqué. Aucun PC en exploitation.

## Architecture du harnais natif

Une horloge injectée monotone par nœud, un scheduler déterministe commun en µs/u64 (pas d'horloge murale, sleep, thread non déterministe). Chaque nœud lit son horloge locale u32 ms, avec offsets, wrap, dérive paramétrables ; aucune soustraction directe des horloges distantes. Ordre pour un même instant : échéances expirées, fautes physiques injectées / reset / STOP, réception, transitions et calcul, émission, rendu, assertions. Un STOP ne doit jamais attendre la prochaine émission périodique. Les événements simultanés sont atomiques côté entrées. Séparer timestamp acquisition, réception et traitement. Ne pas rafraîchir la santé au traitement d'une donnée trop âgée. Pas de temps réel requis.

| Adaptateur | Entrées et sorties |
|---|---|
| Clock/Entropy | ticks injectés, nonces déterministes uniques pour test seulement |
| Wheel/HID | rapports bruts fixtures DEV-06/08, axes/edges, epoch USB, santé transport distincte de l'activité ; sink FFB capture commande et arrêt, pas de moteur |
| IMU | samples bruts ou corrigés selon niveau de test explicite, FIFO, saturation, erreurs I2C, âge |
| Radio | datagrammes binaires v4, pair et validation simulés ; files bornées, latence, pertes, duplication, réordonnancement, corruption, rejeu, absence ACK |
| PWM/NC | sink consignes µs et validités, NC ouvert/coupé, reset/rail ; état physique inconnu si perte logique |
| UART/CYD | bytes COBS, fragmentation, CRC, overflow, rendu et statut progressant, boot/epoch, écran périmé ; framebuffer 320×240 optionnel |
| NVS | slots A/B, commit atomique, corruption, échec et coupure aux frontières ; aucune écriture de calibration réelle |
| Logs | sink borné, perte log autorisée mais jamais blocage d'arrêt |

Cibles de cadence : IMU 208 Hz (période rationnelle, pas 5 ms approximé), radio 50 Hz chaque sens, FFB 100 Hz, PWM 50 Hz, snapshot 20 Hz et status rendu 5 Hz. Cas jitter et charge, tâche gelée et backlog. En mode virtuel de base, latence radio illustrative 4 ms par sens, UART 2 ms, pas de simulation RF ou mécanique. Le sink PWM indique une **intention**, non une mesure. Pas de vitesse, adhérence ou couple physique déduit.

## Scénarios et niveaux de preuve

- Rejouer les 41 vecteurs de codecs, les 69 oracles historiques adaptés + oracles v4 sécurité, les oracles paramètres v4 paramètres, les 14 traces FFB et contrôles IMU, les 42 replays profils, les 38 oracles calibration et les nouveaux scénarios système. Ne pas compter deux fois une preuve.
- Scénario complet : boot désarmé, handshake, neutralité, START maintenu, ARM one-shot, confirmation et RUN, axes et IMU synthétiques, SELECT/STOP et reprise uniquement sur geste neuf.
- Fautes : perte sens commande, télémétrie, STOP perdu, ACK figé, corruption, duplication, ancien tuple, ARM perdu, confirmation perdue, reboot S/V/C, NC, USB, IMU, rendu CYD bloqué, NVS invalide, saturation file, wrap et simultanéité. Tester limites t-1/t/t+1 sur horloge injectée.
- Tests de stress : graines publiées, distributions de délai/perte/burst explicites, aucun accès réseau ; conservation des traces d'échec. Pas d'affirmation statistique de fiabilité réelle.

## Oracles et rapport

Pour chaque scénario : ID, config figée, seed, événements ordonnés et résultats attendus, preuve de l'exécution, SHA code/fixtures, statut PASS/FAIL/SKIP et raison ; SKIP n'est pas PASS. Invariants à chaque tick et à chaque écriture sortie : RUN uniquement après ARM neuf confirmé, pas de traction sans commande fraîche et interverrouillages sains ; FFB <= floor(cap*gain/100), zéro sur arrêt/défaut, aucun réarmement implicite, état distant inconnu après perte de fraîcheur, aucun timer actualisé par message rejeté. Vérifier également l'absence de commande active durant BOOT/DISARMED/FAILSAFE/ARM_PENDING et service passif. Sur véhicule, délai depuis dernière commande valide jusqu'à décision sûre <=120 ms, cible PWM réelle <=140 ms à mesurer sur banc. Le simulateur n'établit pas l'arrêt électrique ni mécanique. Les faults simultanés doivent conserver tous bits dans implémentation native.

Traces JSONL cibles ([log-format.md](log-format.md), DEV-19 relit et implémente) : schema, run_id, seed, t_sim_us (seulement banc), node, local_ms, event, session_id pseudonymisé, seq/ack, validity, state, reason/fault_mask, outputs, ffb components, queue_depth, drop_reason. Valeurs absentes null, jamais clé ni donnée privée ; pas de mélange entre provenance synthetic/replay/hil. Mesures virtuelles clairement préfixées simulated. Pour RTT utiliser temps local d'écho ; quantiles nearest-rank et dénominateur indiqué. Ne pas confondre délai virtuel avec latence capteur->FFB mesurée. Les captures HIL restent séparées.

## Livraison et CI

DEV-19 : format traces, outil replay natif, sorties structurées. DEV-20 : tests/system, CTest, adaptateurs déterministes, scripts de reproduction, exécution CI native et synthèse des preuves. Pas d'installation de dépendance réseau au runtime ; Node facultatif pour référence préparatoire. CI cible : échec sur invariant, scénario non exécuté obligatoire ou différence non justifiée ; pas de seuil de couverture inventé. Artifacts d'échec et seed conservés. Les builds IDF restent distincts. Revue indépendante DEV-22 et portes DEV-08/21/23 inchangées.

Les résultats de la référence préparatoire sont décrits dans tests/fixtures/system/v1.json ; les limitations exactes sont documentées avec l'outil. Les cas non couverts par cette référence restent obligatoires pour le harnais natif.

## Résultats de la référence préparatoire exécutée

25 scénarios, 92 725 ticks simulés de 1 ms (durées cumulées, pas temps réel), 56 assertions ciblées réussies, 123 datagrammes supprimés par injection, 134 messages rejetés, aucun invariant instrumenté violé. Ce sont des comptages du modèle, pas des statistiques de fiabilité. Entrées nominales : START à 800 ms, ARM à 1800 ms, 4 ms de délai radio dans chaque sens, première RUN acceptée par V à 1844 ms ; défauts à 2400 ms sauf cas spécifiés.

| Injection | Décision sûre simulée côté V |
|---|---|
| SELECT, USB detach, CYD reset | 2404 ms (4 ms après injection) |
| STOP GT perdu, perte commandes, corruption commandes, reboot S | 2504 ms (120 ms depuis dernière commande valide à 2384) |
| Perte télémétrie | 2538 ms |
| ACK figé | 2558 ms |
| NC ouvert, IMU invalide, reset V, défaut config | 2400 ms |
| Rendu CYD gelé | 3206 ms (surveillance du dernier rendu sain) |
| Coupure logique V | autorisation RUN retirée à 2400 ; sortie physique non démontrable |

ARM perdu, retour ARMED perdu, START tenu au reset : aucune RUN acceptée. Reconnexion avec START maintenu : aucun nouvel ARM. Après SELECT, nouveau geste explicite : deuxième ARM et nouvelle RUN. Appui et relâchement des deux palettes : RUN conservée sans nouvel ARM. Carré OFF : RUN conservée si reste sain, FFB nul. Frein prioritaire : accélération nulle. Gain réduit : plafond entier respecté. Cas jitter/pertes : seed 12345, pertes pseudo-aléatoires indépendantes 3 % sur COMMAND/TELEMETRY, jitter additionnel entier 0..11 ms, une trace de référence seulement.

### Reproduction

```sh
node --input-type=module -e 'import fs from "node:fs"; import {buildSystem} from "./tools/reference/system_reference.mjs"; const p=JSON.parse(fs.readFileSync("tests/fixtures/system/reference-config-v1.json","utf8")); console.log(JSON.stringify(buildSystem(p)))' > /tmp/system-v1.json
```

[Configuration figée](../tests/fixtures/system/reference-config-v1.json), [résultats et scripts de scénario](../tests/fixtures/system/v1.json), [source](../tools/reference/system_reference.mjs). Les traces échantillonnent les états à 20 ms et aux instants de sondage, les événements sont horodatés à 1 ms et les invariants instrumentés à chaque tick. Les temps de neutralisation désignent le retrait logique RUN, pas des PWM mesurés. FFB réutilise la fonction de référence du point 6 et les seeds SOFT du point 7 ; les données IMU synthétiques sont générées au moment de la télémétrie côté V et transportées jusqu'à S, pas une simulation d'IMU 208 Hz ni des forces réelles.

**Limites de la référence :** sessions et ACK simplifiés, nonces de test, séquences sans wrap, horloge commune (pas dérive ni offset), télémétrie synthétique, santé HID/IMU injectée, pas de codec binaire/chiffrement, UI réduite au rendu/status sans UART COBS/epoch complet, pas de stockage NVS, pas de framebuffer, pas de file bornée ni saturation mémoire, pas d'énumération des fautes simultanées, pas de dynamique mécanique. Le modèle ne couvre pas exhaustivement les règles des contrats (notamment récupération et validation de chaque ACK) et ne doit pas servir de référence normative de sécurité. Les invariants instrumentés ne constituent pas une preuve formelle. DEV-20 doit implémenter les adaptateurs natifs et exécuter les oracles complets, y compris les frontières d'horloge, NVS/calibration, CRC, rendu et défauts multiples non testés ici. Aucun test firmware ni HIL effectué.

## Complément v4
Les 25 scénarios/56 assertions système v1 restent un socle historique de référence (config v3 figée), pas simulation de la nouvelle politique. DEV-20 doit ajouter et exécuter les oracles v4 (tests/fixtures/v4/behavior-v1.json) avec composants de production : transition, courbes, gain et profil qualifiés, préférence/marker/coupure/autosave, PS et indication, défaut combiné/retour CYD. Le modèle abstrait ne valide pas les mécanismes physiques. Référence mathématique v4 et transitions/permissions séparées dans tools/reference ; aucune affirmation de couverture complète de firmware.

Le correctif audit ajoute [un banc abstrait v4](../tools/reference/system_v4_reference.mjs) : ACK/fraîcheur/tuple, délais inclusifs, priorité expiration, retour CYD et autorisation FFB après arrêt/coupure. Exécuter également audit_consistency.mjs. Ces modèles ne remplacent ni les 69 oracles natifs de base ni le harnais de production DEV-20.
