# Contrats logiciels communs — cible de production v5 stricte

**Candidat S0, non validé, NO-GO S1.** [DEC-12](decisions.md#dec-12--calibration-imu-guidée-depuis-le-cyd-12122026) ajoute une exception passive strictement bornée pour l'[assistant IMU guidé sur CYD](imu-calibration-cyd.md). Le format de production visé est **v5 sur les deux liens** ; v1–v4 sont rejetées, sans négociation, traduction, mode mixte ni repli. La v4 est exclusivement une référence de régression (§7). Aucun firmware ni essai physique n'est revendiqué. Voir les arbitrages et portes avant S1 (§9).

## 1. Responsabilités et conventions

Station S3 : HID, événements, sécurité locale, FFB, menus et NVS station ; elle ne commande jamais directement un PWM distant. Voiture S3 : IMU, sécurité autonome, calibration/limites NVS voiture, PWM et télémétrie ; elle ne fait jamais confiance à un plafond envoyé par la station. CYD : rendu des snapshots et santé de rendu, aucune commande de conduite. Tous les liens sont asynchrones, files bornées, dernière donnée pour flux continus, arrêt hors file ordinaire. Aucune opération NVS, I2C, log ou rendu bloquante dans un callback radio.

Types wire : u8/i8/u16/i16/u32/i32/u64, complément à deux pour signés, little endian, aucun padding, aucun float, jamais de cast de struct. Les listes de champs sont dans l'ordre exact d'encodage. CRC16-CCITT-FALSE (poly 0x1021, init 0xffff, refin/refout=false, xorout=0) sur tous les octets avant CRC, CRC u16 LE ; ASCII 123456789 -> 0x29b1. Vérifier magic, longueur exacte (en-tête + payload annoncé + CRC), CRC, version 5, sens/type, valeurs, réserves et validités avant acceptation ; puis vérifier identité/session/séquence et interverrouillages applicatifs. Les trames rejetées ne rafraîchissent aucun timer de santé. CRC != authentification. Les fixtures hex sont synthétiques, aucune clé réelle.

Horloge locale monotone ms u32 : elapsed = uint32(now - then), intervalles <2^31 ms. Séquence nouvelle si delta modulo dans [1, 0x7fffffff] ; première séquence émise 1 après handshake (réception radio initiale 1, exception UART explicitée section 4 ; pertes ultérieures autorisées, pas de réordonnancement). Aucun ACK sentinelle ambigu : flag ACK_VALID ; si absent ack=0. L'ACK ne prouve ni mouvement physique, ni effet FFB ; il atteste l'acceptation applicative d'une trame. Les séquences d'un flux doivent être strictement nouvelles ; le wrap 0xffffffff->0 est valide, mais renouveler la session à l'arrêt avant réutilisation d'une séquence sur un cycle complet. Historique TX borné (64 entrées par flux) pour vérifier ACK et âge local, jamais retransmettre une commande de mouvement.

## 2. États, unités et motifs communs

| Type | Valeurs |
|---|---|
| State u8 | 0 BOOT, 1 DISARMED, 2 ARMED, 3 FAILSAFE, 4 ARM_PENDING (station seulement), 255 UNKNOWN (affichage distant seulement) |
| Direction i16 | -1000..1000, +gauche ; 0 centre |
| Pédales u16 | 0..1000, 0 relâchée ; valeurs UI = axes normalisés avant limite ; commande accélérateur radio = course effective après limite |
| Accélération IMU i16 | centi-m/s², repère X avant, Y gauche, Z haut, gravité retirée |
| Gyro i16 | dixièmes °/s, +lacet gauche ; rad/s = ddeg_s * pi/1800 |
| FFB i16 | millièmes de pleine échelle de commande (pas N·m), +gauche ; 50 = 0,05, jamais plus de 150 en valeur absolue |
| Tension u16 | mV ; 0xffff inconnue ; MVP toujours inconnue (pas ADC batterie) |
| PWM u16 | µs ; 0xffff absent/non confirmé ; valeurs = consignes locales émises et non mesure électrique |
| RSSI i8 | dBm -127..0, -128 inconnu |
| Âge/RTT u16 | ms, 0xffff inconnu, saturation 65534 |
| Pourcentage u8 | 0..100 en points entiers |

FaultMask u32, bits stables : 0 STOP_GT, 1 STOP_NC, 2 RÉSERVÉ (zéro), 3 COMMAND_TIMEOUT, 4 TELEMETRY_TIMEOUT, 5 ACK_TIMEOUT, 6 USB_INVALID, 7 IMU_INVALID, 8 CYD_INVALID, 9 CONFIG_INVALID, 10 PWM_UNSAFE, 11 POWER_FAULT, 12 SESSION_LOST, 13 WATCHDOG_RESET, 14 PROTOCOL_MISMATCH, 15 FFB_TRANSPORT, 16 INTERNAL_FAULT ; autres 0. Un bit ne signifie pas une mesure non disponible. POWER_FAULT = défaut alimentation détecté, jamais tension accu inventée. Plusieurs bits simultanés autorisés. Reason u8 (UI/événement) : 0 NONE, 1 STOP, 2 RÉSERVÉ (rejeté), 3 LINK, 4 USB, 5 IMU, 6 CYD, 7 CONFIG, 8 PWM_POWER, 9 SESSION, 10 NOT_DISARMED, 11 NOT_NEUTRAL, 12 NOT_DRIVE_PAGE, 13 EDIT_ACTIVE, 14 NOT_CALIBRATED, 15 OUT_OF_RANGE, 16 UNSUPPORTED, 17 SAVE_FAILED, 18 FFB_LOCKED, 19 ARM_TIMEOUT, 20 BUSY, 21 INTERNAL, 22 START_RELEASE_REQUIRED. Priorité affichée : STOP (GT/NC), PWM/power/watchdog/internal, session/link, USB/IMU/CYD/FFB, config ; conserver tous bits. Les transitions, priorités exactes, causes latched, sorties et oracles sont normatifs dans [safety-matrix.md](safety-matrix.md), sans renumérotation des codes actifs.

## 3. ESP-NOW v5 — enveloppe et messages

Unicast chiffré, pair MAC autorisé, PMK/LMK uniques provisionnées localement hors Git. Canal fixe mesuré. Taille maximale de notre protocole 128 octets (même plafond applicatif, indépendant du maximum ESP-NOW). RX filtre pair et chiffrement configuré, puis validation stricte. Tout champ multi-octet LE.

En-tête radio 32 octets + CRC 2 :
| Offset | Champ |
|---:|---|
| 0 | magic u16 = 0x5243 |
| 2 | version u8 = 5 |
| 3 | type u8 |
| 4 | station_nonce u64 |
| 12 | car_epoch u64 |
| 20 | seq u32 |
| 24 | ack_seq u32 |
| 28 | header_flags u8 : bit0 ACK_VALID |
| 29 | reserved u8 = 0 |
| 30 | payload_len u16 |
| 32 | payload puis CRC u16 |

| Type | Sens | Payload (ordre exact) | Total |
|---|---|---|---:|
| 0x01 HELLO | S->V | vide | 34 |
| 0x02 OFFER | V->S | vide | 34 |
| 0x03 CONFIRM | S->V | vide | 34 |
| 0x10 COMMAND | S->V | steering i16, accelerator u16, brake u16, flags u16 | 42 |
| 0x11 TELEMETRY | V->S | ax, ay, az, gx, gy, gz i16 ; battery_mv, steering_pwm_us, esc_pwm_us u16 ; state u8 ; fault_mask u32 ; rssi i8 ; validity u16 ; imu_age_ms u16 ; local_accel_cap_pct u8 ; reserved u8 ; firmware_version u32 | 68 |
| 0x20 IMU_CAL_REQ | S->V | 8 octets, §3.1 | 42 |
| 0x21 IMU_CAL_STATUS | V->S | 16 octets, §3.1 | 50 |

Tous les autres types sont réservés. `header_flags` bits 1..7 à zéro. En TELEMETRY, `state` n'admet que BOOT/DISARMED/ARMED/FAILSAFE (jamais ARM_PENDING ni UNKNOWN).

TELEMETRY payload 34 octets. firmware_version encodée major<<24 | minor<<16 | patch (u16), 0 si inconnue. validity bits : 0 IMU (les six valeurs), 1 batterie, 2 PWM direction, 3 PWM ESC, 4 RSSI, 5 IMU age, 6 local_accel_cap ; autres 0. Valeurs invalides IMU=0, tension/PWM/âge=0xffff, RSSI=-128, cap=0 ; le bit valide fait foi et les sentinelles correspondantes ne sont jamais valides. Cap local valide 0..20. IMU saturation ou donnée invalide -> IMU_INVALID et pas d'armement. PWM indiqué = consigne émise, non preuve de mouvement ou d'arrêt.

COMMAND flags u16 : bit0 réservé zéro, bit1 ARM, bit2 STOP, bit3 DISARM (SELECT), bit4 RUN ; bits 5..15 réservés zéro. Pas de reverse. steering -1000..1000, accelerator 0..200 (dur, après limite station), brake 0..1000. ARM et RUN ne doivent pas être combinés ; ARM impose axes/pédales neutres après zone morte et absence de STOP/DISARM. STOP/DISARM ignorent les axes et dominent même ARM/RUN simultanés sur une trame structurellement valide. Sans RUN ni ARM, aucune traction/commande direction active ; si ARMED et RUN absent, hors attente de confirmation d'ARM, désarmer. En ARMED RUN exige santé complète, sinon FAILSAFE. Le frein est prioritaire, neutre ESC par défaut ; frein actif seulement après qualification locale d'un mode sans reverse. Ne jamais dépasser la limite locale validée, même si la station est défaillante.

### Session et fraîcheur

Deux nonces aléatoires non nuls u64, provenant du générateur matériel avec entropie vérifiée DEV-01/12 ; si indisponible, bloquer armement. station_nonce nouveau à chaque tentative de session (boot, arrêt, timeout, refus/reconnexion) ; car_epoch nouveau pour chaque offre nouvelle, y compris après reboot voiture. Ne jamais réutiliser un tuple (station_nonce, car_epoch) après invalidation. Pas de session persistée. Pas d'horloge distante utilisée pour sécurité.

1. Station désarmée émet HELLO toutes les 100 ms : station_nonce non nul, epoch=0, seq=0, ack=0, flags=0. Voiture sans session active et sorties sûres propose OFFER (même station_nonce, nouveau car_epoch non nul, seq/ack/flags=0). Offre en attente 500 ms maximum, doublon HELLO même nonce -> même offre sans prolonger l'échéance ; ignorer autre HELLO jusqu'à expiration. Une voiture active ignore HELLO ; timeout local met fin à session si station rebootée. En DISARMED/FAILSAFE une session valide peut transporter diagnostics et neutre même en présence d'un défaut persistant : ne pas invalider à chaque cycle pour un défaut déjà présent, mais interdire ARM.
2. Station en attente accepte uniquement la première OFFER pour son nonce courant, envoie CONFIRM seq=1, ack/flags=0, tuple exact. Voiture accepte uniquement offre non expirée, confirme session DISARMED (ou FAILSAFE si défaut) sans actuation ; TELEMETRY seq=1 ACK_VALID ack=1. CONFIRM dupliqué ignoré ; si perdu, station abandonne après 500 ms et recommence avec nouveau nonce. Aucun autre message ne crée une session. Seule TELEMETRY valide correspondant au tuple confirme le lien à la station.
3. COMMAND commence seq=2 ; TELEMETRY suivante seq=2. Cadence cible 50 Hz chaque sens (20 ms). COMMAND ordinaire doit ACK une TELEMETRY effectivement envoyée dans cette session et âgée localement <120 ms côté voiture ; TELEMETRY ACK doit référencer CONFIRM/COMMAND effectivement envoyé dans cette session et âgé <150 ms côté station. ACK ne recule jamais ; répétition autorisée dans la fenêtre mais ne rafraîchit pas le timer de progression. Pas de rafraîchissement commande/télémétrie pour ACK absent, futur, trop vieux ou hors historique. STOP/DISARM structurellement valides, de tuple actif et seq nouvelle, restent traités même si ACK périmé/absent (aucune activation possible). Un ACK d'une OFFER n'est jamais valide.
4. ARM : START front puis maintien continu >=1000 ms, neutre station et voiture >=500 ms (axes effectivement 0 après zones mortes), config/IMU/USB/liaison sains et prédicat de mode v4 satisfait, page Conduite (NORMAL) ou mode DEGRADED_CYD explicitement acquis, aucune édition. Vérifier conditions au terme du maintien ; si refus, pas de demande différée. Carré concurrent refuse ARM pour ce maintien, sans désarmer un véhicule déjà armé si seul événement. La préférence FFB n'est pas un interverrouillage traction ; un transport FFB défaillant reste un défaut bloquant. Envoyer exactement une COMMAND ARM (RUN=0). Station ARM_PENDING, continue commandes neutres sans RUN uniquement si les entrées physiques restent neutres, pendant au plus 150 ms depuis émission ARM (déplacement d'un axe, perte de santé -> arrêt, jamais de neutre fictif) ; aucun FFB actif. Voiture accepte ARM une seule fois par session si interverrouillages locaux satisfaits ; sinon invalide la session, refuse l'armement. Elle annonce ARMED avec ACK de la commande ARM ou suivante, reste sorties traction neutre/direction sûre jusqu'à première COMMAND RUN valide, délai max 150 ms depuis ARM accepté. Station ne passe ARMED/RUN et n'autorise FFB (NORMAL, préférence ON, qualification et marqueur vérifié, sans verrouillage) qu'après TELEMETRY fraîche ARMED avec ACK égal ou postérieur à sa commande ARM dans historique et avant échéance ; commandes RUN seulement si tous interverrouillages encore sains. Perte de la demande/confirmation ou délai -> arrêt, nouvelle session et nouveau maintien après relâchement. Aucun renvoi ARM automatique.
5. STOP/SELECT/défaut : action station immédiate (FFB zéro/arrêt prioritaire, aucune RUN/ARM), tentative STOP ou DISARM avec tuple actif, sans attendre ACK ; invalider session localement et renouveler le nonce pour reconnexion. Voiture traite STOP en FAILSAFE, DISARM en DISARMED sauf défaut/STOP prioritaire ; neutralise localement et invalide epoch immédiatement. Timeout ou défaut bloquant local en ARMED/attente RUN invalide également. Ne pas considérer le véhicule désarmé confirmé tant que la nouvelle session n'a pas rendu son état frais. Si STOP perdu, absence de commandes valides déclenche timeout local ; aucune garantie de freinage mécanique. Après disparition cause et neutre, état DISARMED, jamais ARMED sans nouveau START. Aucune session ne peut réutiliser une demande ARM précédemment acceptée. En FAILSAFE, handshake autorisé uniquement sorties sûres, télémétrie état réel ; récupération séquentielle : V sort de FAILSAFE sur causes locales disparues, session neuve et commandes neutres non-RUN/non-ARM >=500 ms ; S attend V DISARMED frais, causes locales disparues (seule exception CYD_INVALID explicitement acquise selon driving-v4.md), neutralité physique >=500 ms et relâchement START/GT/SELECT. Pendant FAILSAFE, le flux diagnostic neutre/non-RUN reste autorisé et les mêmes causes latched ne déclenchent pas une invalidation répétée. Voir safety-matrix.md.
6. Si un paquet tardif de l'ancienne session arrive, tuple différent -> rejet ; pendant session active, séquence et ACK frais bornent l'âge du paquet, pas de retransmission. HELLO/OFFER/CONFIRM ne rafraîchissent pas une session active ; l'offre ne prouve pas la santé. Les nonces ne remplacent pas le chiffrement ni la protection physique.

