# Diagnostic et maintenance — v1.0

**Évolution propriétaire du 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md) requis pour la prochaine cible. Les interdictions IMU distante ci-dessous décrivent le socle v4 historique uniquement ; l'extension v5 reste à geler par DEV-02 avant S1. Les autres opérations véhicule restent exclusivement locales, aucune commande d'actionneur distante.


Point 10, 11/12/2026. Spécification de conception, aucun firmware ni matériel testé. Références : [contrats v4](contracts.md), [sécurité](safety-matrix.md), [calibration](calibration.md), [profil matériel](../hardware/BOARD_PROFILE.md), [journaux](log-format.md). Les trois firmwares démarrent sans autorisation active. Aucune commande de maintenance à distance via ESP-NOW, UART inter-cartes, CYD ou Wi-Fi. Le PC n'est utilisé que sur banc, pas en conduite.

## 1. Accès local et séparation des modes

Station et voiture : pont USB-UART local UART0, pas USB natif GPIO19/20 du S3 station (réservé HID). CYD : port de programmation/diagnostic de sa révision réelle, distinct du lien UART GPIO22/27 proposé ; vérifier brochage, alimentation et conflits avant connexion. Aucun nouveau GPIO ni changement de cible. Accu véhicule débranché pendant programmation USB, ne jamais joindre deux sources 5 V sans protection validée ; pour les mesures alimentées par accu utiliser interface série 3,3 V et masse conforme, VCC non relié, isolation/anti-retour validés. Si doute, suspendre. Les sorties de puissance restent isolées pour les essais de banc.

- EXPLOITATION : télémétrie de diagnostic passive, status/version/health lisent un cache immuable et borné. Aucun changement de config, test actif ou capture volumineuse en ARMED/ARM_PENDING. STOP local prioritaire toujours autorisé.
- SERVICE_PASSIVE : entrée explicite opérateur après isolation physique (station : voiture hors tension ou traction isolée ; voiture : moteur traction physiquement déconnecté ; CYD : système désarmé et aucune autorisation de conduite). L'attestation opérateur n'est pas une mesure électrique. Interdire ARM/RUN avant entrée et pendant service ; station FFB OFF, véhicule SAFE/inhibition, aucun reset automatique de faute. Une réparation initiale CONFIG_INVALID est possible selon calibration.md sans masquer FAILSAFE. Autres défauts non réparables bloquent. Aucun mode persistant après reboot. Sortie de service = FFB OFF, aucun RUN, session renouvelée, rétablissement des interverrouillages et nouveau START.
- BENCH_PREPARED/CONFIRMED/ACTIVE : sous-états volatils du service local qualifié, jamais états ARMED de conduite. Autorisation dédiée du module sécurité, writer unique par actionneur, pas de sortie brute depuis le parseur. Un seul actionneur, enveloppe et conditions approuvées, pas de traction active. Par défaut désactivé tant que DEV-08/21 n'ont pas qualifié méthode, arrêt et maintien. Qualification préalable des signaux par documentation, capture d'origine et mesure sur sortie isolée de l'actionneur ; aucun essai de force/servo/ESC connecté avant preuve de limites. Ne pas inventer une enveloppe initiale.

## 2. Console locale normative (proposition à relire DEV-02)

115200 8N1 ASCII, commande une ligne, LF ou CRLF, 128 octets maximum avant LF (CR inclus), tokens séparés par un seul espace, sans guillemets, shell, expansion, caractères de contrôle, argument supplémentaire, chemin ou accès mémoire arbitraire. Ligne ordinaire : req_id décimal 1..4294967295, espace, verbe et arguments exacts. Pas de zéros initiaux. Parseur incrémental, overflow ou caractères invalides -> rejeter jusqu'à LF, jamais interpréter un préfixe. Timeout de ligne partielle >=250 ms -> jeter jusqu'à LF. Le prochain message complet est accepté indépendamment. STOP seul (majuscules exactes, LF/CRLF) est reconnu sur ligne complète même si file de commandes saturée ; traitement dans chemin prioritaire distinct, pas d'attente de log/réponse. Une ligne STOP perdue ou UART bloqué ne garantit pas arrêt : NC/coupures physiques et lease restent indispensables.