Timers (déclenchement dès elapsed >= seuil, horloge locale ; délai expiré évalué avant toute nouvelle donnée au même instant) : véhicule commande valide 120 ms ; station télémétrie valide 150 ms et ACK progressant 150 ms (indépendants) ; après armement voiture attend RUN au plus 150 ms mais timeout 120 ms reste prioritaire si aucun paquet valide. Première donnée ou ACK absent = non sain. Dès dépassement, STOP avant toute nouvelle sortie ; détection + application du PWM neutre doivent ensemble tenir dans un cycle PWM supplémentaire (cible <=140 ms après dernière commande valide, hors délai mécanique). Instrumenter le délai complet, ne pas additionner deux marges de 20 ms. À chaque nouveau tuple, réinitialiser historiques, compteurs, filtres temporels et autorisation ARM. Pas de maintien de dernière commande après timeout.

RTT estimé = now_local - tx_time_local(ack_seq) sur ACK nouveau uniquement ; jamais différence d'horloges distantes. Age télémétrie = temps depuis RX valide station ; imu_age_ms calculé au véhicule, ne pas le présenter comme délai total. Latence capteur->FFB nécessite instrumentation/horloges synchronisées ; ne pas assimiler RTT à cette latence.

### 3.1 Service IMU radio (exception DEC-12)