Réponses JSONL bornées, distinctes par kind response/log ; req_id pour corrélation, status OK/ERR/BUSY, code stable et data object ou null. OK signifie action logicielle acceptée, pas preuve physique. Pour STOP req_id=null, réponse facultative si congestion. Codes console : OK, BAD_SYNTAX, BAD_LENGTH, BAD_ARG, UNKNOWN_CMD, WRONG_NODE, WRONG_STATE, NOT_ISOLATED, NOT_QUALIFIED, NOT_HEALTHY, BUSY, BAD_TOKEN, BAD_SEQ, EXPIRED, UNSUPPORTED, IO_ERROR, SAVE_FAILED. Pas de texte d'entrée brut reflété dans log d'erreur, pas de secrets. Aucune commande shell, accès arbitraire I2C/GPIO/NVS, flash, écriture clé, changement timeout ou armement. Le firmware peut offrir une procédure locale de provisioning séparée et revue DEV-12, jamais dump de clé. Calibration réelle reste procédure dédiée, pas de commandes set_pwm ou set_gain génériques.

| Commande après req_id | Nœud | Mode | Effet attendu |
|---|---|---|---|
| help | tous | tous | liste des commandes supportées |
| version | tous | tous | build, target, révision, reset cause, schéma et protocoles |
| status | tous | tous | état local/distant valide, défauts, raison, mode, autorisations, âges |
| health | tous | tous | compteurs santé, files, heap/stack, temps de boucle, drops |
| service enter isolated | tous | sûr | requête service passif avec attestation locale, interverrouillages vérifiés |
| service exit | tous | service | annuler essais, sortie sûre, nouveau geste nécessaire |
| capture <usb/imu/radio/ui/pwm> <seconds> | propriétaire du périphérique | passif | capture bornée 1..10 s, arrêtable, pas d'actionneur |
| config check | S/V | passif | CRC, versions, slots, marqueurs et identité, sans modifier |
| usb describe | S | passif | VID/PID, descripteurs et capacités vérifiées, aucun force report |
| usb axes | S | passif | axes bruts et normalisés si valides, boutons logiques et epoch |
| ffb status | S | tous | consigne, autorisation, transport, saturation, état arrêt demandé |
| imu status | V | tous | identité, cadence, âge, erreurs, repère, calibration |
| pwm status | V | tous | consignes, validité, cap et état NC ; jamais mesure électrique supposée |
| radio status | S/V | tous | session pseudonymisée, compteurs, RTT et âges locaux |
| ui status | S/C | tous | état UART, epoch, séquences, âge rendu, driver |
| ui pattern <red/green/blue/white/black/grid> | C | passif | mire locale, invalide disponibilité UI intégrée, aucun ARM |
| bench prepare <ffb/servo/esc> <preset> | S/V | passif | propose test qualifié, aucun mouvement |
| bench confirm <token> | S/V | préparé | confirme proposition locale, aucun mouvement |
| bench hold <token> <seq> | S/V | confirmé/actif | maintien temporaire local ; seul module sécurité décide |
| bench cancel | S/V | tous | annule le lease et demande sortie sûre, même sans token |

Capture usb S, imu V, radio S/V, ui S/C, pwm V. S=station, V=voiture, C=CYD. Presets FFB positive/negative/zero ; servo center/left/right ; ESC neutral/forward_signal (moteur physiquement déconnecté). Les presets pointent vers valeurs de banc **déjà approuvées** et plus restrictives que les plafonds normaux ; aucune amplitude reçue sur la console. FFB <=50 millièmes et cap/gain qualifiés, pas d'autocenter caché. Servo bornes d'essai à marge mécanique ; ESC forward_signal uniquement signal qualifié, <=cap local et 20 %, frein/reverse jamais via console. Aucune qualification auto. Si preset absent, NOT_QUALIFIED. Pas de test actionneur CYD.

### Lease et STOP

La réponse directe de bench prepare remet le token uniquement à la console locale ; elle est exclue des captures et du journal persistant, les exports masquent le champ token. Token opaque non nul 128 bits aléatoires (32 hex minuscules), neuf par préparation, non réutilisé après annulation, non persisté, non loggé ; ce n'est pas un secret d'authentification réseau, aucun réseau exposé. Préparation expire à 10 s, confirmation explicite locale et unique ; premier hold avant 250 ms après confirmation. Seq décimal u32, commence à 1, strictement +1, aucun wrap dans un lease. Hold doit provenir d'un maintien opérateur qualifié, pas script autonome de renouvellement ; Station et véhicule : interface locale de maintien de banc qualifiée, distincte de la conduite, opérateur présent ; aucune palette G29 imposée ; si impossible de garantir relâchement/arrêt, rester passif. Intervalle cible <=100 ms ; expiry >=250 ms depuis dernier hold valide, durée totale >=5000 ms depuis premier hold -> annuler. Évaluer délais avant réception au même instant ; token faux, doublon ou seq sautée -> annuler test confirmé/actif, aucune réactivation. Préparation et confirmation ne produisent aucune sortie. Après fin, relâchement observé et nouvelle confirmation obligatoire. Un token n'est pas un contournement de NC, défaut, isolation ou autorisation propriétaire.