| Offset payload | IMU_CAL_REQ `0x20` (8 octets) | IMU_CAL_STATUS `0x21` (16 octets) |
|---:|---|---|
| 0 | `transaction_id u32` | `transaction_id u32` |
| 4 | `request_id u16` | `request_id u16` |
| 6 | `action u8` | `step u8` |
| 7 | `step u8` | `phase u8` |
| 8 | — | `reason u8` |
| 9 | — | `progress_pct u8` |
| 10 | — | `accepted_faces u8` |
| 11 | — | `record_flags u8` |
| 12 | — | `durable_revision u32` |

`transaction_id` aléatoire non nul choisi par S, nouveau dans le tuple, différent de la transaction perdue en récupération. `request_id` 1..65535 : premier 1, ensuite exactement +1 pour toute nouvelle requête du même ID de transaction, jamais wrap. Un seul échange en attente côté S. Actions : 1 BEGIN (step=1, request=1), 2 CAPTURE (2..9), 3 SAVE (10), 4 CANCEL, 5 EXIT, 6 QUERY (ces trois dernières : step=0). Tout autre code/combinaison est rejeté.

Les faces sont les bits 0..5 dans l'ordre +Z, −Z, +X, −X, +Y, −Y ; bits 6..7 à zéro. `record_flags` : 0 = aucune assertion de validité ni de marqueur, 1 = record durable relu et valide, 2 = marqueur durable d'invalidation présent ; 3 et autres valeurs rejetées. `durable_revision` : 0 si inconnue ; une révision seule ne prouve ni validité ni succès. En RECORD_STATUS, le config check local doit être terminé : flags 0 ou 2 signifie non valide ; si le check ne peut conclure, retourner ERROR/SENSOR (consultation), pas RECORD_STATUS. Phase 0 réservée à l'absence de statut sur UART, interdite ici.

Codes `reason` : 0 NONE, 1 MOVING, 2 WRONG_FACE, 3 SENSOR, 4 ORIENTATION, 5 INTERLOCK, 6 TIMEOUT, 7 SAVE_FAILED, 8 BUSY, 9 LINK, 10 INVALID_REQUEST ; autres rejetés. `F(n)` est le masque des `n` premiers bits de face. Les bornes suivantes sont des règles de codec ; le récepteur vérifie aussi le tuple, la corrélation à la requête et la progression d'état.

| Phase | step | reason | progress_pct | accepted_faces |
|---|---|---|---|---|
| 1 WAIT | 2..9 | NONE | 0 | F(min(step−2,6)) |
| 2 CAPTURING | 2..9 | NONE | 0..100 | F(min(step−2,6)) |
| 3 RETRY | 2..9 | MOVING, WRONG_FACE (faces uniquement), SENSOR, ORIENTATION | 0 | F(min(step−2,6)) |
| 4 REVIEW | 10 | NONE | 100 | 0x3f |
| 5 SAVING | 10 | NONE | 100 | 0x3f |
| 6 COMMITTED | 10 | NONE | 100 | 0x3f ; flags=1 et révision exacte du record relu obligatoires (0 possible au wrap du record v1 ; jamais un raccourci de validité) |
| 7 CANCELLED | 1..10 | NONE (annulation volontaire), INTERLOCK, TIMEOUT, LINK | 0 | F(min(max(step−2,0),6)) |
| 8 ERROR | 1..10 | SENSOR, ORIENTATION, INTERLOCK, TIMEOUT, SAVE_FAILED, BUSY, LINK, INVALID_REQUEST ; SAVE_FAILED uniquement à 10 | 0 | F(min(max(step−2,0),6)) |
| 8 ERROR (consultation) | 0 | SENSOR, INTERLOCK, BUSY, INVALID_REQUEST | 0 | 0 ; flags/révision=0 |
| 9 RECORD_STATUS | 0 | NONE | 0 | 0 |

- **BEGIN** après attestation et contrôle local (§3.2) : WAIT étape 2, sinon ERROR étape 1. **CAPTURE** seulement sur étape courante WAIT/RETRY, nouveau Enter après relâchement. CAPTURING puis RETRY même étape, WAIT à l'étape suivante, REVIEW à 10 après lacet validé (ou ERROR terminal si revue incohérente). Avancer l'instruction ne lance aucune capture. **SAVE** seulement en REVIEW sur nouveau Enter : SAVING puis COMMITTED du même ID de transaction et de requête SAVE uniquement après commit et relecture vérifiée ; ERROR à 10 en cas d'échec. Pas d'autre chemin vers COMMITTED.
- **CANCEL** : arrêter le service, sans reprise ; **EXIT** après résultat : quitter explicitement. V clôt le service sur réception et rejette tout nouvel ARM/RUN dans ce tuple jusqu'à invalidation. S maintient l'inhibition et renouvelle le tuple par DISARM sans attendre d'ACK ; CANCEL/EXIT ne remplacent jamais cet arrêt. Si une requête est en vol, ne pas attendre son résultat pour arrêter : DISARM (ou STOP si requis) prévaut sur la numérotation IMU. Les arrêts/défauts ont priorité sur tout traitement, y compris si un write est déjà irréversible : avant commit l'ancien valide est conservé sauf invalidation matérielle, après lancement irréversible ne promettre ni rollback ni résultat. Les diagnostics locaux peuvent conserver le résultat durable ; aucune relance automatique.
- **QUERY** en incertitude sur même transaction et tuple, sans requête non acquittée (p. ex. SAVE acquittée SAVING mais résultat non encore connu) : lecture seule de l'état courant ou terminal conservé, réponse corrélée à QUERY (si COMMITTED, renseignement seulement, pas confirmation directe de SAVE). Si aucune réponse à une action n'est parvenue, réémettre la même requête dans son délai ; ne pas sauter d'ID. QUERY de récupération après rupture : ID de transaction neuf, request=1, état sûr désarmé ou FAILSAFE initial réparable, réponse RECORD_STATUS ou ERROR step=0, jamais d'entrée en service. Pas de nouveau BEGIN pendant un service ou après son issue sans nouveau tuple. Toute perte de corrélation/confirmation donne « résultat inconnu » ; une révision relue en récupération ne démontre pas le résultat de la transaction perdue.
- Sur une requête éligible sans réponse, S peut répéter strictement le même payload et ID, nouvelle `seq` radio, intervalle >=100 ms ; jamais après sortie/expiration. V garde au minimum le dernier échange du tuple et le résultat courant : doublon identique du dernier ID renvoie son état actualisé sans effet ; même dernier ID avec payload différent -> ERROR INVALID_REQUEST et annulation. IDs anciens ou futurs, étape/action non admissible : refuser sans exécuter ni avancer le compteur. Une transaction terminale ne peut plus recapturer ni recommitter ; état consultable dans le tuple jusqu'à sortie ou invalidation, puis purgé. Tout statut spontané cite le dernier ID traité ; un statut antérieur à la requête en attente ne l'acquitte pas et ne prolonge pas son attente.
- Séquence **unique par sens et tuple**, y compris IMU ; séquence assignée à l'émission dans l'ordre effectif, pas de réordonnancement accepté. `ACK_VALID=0`, `ack_seq=0` sur les deux types IMU, aucune entrée dans les historiques ACK COMMAND/TELEMETRY ; un ACK de conduite visant une seq IMU est invalide. Les flux COMMAND neutre et TELEMETRY réel restent à 50 Hz et prioritaires, y compris en FAILSAFE réparable. Aucun message IMU ne crée une session, ne rafraîchit les délais 120/150 ms ou ne fournit d'autorisation de conduite. Requête refusée, trame invalide ou ancien tuple ne maintiennent aucun délai.
- Statut au changement, puis 10 Hz tant qu'actif (terminal en attente de sortie inclus sans relancer d'opération) ; fraîcheur locale S <300 ms. Toute requête non acquittée attend une première réponse corrélée <300 ms depuis son émission initiale ; répétitions et statuts d'un ID antérieur ne repoussent pas cette échéance. Pour BEGIN, CAPTURE et SAVE, cette première réponse est un acquittement applicatif, pas nécessairement un résultat terminal. Un QUERY hors service expiré affiche « inconnue » sans activer de service. À >=300 ms d'absence de statut frais pendant le service : S annule, tente DISARM et renouvelle la session. V reste autonome sur délais de liaison et de service. Inactivité >=60 s depuis dernière action opérateur admissible et durée totale >=300 s depuis début, évaluées indépendamment S/V ; ni statut, ni doublon, ni QUERY ne repoussent ces échéances.