GT/SELECT/STOP, NC, défaut nouveau, perte de santé, déconnexion locale détectée, watchdog, changement de mode, dépassement bornes -> annuler immédiatement, vider commandes actives et sortie sûre. Si USB-UART ne détecte pas un câble retiré, expiration lease protège logique, pas preuve électrique. Aucun message malformé ne renouvelle lease ; une demande contradictoire pendant test est rejetée BUSY ou annule, jamais ne change de preset à chaud. FFB zéro/arrêt effets ; servo/ESC neutre qualifié ou inhibition si inconnu. Ne jamais prétendre qu'un STOP a arrêté un moteur ou supprimé un couple réel sans mesure. Les limites de calibration.md et safety-matrix.md prévalent.

## 3. Fiches de diagnostic par équipement

### Station S3 et G29 (DEV-05/06/07/08/18)

1. Sans volant : identifier ports USB, version/target/flash/PSRAM, reset cause et heap interne. Contrôler 5 V/VBUS, rôle OTG, protection courant et anti-retour avant connexion ; aucun Y passif. Si port absent ou VBUS non qualifié, arrêter.
2. G29 avec alimentation originale selon procédure validée, mains hors trajectoire auto-calibration. usb describe : identité, descripteur brut, mode natif, endpoints, taille/ID rapports. usb axes/capture usb : centre/butées/pédales, chaque bouton (GT, SELECT, START, palette, molette), timestamp, epoch, rapports distincts. Aucune force. Ne pas déclarer panne à partir de la seule absence de mouvement.
3. Vérifier calibration et santé transport, logs FFB (signe, consigne, plafond, saturation, erreurs HID). Si erreur : distinguer énumération, mode natif, parseur, calibration, sortie HID et bloc 24 V. FFB actif seulement lease qualifié G1, voiture hors tension, coupure 24 V accessible ; tester zéro/arrêt réel et disparition USB. Ne pas poursuivre si oscillation ou arrêt non prouvé.

### Voiture S3 (DEV-10/11/12/13/21)

1. Moteur déconnecté, vérifier MP1584EN à vide puis sous charge, 5 V réel 4,75–5,25 V sous réserve tolérance carte, marge accu, ondulation, température, courant/fusible, séparation BEC et masses. Ne pas se fier à tension batterie inconnue. Relever reset/brownout ; si rail instable, corriger avant firmware.
2. imu status/capture imu : identité, I2C GPIO8/9, cadence 208 Hz nominale, FIFO, axes, saturation, biais et norme statique. Vérifier six orientations, warm-up, âge local <15 ms et transmis <30 ms. Si capteur absent, vérifier câblage/alimentation/adresse documentée de la révision, pas de scan actif en conduite.
3. pwm status/capture pwm : vérifier GPIO4/5 et NC GPIO6 au scope, boot, reset, disparition signal/rail. Mesurer neutre/butées d'origine et période, pas de PWM universel. Test isolé signal avant connexion servo/ESC. Essai actif seulement lease qualifié, moteur déconnecté. Si ESC ne coupe pas sur perte logique, protection indépendante avant roulage. Cible décision 120 ms et PWM <=140 ms depuis dernière commande valide, mesurer instruments.
4. radio status/capture radio : pair et canal qualifiés sans publier MAC/clé, compteurs TX/RX, CRC, session, seq, ACK, timeout, RSSI si valide ; 10 min à 50 Hz selon test-plan. RTT p95 <50 ms et pertes <1 % sur banc = objectifs, pas résultats. Vérifier EMI Caddx/moteur seulement aux portes autorisées.

### CYD (DEV-16/17/21)

1. Identifier révision, contrôleur TFT/backlight et rotation réelle ; vérifier brochage UART, TX/RX croisés, masse commune, niveaux 3,3 V, 5 V stable. Ne pas utiliser port flash pour le lien maître si conflit.
2. En service isolé, ui pattern red/green/blue/white/black/grid : couleurs, orientation, pixels, lisibilité, luminosité minimale qualifiée (noir = mire temporaire, pas écran éteint). Aucun effet sur station RUN. Sortie de mire exige nouveau snapshot rendu et epoch/synchronisation selon contrat. Vérifier 320×240, 20 Hz cible et status 5 Hz.
3. ui status/capture ui : CRC/COBS, séquences, rendu réellement progressant, snapshot âge, erreurs driver, reboot. >=500 ms sans snapshot = indisponible, >=1000 ms sans rendu sain = station STOP. Ne pas fabriquer confirmation de rendu. Vérifier perte UART et retour sans réarmement.

## 4. Arbre de recherche rapide

| Symptôme | Vérifier dans l'ordre | Ne pas faire |
|---|---|---|
| S3 ne démarre pas | rail/polarité, port, reset cause, flash/PSRAM, build target | alimenter depuis deux sources non validées |
| G29 absent | VBUS sous charge, rôle host, identité, logs USB | activer FFB pour tester la détection |
| Axes incohérents | mode natif, raw HID, indépendance pédales, calibration/epoch | recalage automatique ou ARM forcé |
| FFB absent | OFF/verrouillage, gain/cap, état, transport HID, bloc 24 V | augmenter cap pour compenser |
| Radio instable | alimentation, antennes, canal/pair, ACK/CRC, EMI | désactiver chiffrement/timeout |
| IMU invalide | alimentation/I2C, identité, FIFO/âge, orientation/biais | fabriquer mesures ou ignorer défaut |
| Servo/ESC inattendu | déconnecter traction, NC, PWM au scope, modèle réel, calibration | tester impulsions aléatoires |
| CYD figé | alim, UART, COBS/CRC, snapshot, rendu, driver | simuler heartbeat sain |
| ARM refusé | motif/masque, santé, neutre, calibration, relâchement START | bypass sécurité |

## 5. Référence exécutée et limites

[Référence JS](../tools/reference/diagnostics_reference.mjs), [fixtures](../tests/fixtures/diagnostics/v1.json) : 36 cas syntaxiques, 15 autorisations abstraites, 15 scénarios de lease, 3 exemples JSONL ; 66 cas exécutés et 3 exemples sérialisés. Les 18 oracles d'intégration restent à exécuter. La référence ne traite que lignes complètes, n'implémente pas UART incrémental, files, autorisation matérielle ni détection réelle du maintien ; SAFE représente DISARMED ou FAILSAFE initial réparable, healthy signifie santé des interverrouillages nécessaires au service demandé, pas configuration déjà calibrée. Les vérifications de permission sont abstraites, pas un remplacement de components/safety. Token de fixture synthétique, jamais utiliser en firmware. Reproduire :

```sh
node --input-type=module -e 'import {build} from "./tools/reference/diagnostics_reference.mjs"; console.log(JSON.stringify(build(),null,2))' > /tmp/diagnostics-v1.json
```

## 6. Preuves et qualification

Une fiche par essai : ticket/porte, date, opérateur, révisions et SHA, instrument et précision, isolation/coupures, configuration et firmware, étapes, valeurs attendues et réellement mesurées, fichiers joints, conclusion PASS/FAIL/SKIP et raison, corrections, approbation propriétaire. Aucun PASS physique issu d'un log de consigne. Si mesure absente, null/Non mesuré, pas de valeur fictive. Captures filtrées des clés et identifiants privés. [Modèle de fiche](evidence/diagnostic-template.md) non rempli. DEV-19 possède format logs ; DEV-05/10/11/12/16/17/18 implémentent diagnostics de leurs composants ; DEV-04/20 testent parseur, autorisations et lease ; DEV-08/21 réalisent les preuves physiques, DEV-22 audite. Les outils de référence offline restent séparés de la production. Aucun changement des formats v4 ou des 24 tickets.

V4 : status distingue préférence FFB, autorisation/lock, marqueur non clôturé (présence/validité sans secret), operating_mode, active et blocking masks, preuve d'indicateur et qualification live. Aucun ordre de console ne permet d'armer en dégradé, d'activer qualification, d'effacer marqueur ou de bypasser un défaut. Vérification indicateur sur banc et PS selon driving-v4.md ; mode indisponible si preuve absente.