### 3.2 Inhibition et interverrouillages

S est maître de l'intention opérateur ; V seul mesure, valide, persiste et décide côté véhicule ; C affiche. Admission et maintien : NORMAL, aucun essai/lease, édition ou commit concurrent ni session de conduite, véhicule désarmé confirmé frais et station désarmée, ou réparation initiale strictement limitée à calibration IMU absente/invalide et défauts qui en découlent directement (config check local, jamais sur le seul motif affiché). Ne jamais effacer les masques ou présenter FAILSAFE comme DISARMED. Les autres enregistrements/identité/montage sont attestés, lien et ACK progressants, USB et rendu CYD sains, NC et alimentation sains, données IMU brutes disponibles non saturées. Axes physiques pré-courbe neutres >=500 ms à l'entrée. Moteur physiquement déconnecté, roues dégagées, véhicule stable et servo hors énergie ou inhibition qualifiée ; Enter atteste, ne prouve pas l'isolement électrique. Aucun autre service distant (servo/ESC, cap, appairage, provisioning, essais actifs).

Pendant mesure, revue, écriture et abandon : autorisations traction, pilotage direction, ARM, RUN, FFB et `bench_test_allowed` toutes fausses ; sorties en état sûr local qualifié, jamais d'actionnement d'essai. STOP/NC et défauts bloquants prioritaires hors file, SELECT immédiat, Carré OFF, START bloqué. Action physique de conduite, commande contradictoire (dont ARM/RUN), annulation opérateur, perte USB/CYD/radio/ACK, défaut nouveau, reboot, tuple/epoch remplacé ou échéance annulent sans relance ; appliquer l'arrêt requis indépendamment du commit asynchrone. Ne jamais rendre RUN disponible au seul retour de santé. Sortie explicite, nouveau tuple, santé et neutralité récupérées, relâchement et START neuf requis ; résultat incertain ou validité non résolue bloque ARM jusqu'au config check et résolution explicite.

Acquisition : appliquer [assistant IMU §3](imu-calibration-cyd.md#3-acquisition-et-validation-voiture-seule) et la [baseline numérique de conception v1](imu-calibration-baseline-v1.md) référencée au §9. À 208 Hz nominal : six fenêtres distinctes de 3 s sans trou ; gyro à plat avec deux fenêtres disjointes de 3 s (estimation, puis contrôle automatique indépendant sans nouveau Enter à l'étape 8) ; puis lacet manuel positif, avec immobilités initiale et finale distinctes à l'étape 9. Repère X avant/Y gauche/Z haut, permutation orthonormale det+1 conforme au montage attesté, biais stockés en repère brut et soustraits avant transformation, aucun gain d'échelle ; record kind4 v1 (payload 66), A/B local et relecture, aucune calibration brute sur le wire. Ces critères ne changent ni les délais ni les interverrouillages et ne valent pas qualification physique.

## 4. UART CYD v5 — snapshot complet

115200 8N1, COBS sur en-tête + payload + CRC, séparateur 0x00 ; max décodé 128 octets, max encodé 129 hors séparateur. Overflow -> ignorer jusqu'au prochain 0x00 ; COBS invalide ou CRC incorrect -> rejeter. Header 26 octets, CRC 2, payload <=100 :
| Offset | Champ |
|---:|---|
| 0 | magic u16 = 0x4442 |
| 2 | version u8=5 |
| 3 | type u8 |
| 4 | station_boot u64 |
| 12 | cyd_epoch u64 |
| 20 | seq u32 |
| 24 | payload_len u16 |
| 26 | payload puis CRC u16 |

station_boot aléatoire non nul à chaque boot station ; cyd_epoch aléatoire non nul au boot CYD et à chaque resynchronisation après timeout. Type 0x01 HELLO C->S : vide, station_boot=0, seq=0. Type 0x02 SNAPSHOT S->C : payload ci-dessous. Type 0x03 DIAG S->C : diagnostic optionnel ci-dessous. Type 0x04 UI_STATUS C->S : rendered_snapshot_seq u32, render_counter u32, render_fault u8 (0 OK, 1 DRIVER, 2 STALLED, 3 INVALID_SNAPSHOT), firmware_version u32 (même format radio, 0 inconnue) ; total 41 octets. Tous autres types rejetés ; aucun message de commande venant du CYD.

HELLO toutes les 100 ms jusqu'au premier SNAPSHOT valide ; si aucun premier snapshot dans les 500 ms depuis le premier HELLO, générer un nouvel epoch et reprendre. Maître accepte nouvel epoch, réinitialise TX/RX UI, annule édition et désarme en NORMAL si intégré ; en DEGRADED_CYD déjà acquis, retour CYD sans changement de mode ; doublon même epoch ne réinitialise pas. CYD accepte un seul station_boot pour son epoch, puis ignore anciens/autres boots ; si timeout >=500 ms, écran indisponible et nouvel epoch + HELLO. À chaque handshake, émission seq=1 au premier message de chaque sens (SNAPSHOT obligatoire en premier côté station). À réception UART, le premier SNAPSHOT ou UI_STATUS valide peut avoir une seq non nulle ultérieure si la première trame a été perdue ; puis strictement nouvelle modulo sur flux partagé SNAPSHOT/DIAG. Ne jamais amorcer la session avec DIAG. UI_STATUS ne change jamais une consigne ; sa version est informative. UI_STATUS doit citer snapshot réellement rendu et compteur de rendu strictement progressant (même image identique peut être confirmée à chaque nouveau snapshot). Maître vérifie référence dans historique TX et âge <500 ms, compteur et progression du snapshot rendu ; ne rafraîchit santé UI que si render_fault=0 et progression réelle. Heartbeat 5 Hz cible ; >=1000 ms sans statut sain -> STOP en mode NORMAL intégré ; exception unique en DEGRADED_CYD déjà acquis avec indicateur qualifié. CYD affiche station indisponible dès >=500 ms sans SNAPSHOT valide (DIAG ne rafraîchit pas). Nouveau boot/epoch invalide données et révisions. Aucune reprise automatique. Mode banc sans CYD explicite désarmé ; conduite sans CYD seulement DEGRADED_CYD acquis selon driving-v4.md, FFB OFF et indicateur indépendant qualifié.

### SNAPSHOT (payload 97 octets, total décodé 125 ; COBS 126 + séparateur)

| Champs dans l'ordre | Type et sémantique |
|---|---|
| local_state, car_state | u8 chacun ; car_state UNKNOWN si retour invalide |
| local_fault, car_fault | u32 chacun ; distant 0 si invalide, pas signification « sain » |
| reason, page, selection, ui_mode, subpage | u8 chacun |
| edit_param | u16 ; 0 NONE |
| candidate | i32 ; unité paramètre, 0 si pas édition |
| param_revision, saved_revision | u32 chacun, scopes station_boot |
| validity | u32 |
| flags | u16 |
| gain_pct, profile_id, accel_limit_pct, brightness_pct | u8 chacun |
| center_pct, damping_pct, lateral_pct, yaw_pct, road_pct | u8 chacun |
| wheel_range_deg, ffb_cap_permille | u16 chacun |
| ffb_permille, steering | i16 chacun |
| accel, brake, battery_mv | u16 chacun |
| ay_cms2, yaw_ddeg_s | i16 chacun |
| rssi | i8 |
| telemetry_age_ms, rtt_ms, steering_pwm_us, esc_pwm_us, imu_age_ms | u16 chacun |
| car_accel_cap_pct, calibration_step, calibration_total | u8 chacun |
| steering_expo_pct, accel_progress_pct, ffb_preference, operating_mode, live_adjustment_flags | u8 chacun ; offsets décodés 102..106, hérités de v4 |
| imu_cal_transaction, imu_cal_revision | u32 chacun ; offsets décodés 107, 111 |
| imu_cal_request | u16 ; offset décodé 115 |
| imu_cal_phase, imu_cal_reason, imu_cal_progress_pct, imu_cal_faces, imu_cal_valid, imu_cal_record_flags | u8 chacun ; offsets décodés 117..122 |

Page 1 Conduite, 2 Rapides, 3 FFB avancé, 4 Télémétrie, 5 Système ; selection 0..5 sur Rapides, 0..4 ailleurs, 255 aucune. ui_mode 0 VIEW,1 EDIT,2 SUBPAGE,3 CONFIRM,4 FAULT. subpage 0 NONE,1 DIAG,2 CAL_WHEEL,3 CAL_PEDALS,4 CAL_VEHICLE_INFO,5 CAL_IMU,6 PAIR_INFO,7 VERSIONS,8 RESTORE,9 FFB_PREFERENCE. calibration_step/total 0/0 sans assistant ; CAL_WHEEL et CAL_PEDALS 1..5/5 selon [calibration.md](calibration.md) ; CAL_IMU ci-dessous. Profile 0 SOFT,1 ROUTE,2 TERRE ; 255 inconnu, pas CUSTOM dans MVP. Flags bit0 USB_OK,1 RADIO_OK,2 IMU_OK,3 FFB_ENABLED (autorisation),4 FFB_COMMAND_ACTIVE (commande locale non nulle, pas force mesurée),5 CYD_OK,6 CONFIG_OK,7 réservé zéro,8 DIRTY (RAM non sauvegardée),9 CAR_CALIBRATED,10 BENCH,11 FFB_LOCKED,12 ARM_ALLOWED ; autres 0. Validity bit0 CAR_STATE/FAULT,1 INPUT_AXES,2 FFB_COMMAND,3 BATTERY,4 LATERAL/YAW,5 RSSI,6 TELEMETRY_AGE,7 RTT,8 STEERING_PWM,9 ESC_PWM,10 IMU_AGE,11 CAR_ACCEL_CAP ; autres 0. Champs invalides selon sentinelles communes, axes/FFB/IMU=0 sans bit ; car_state=255 et car_fault=0 sans bit0. FFB command value 0 si interdit, même si affichage invalide. Les réglages sont ceux du maître confirmés (pas valeurs fictives). Révision active change à toute modification effective, saved_revision correspond au dernier commit NVS ; DIRTY explicite, ne pas déduire d'un compteur après reboot. Snapshot complet, aucun UI_CONFIG séparé susceptible d'être désynchronisé. Émettre 20 Hz cible (10–20 Hz), en priorité sur DIAG, pas de blocage. Défaut prioritaire, aucun ancien ARMED affiché si distant invalide.
Extension v4 : expo et progressivité doivent respecter bornes/grilles ID13/14 ; ffb_preference 0/1 ; operating_mode 0 NORMAL, 1 DEGRADED_CYD ; live_adjustment_flags bits 0 hausse gain qualifiée, 1 transition profil cible qualifiée, 2 luminosité qualifiée, 3 indicateur indépendant qualifié, autres zéro. En DEGRADED_CYD, FFB_ENABLED/COMMAND_ACTIVE et CYD_OK sont zéro si CYD invalide, FFB autorisation/commande zéro, aucun réglage actif (bits 0..2 zéro), bit3 indicateur qualifié requis ; CYD_INVALID actif reste visible tant que panne présente. Retour CYD ne réactive pas FFB ni mode NORMAL avant SELECT. Ne pas rejeter un snapshot dégradé dont CYD_OK devient vrai après rendu sain : le mode reste dégradé, faute active disparaît seulement si réellement saine. Champs mode/préférence distincts des flags d'autorisation.

**Extension CAL_IMU (page=5, subpage=5).** Les 16 octets ajoutés sont à zéro sauf projection d'un statut radio frais, accepté et corrélé. `imu_cal_phase=0` implique les 15 autres octets à zéro : absence de statut, jamais « record invalide ». Inversement, phase non nulle exige `transaction` et `request` non nuls, la même table §3.1 avec `calibration_step` comme `step`, et `imu_cal_valid` strictement égal à `record_flags & 1` (validité du record, pas succès de la transaction). Les motifs IMU et les `reason` de sécurité restent indépendants.

| Situation | step/total | Extension |
|---|---|---|
| Hors CAL_IMU | Historique, 0/0 ou assistant local | Zéro |
| CAL_IMU, instruction locale avant ACK ou statut périmé | 1..10/10 si assistant, sinon 0/0 | Zéro ; attente ou liaison perdue/résultat inconnu, aucune progression inventée |
| CAL_IMU, statut frais d'assistant | step radio 1..10 / 10 | Projection exacte du statut accepté |
| CAL_IMU, consultation QUERY hors service | 0/0 | RECORD_STATUS ou ERROR step=0 si frais, sinon zéro ; pas d'entrée service |

Même borne locale S <300 ms pour consultation ponctuelle, effacement à >=300 ms, sortie de CAL_IMU ou changement de tuple/epoch ; ne pas recycler un statut dans une autre transaction. Afficher validité actuelle seulement pour RECORD_STATUS, « inconnue » en absence de réponse concluante ; ne jamais déduire succès de SAVE de flags/révision. `edit_param=0`, `candidate=0` pour CAL_IMU ; service ou résultat en attente de sortie : pas de flags ARM_ALLOWED, BENCH, FFB_ENABLED ni FFB_COMMAND_ACTIVE, `ffb_permille=0`. L'overlay de défaut reste prioritaire sauf FAILSAFE initial réparable explicitement affiché comme tel, sans modifier état ni masques. Un SNAPSHOT sans données IMU de service reste un SNAPSHOT valide s'il satisfait ces règles ; il ne rend pas sain le lien radio.

### DIAG (payload 40 octets, total 68)

snapshot_seq u32, diag_validity u16, buttons u32, raw_steering i32, raw_accel i32, raw_brake i32, station_version u32, car_version u32, cyd_version u32, raw_report_id u8, raw_report_len u8, raw_report_crc u16, reserved u16=0. Version firmware = major<<24 | minor<<16 | patch (u16) ; valeur 0 inconnue si bit invalide. diag_validity bits 0 buttons,1 raw axes,2 station version,3 car version,4 CYD version,5 report metadata ; autres 0 ; champs invalides 0. Buttons sont les bits logiques ci-dessous, pas masques HID. Raw axes = entiers du parseur DEV-06 avec plage/provenance documentée ; report CRC = CRC des octets bruts, len <=255 si supporté ; capture complète via logs USB et pas via CYD. DIAG optionnel 5 Hz max sur sous-page concernée, lié à un snapshot effectivement reçu du même boot/epoch ; ne pas fusionner avec une autre révision/page, invalider à 500 ms ou sortie de sous-page. Versions station/car/CYD dérivées des builds locaux, de TELEMETRY et UI_STATUS ; elles peuvent être indisponibles : les afficher -- plutôt que supposer. Les diagnostics complets restent accessibles via USB-UART local selon [diagnostics.md](diagnostics.md) et [log-format.md](log-format.md), distincts des liens de production v5 ; aucune commande de maintenance locale sur UART CYD ou radio (seule exception distante : assistant IMU passif §3.1–3.2).

## 5. Événements et interfaces natives (pas de layout mémoire wire)

Types C++17 dans components/contracts, codecs séparés components/wire. Interfaces minimales (noms normatifs, pas de dépendance IDF) :
- WheelInput {valid, received_ms, steering_permille:i16, accelerator_permille:u16, brake_permille:u16, buttons:u32, raw_axes_valid, raw_axes:i32[3]}. bits logiques 0 GT,1 SELECT,2 START,3 LEFT_PADDLE,4 RIGHT_PADDLE (palettes diagnostic uniquement, sans action de conduite),5 SQUARE,6 CIRCLE,7 TRIANGLE,8 ENTER,9 DPAD_LEFT,10 DPAD_RIGHT,11 DPAD_UP,12 DPAD_DOWN,13 CROSS,14 PLUS,15 MINUS,16 PS ; autres 0. Encodeur molette : événement distinct ROTARY_DELTA i16 signé (+ horaire), pas bit maintenu. Event {kind PRESS/RELEASE/ROTARY_DELTA, button_id, delta, at_ms, input_epoch}; ordre acquisition, évènements critiques issus du niveau courant et edges, pas seulement file d'évènements. Reconnexion nouveau input_epoch, relâchement START obligatoire ; débordement/perte évènement sécurité invalide input. Codes HID réels restent DEV-06/08.
- ImuSample {valid, sampled_ms, ax_m_s2, ay_m_s2, az_m_s2, gx_rad_s, gy_rad_s, gz_rad_s} floats finis internes seulement. Véhicule propriétaire du biais, repère, compensation gravité et anti-alias avant 50 Hz ; station propriétaire filtres d'effet et dérivée volant ; pas de deuxième estimation attitude. Saturation/invalide -> invalid, aucun NaN sur wire. Fréquences, seuils, anti-alias, compensation gravité et filtres définis dans [force-feedback.md](force-feedback.md) et config/parameters.json/ffb_model. IMU locale sans nouvelle donnée >=15 ms, imu_age_ms transmis >=30 ms ou invalide -> IMU_INVALID, même si FFB OFF ; choix à qualifier DEV-10/21 sans relâcher sécurité.
- SafetyInput {now_ms, wheel, local_fault, remote_state_valid, remote_state, remote_fault, link_health, ui_health, config_valid, local_stop_clear, operating_mode, active_fault_mask, latched_fault_mask, indicator_qualified, indicator_healthy, ps_level, ps_event, ffb_preference, ffb_marker_verified, ffb_locked, ffb_qualified} ; états de santé détaillés, timers, niveaux et événements critiques, phase d'armement, causes actives/latched et autorisations doivent être disponibles au module pur selon safety-matrix.md (pas de booléen santé global seul); SafetyOutput {state, operating_mode, fault_mask, blocking_fault_mask, reason, request_arm, request_stop, request_disarm, run_allowed, ffb_allowed}. Fonction pure avec état explicite, horloge injectée ; module sécurité seul autorise sorties, STOP niveau/événement prioritaire sur navigation.
- ActuatorCommand {run_allowed, steering_permille, accelerator_permille, brake_permille}; ActuatorFeedback {pwm_valid bits, steering_pwm_us, esc_pwm_us, fault_mask}; backend voiture impose plafonds calibrés et défaut sûr indépendamment. Aucun PWM brut radio.
- FfbInput {now_ms, wheel, imu, settings, allowed}; FfbOutput {command_permille, valid, saturated, stop_requested}; commande normalisée bornée par cap*gain/100 ; modèle v1, dt valide 1–30 ms, hausse de magnitude limitée, baisse immédiate/clamp final, arrêt hors slew. FfbInput doit fournir âge RX local et imu_age_ms transmis, validités indépendantes et état du modèle ; aucun calcul de délai par soustraction d'horloges distantes. stop_requested sur erreur est traité par sécurité, qui retire allowed et latch la faute avant tout nouveau calcul actif. Unique writer, aucune ancienne force en file après STOP. Transport failure invalide santé ; l'arrêt physique 24 V reste indispensable si USB ne répond plus. USB santé distincte de mouvement : absence d'événement n'est pas preuve de perte, mais état transfert/connexion/driver doit démontrer santé selon DEV-05/08 ; sinon aucun ARM.
- UiModel = SNAPSHOT typé ; UI reçoit copies immuables, aucun accès actionneur. Menus produisent uniquement intention locale de réglage, jamais ARM depuis Enter. Faults et niveaux critiques évalués avant événements UI.

### 5.1 Complément natif B1 — observations d'admission et confirmation ARM

Ce complément précise §5 sans changer un octet radio/UART. `WheelInput.input_epoch`
porte la même identité que `Event.input_epoch`. Les DTO de `types.hpp` ajoutent :

- `AdmissionContext {valid, page:Page, edit_active}` dans `SafetyInput.admission`.
  DEV-15 produit une copie cohérente du contexte station à chaque évaluation,
  après prise en compte des arrêts prioritaires. `Page::Unknown` et `valid=false`
  sont les défauts. `edit_active` signifie édition ouverte, même propre : ni DIRTY,
  ni commit_busy, ni calibration_active ne le remplacent. Contexte absent/invalide
  interdit ARM ; en NORMAL seule Conduite convient, selon §3/8 en mode dégradé.
- `SessionIdentity {valid, station_nonce, car_epoch}` est produit par DEV-12 ;
  valid exige session établie et les deux nonces non nuls. `SafetyInput.session`
  désigne le tuple courant, pas celui du dernier paquet quelconque.
- `ArmRequestIdentity {valid, session, input_epoch, sent_ms, arm_seq}` est le
  retour DEV-12 d'émission effective de l'unique COMMAND ARM. `SafetyInput.arm_request`
  le fournit ; DEV-04 le mémorise dans `SafetyState.arm_request` pour l'attente
  courante, sans glisser l'échéance. Cela remplace les anciens champs isolés
  `SafetyState.arm_sent_ms/arm_seq`. Une intention `request_arm` ne prouve pas
  une émission. Refus/échec TX ne crée aucune identité valide ni ARM différé.
- `ArmConfirmation {valid, session, input_epoch, arm_seq, arm_sent_ms,
  telemetry_seq, ack_seq, ack_sent_ms, received_ms, ack_kind}` est produit par
  DEV-12 dans la même observation que remote_state/remote_fault et leurs validités.
  `valid` atteste une TELEMETRY acceptée (intégrité, tuple, séquence et ACK selon §3),
  jamais une permission RUN. `ArmAckKind::None` distingue notamment ACK pré-ARM ;
  `Arm` atteste ACK de cet ARM réellement envoyé ; `PostArmNeutral` atteste ACK
  d'une COMMAND neutre postérieure, sans ARM/RUN/STOP/DISARM, vérifiée dans
  l'historique TX du même tuple et de la même demande. Une comparaison numérique
  ACK >= ARM seule n'est pas cette preuve ; ordre modulo et présence dans
  l'historique sont obligatoires. Tous les temps sont locaux station.

DEV-04 décide seul : identité de demande (tuple, epoch d'entrée, séquence ET
instant d'émission) identique à l'attente mémorisée, remote_state valide ARMED,
preuve `Arm` ou `PostArmNeutral`, âges RX et TX ACK <150 ms et attente depuis
sent_ms <150 ms, avec tous les autres interverrouillages. L'expiration inclusive
précède la nouvelle donnée (§3). Les Health génériques ne remplacent pas cette
corrélation. DEV-12 ne choisit ni page, ni politique d'armement, ni autorisation.

DEV-05/06 renouvelle l'epoch au detach/reset/réénumération, invalide WheelInput,
purge niveaux/edges et événements en attente sur défaut/perte critique, puis
publie uniquement des données du nouvel epoch. DEV-04 mémorise `input_epoch` avec
`input_epoch_valid` dans SafetyState : changement ou entrée invalide remet les
suivis de neutre/maintien et releases à zéro, impose START relâché et invalide
attente/preuve ARM. Ne pas réutiliser un epoch tant que des observations anciennes
peuvent survivre ; zéro seul n'est pas une preuve de validité.

DEV-12 invalide demande, confirmation et historique sur renouvellement/perte du
tuple, STOP/SELECT/défaut, abandon ou échéance ARM ; nouvelle demande remplace
l'ancienne preuve. Confirmation périmée ou état distant non valide : `valid=false`,
`ack_kind=None` ; aucune conservation d'un succès ancien. Contexte UI invalidé à
la perte de son producteur, actualisé à chaque changement page/édition ; pas de
timeout UI inventé pour le contexte local. L'assemblage station doit publier une
copie cohérente avant chaque appel pur, jamais mélanger epochs/demandes/paquets.

Scénarios de représentation dans `tests/native/contracts_test.cpp` : défauts
invalides ; Conduite/Système à santé égale ; édition propre ouverte/fermée ;
epoch 7/8 ; ACK pré-ARM/ARM/neutre postérieur ; mauvais tuple, ancienne demande,
ancien epoch et preuve invalidée. Ils prouvent la distinction des observations,
pas les transitions ou sorties de la future machine DEV-04, qui restent à tester.

## 6. Configuration et persistance

**Validité USB (OPEN-03).** `USB_OK` requiert identité/interface et descripteur supportés, configuration et décodage valides, transfert/backend sains dans l'epoch courant et preuve d'actualité des axes et niveaux critiques. Pas de preuve à partir d'un heartbeat de tâche, d'un simple « connecté », ou de valeurs anciennes répétées. En périphérique événementiel, l'inactivité ne prouve ni défaut ni santé : exiger une preuve de transport et d'état indépendante du mouvement (DEV-05/06/08), sans inventer de timeout de rapports immobiles. Detach, reset/réénumération, rapport incompatible, panne du backend, données non démontrables ou débordement critique → `USB_INVALID`, axes non valides et zéro sur SNAPSHOT, aucune activation et arrêt si actif. Purger niveaux/edges et force en attente ; nouvelle epoch et START relâché avant toute demande. Une panne du transport FFB reste bloquante même préférence OFF ; aucune garantie d'arrêt effectif par USB en cas de perte du lien.

Registre normatif des paramètres : [config/parameters.json](../config/parameters.json), sémantique et règles de modification [parameters.md](parameters.md). IDs 1–12 stables, ID11 préférence persistée (sémantique v4), IDs 13/14 ajoutés ; valeurs initiales de conception, à valider. Les constantes de sécurité ne sont jamais modifiables par NVS ou UI.

| Param ID u16 | Unité / limites contractuelles | Propriétaire |
|---:|---|---|
| 1 gain | % 0..100, défaut 30, pas 5 | station |
| 2 profil | 0..2 | station |
| 3 limite accélération | % 0..20, pas 5, défaut plafond 20 sous réserve calibration | station (limite effective), voiture plafond local <=20 |
| 4 luminosité | % 0..100, pas 10 ; défaut 80 ; 0 = minimum lisible qualifié, pas extinction | station |
| 5..9 center/damping/lateral/yaw/road | % 0..100, pas 5 ; conversion linéaire selon parameters.md ; modèle point 6 | station |
| 10 plage volant | degrés 180..900 uniquement si supporté/validé, 270 proposé, pas 30 et choix supportés/qualifiés uniquement | station |
| 11 Préférence FFB | bool 0/1, sauvegarde désarmée ; autorisation volatile distincte | station |
| 12 FFB cap | millièmes 0..150 ; 50 initial, >50 uniquement avec validation documentée | station, service banc, pas hausse UI ordinaire |

| 13 expo direction | % 0..70, défaut 35, pas 5, désarmé | station |
| 14 progressivité accél. | % 0..100, défaut 50, pas 5, désarmé | station |

IDs inconnus, dont 15, rejetés. Pas de réglage de sécurité désactivable. Station limite accelerator radio = formule entière de progressivité v4 (driving-v4.md), donc <=200 ; véhicule applique en plus min(accelerator, local_accel_cap_pct*10), plafonds locaux valides nécessaires. UI indique limite station et cap voiture si valide, pas de configuration distante de ces limites. Servo/ESC, cap local et appairage restent locaux par diagnostic ; calibration IMU seule relève de §3. Calibration volant/pédales via CYD selon [calibration.md](calibration.md) (service isolé, FFB OFF, aucune RUN).

Contrôles structurels B2 de la référence hors produit : `wheel_range_deg` respecte
180..900 et min+n*30 ; `ffb_cap_permille` respecte 0..150 et min+n*5 (ID12).
En `ui_mode=EDIT`, ID connu 1..14 et candidat sur sa plage/grille ; dans les autres
modes, dont VIEW, `edit_param=candidate=0`. Les témoins positifs des IDs hérités
ne donnent aucune permission d'édition : disponibilité sur la page, accès service
ID10/12, confirmation ID11, état, choix volant supportés et qualification du cap
>50 restent à vérifier par le propriétaire applicatif (DEV-14/15), impossibles à
prouver à partir de ces seuls octets. CAL_IMU interdit toujours l'édition.

`edit_param` doit désigner un ID éditable dans le contexte ; `candidate` doit respecter unité, bornes, grille et choix supportés du registre. Hors édition : `edit_param=candidate=0`. Aucun clamp silencieux d'un candidat invalide. Refuser édition/action incompatible avec l'état (NOT_DISARMED/EDIT_ACTIVE), ID/choix non supporté (UNSUPPORTED), hors borne/grille (OUT_OF_RANGE), transition/commit en cours (BUSY), FFB non autorisable (FFB_LOCKED), échec de sauvegarde (SAVE_FAILED). Station seule valide avant changement RAM, jamais le CYD. Armé NORMAL : Conduite, Rapides et Télémétrie seules ; baisse gain immédiate, hausse qualifiée au plus un pas/250 ms sans report, profil/luminosité seulement qualifiés, pas d'autre modification ni écriture. En DEGRADED_CYD pas d'édition. DIRTY ou SAVE_FAILED non résolu bloque ARM, même après retour au menu ; pas d'ARM différé à la fin du commit.

NVS par propriétaire : formats binaires de calibration v1 et invalidation persistante définis dans calibration.md ; record ordinaire schéma 2 versionné (schema_version, payload_len, revision, payload canonique, CRC), deux slots A/B et commit atomique relu. Dernier record committé valide, ordre modulo sans ambiguïté ; coupure avant commit conserve ancien valide ; corruption/incompatibilité critique sans record valide bloque ARM. Calibration, cap autorisé et provisioning séparés ; aucun profil ne modifie les plafonds ni calibration. Valeurs usine jamais armées sans validation. Préférence FFB persistée ID11, autorisation FFB/RUN/ARM/mode jamais persistés ; au boot aucune force, marqueur non clôturé ou ambigu verrouille FFB. Carré OFF immédiat et préférence RAM OFF ; après FAILSAFE/coupure acquittement explicite désarmé. Préférence ON seule ne produit aucun couple : ARM neuf confirmé, qualification et marqueur durable relu requis. Hausse gain/profil/luminosité armé NORMAL uniquement qualifiés ; aucun autre réglage armé, aucune écriture flash armée. Enter autosave désarmé, molette directe après 750 ms, confirmation post-SELECT sain pour modifications armées ; jamais d'autosave après défaut sans résolution explicite. STOP annule brouillon et ne restaure aucune borne plus élevée. ARM bloqué pendant commit/calibration, échec critique CONFIG_INVALID. Voir parameters.md, driving-v4.md et driving-profiles.md ; les courbes globales ID13/14 s'appliquent côté station et les cinq coefficients FFB restent dans les profils. Aucun changement de cap ou des records de calibration.

## 7. Inventaire v4 — régressions uniquement

Référence historique au commit `001fc7bf4bd4a2c882d281ab4c40ed95c8b97930` : ancien `docs/contracts.md` blob `e15a083a92ba14f44fa383ed207e63a59d8f3b56` ; [fixtures v4](../tests/fixtures/contracts/v4.json) blob `2b778dec0a6427c1d136b4323c76f9b6ab7ce371`, SHA-256 `be00714027c5a8f0a60514200474b06139b7aebf6a05ef07dfda3e1937de00dd`. Elles conservent 41 vecteurs (17 acceptés, 24 refusés), SNAPSHOT payload 81 / décodé 109 et l'incompatibilité v1/v2/v3 historique. Comparer les octets au blob, jamais régénérer les données v4 pour le codec v5. Référence : `node tools/reference/wire_v4_reference.mjs` (41 vecteurs et 16 mutations sémantiques).

Régressions à conserver : 14 IDs ; aucune palette à maintenir ; bit0 COMMAND, bit2 FaultMask, Reason=2 et bit7 SNAPSHOT réservés même avec CRC valide ; aucun reverse. Conserver masques actifs/historiques/bloquants distincts, mode et qualification de l'indicateur, préférence et marqueur durable séparés, courbes i64 avant multiplication, neutralité pré-courbe, blend 500 ms et limite de hausse 0,05/s avant quantification, qualification par configuration, trois pages armées, persistance du record ordinaire complet schéma 2. Références historiques : [conduite v4](driving-v4.md) blob `95eb36cf6df6db9bac03e5d2325f20d8c6dd036d` et [correctifs d'audit](audit-corrections-v4.md) blob `d7fe3bc78ebb580d0003e479f63089e13857a0d0` au même commit ; oracles `qcm_curves_reference.mjs`, `v4_policy_reference.mjs`, `audit_consistency.mjs`, `system_v4_reference.mjs` dans `tools/reference/`.

## 8. Règles v4 transverses

[Arbitrages approuvés](driving-v4.md) : qualification des réglages live, transition profil 500 ms, courbes globales, frein proportionnel qualifié, PS 2 s et mode dégradé, préférence FFB persistée et marqueur avant ARM, autosave désarmé. SafetyInput doit distinguer operating_mode, active/latched/blocking masks, indicateur qualifié et demande PS ; SafetyOutput conserve les défauts actifs visibles. Aucune nouvelle autorisation radio. Le stockage ordinaire schéma 2 contient les 14 paramètres selon scopes (pas de cap/calibration dans record ordinaire), préférence et courbes ; marqueur de session séparé durable et relu, absence ambiguë = verrouillage FFB. Toutes les valeurs et règles numériques dans config/parameters.json. Aucune force en BOOT/DISARMED/ARM_PENDING/FAILSAFE/DEGRADED_CYD.

Seule exception au masque bloquant : `active_fault_mask & ~CYD_INVALID` en DEGRADED_CYD explicitement acquis et indicateur qualifié/sain, jamais pour l'assistant IMU ; défauts actifs et latched restent observables. STOP/faute avant SELECT, puis Carré avant START/édition. Si STOP et DISARM radio coexistent, STOP gagne ; contrôle d'intégrité/session obligatoire même pour l'arrêt. Confirmation d'ARM exige ACK de l'ARM **ou d'une COMMAND neutre postérieure dans l'historique TX**, TELEMETRY ARMED fraîche du tuple courant et attente non expirée. V ne libère les sorties qu'au premier RUN valide après ARM local, jamais sur STATUS IMU, ACK seul ou session restaurée.

FFB : persister la préférence (ID11), jamais l'autorisation. Pour ARM avec intention de FFB, écrire et relire le marqueur désarmé **avant** envoi ARM ; échec/ambiguïté interdit cet ARM, jamais d'ARM différé. Zéro immédiat sur OFF/arrêt/défaut, verrou après OFF/défaut ; conserver le marqueur après défaut/STOP. Après SELECT normal confirmé, FFB zéro et préférence committée relue, clôturer le marqueur et vérifier la clôture ; une coupure intermédiaire laisse le verrou. Au boot, marqueur présent ou état ambigu → FFB OFF verrouillé ; acquittement explicite désarmé et commit vérifié avant de préparer à nouveau le FFB. Préférence ON seule ne donne aucune force ; nouvel ARM confirmé, santé et qualification restent nécessaires. Le verrou FFB ne transforme pas l'option OFF en interverrouillage traction ; panne de transport FFB reste bloquante.

## 9. Arbitrages documentés et portes

DEV-01 intégré : `001fc7bf4bd4a2c882d281ab4c40ed95c8b97930` (PR #7), arbre identique au SHA validé `74860c4dff601c03f8b1a0a10b723bae5d4ca451`. DEC-12 blob `df29886c0628dde7d12360b4de2fa8d8612291db`, spécification IMU blob `2b755e8365a37463250b45a6a4ef93192b2b75d6` à cette base. Audit parent : [DEV-02-arbitrages-v5.md](reviews/DEV-02-arbitrages-v5.md) au commit `68cee5a419931fead6333f58ec1141763b6a53e0`. Les choix candidats suivants restent soumis à la revue indépendante :

| Arbitrage | Texte candidat | Ancrage |
|---|---|---|
| ARM_PENDING/RUN et STOP/DISARM | Confirmation applicative avant RUN, arrêt sans ACK, priorité STOP et renouvellement de session | §3 ; base `001fc7b` et matrice sécurité |
| Préférence et coupure | ID11 durable, autorisation volatile, marqueur vérifié et fermeture ordonnée, latch après OFF/défaut/coupure incertaine | §6/8 ; DEC-10, audit v4 |
| Validité UART (A) | Miroir du bit record valide ; phase 0 distincte de record invalide | §4 ; audit `68cee5a` A |
| QUERY sans service (B) | CAL_IMU 0/0, statut ponctuel <300 ms, pas de preuve du commit perdu | §3.1/4 ; audit `68cee5a` B |
| Combinaisons et cycle STATUS (C) | Table phase/step/reason/progress/faces, déduplication et résultat bornés au tuple, ACK de conduite séparé | §3.1 ; audit `68cee5a` C |
| Critères d'acquisition IMU | Stabilité et séparation des faces, fenêtre gyro indépendante, lacet signé avec gardes de rampe, d'amplitude, de durée et de mouvement transverse ; aucun changement wire ou record | [Baseline de conception v1](imu-calibration-baseline-v1.md), autorisée par Romain et relue `VALIDATION_OK` par Jean Vérif pour ce périmètre au SHA `3add9e8d3447a8de0309bdda941245523a4de7b9` ; qualification DEV-21 |

**Livraison S0 candidate :** [types/interfaces C++17 et record ordinaire V2](../components/contracts/README.md), [vecteurs v5 indépendants](../tests/fixtures/contracts/v5.json), [matrice par niveau](reviews/DEV-02-matrice-imuc.md) et [commandes/preuves](reviews/DEV-02-candidat-s0.md). L'arbitrage numérique de conception est levé ; la baseline n'est ni qualification physique ni revue du candidat assemblé. Les renvois historiques `protocol.md` / `dashboard.md` / `calibration.md` sont explicitement subordonnés à la cible v5 ; `imu-calibration-cyd.md` §4 reprend maintenant QUERY 0/0, phase0 et miroir de validité. Revue indépendante encore requise sur l'assemblage exact, dont représentation ordinaire V2 et domaines d'interface. Les codecs wire/records, les machines de session/sécurité/service, le stockage et le rendu de production sont aux tickets aval ; leurs essais restent SKIP, pas des PASS dérivés des références hôte. Les builds firmware et la CI distante du candidat restent à produire (SDK et daemon Docker indisponibles sur cet hôte). Aucun gel, intégration ou S1 autorisé ici ; DEV-08/21/23 et revue DEV-22 restent obligatoires.
