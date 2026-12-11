# Format des journaux — JSONL v1

Point 10, spécification à revoir DEV-02/19. UTF-8 ASCII pour les champs machine, un objet JSON par LF, 1024 octets maximum LF compris, pas de NaN/Infinity, clés uniques, types stables. Aucun secret, token, MAC, numéro de série USB, dump mémoire, identifiant personnel. Raw HID uniquement rapports explicitement capturés en service, pas descripteurs de chaînes privées. Ne pas loguer les commandes de provisioning ni l'entrée console brute. Les captures externes sont filtrées avant partage.

## Enveloppe

Chaque ligne : schema=1, kind ("log" ou "response"), node ("station","car","cyd"), boot_id (16 hex pseudonyme local non nul), local_ms (u32), seq (u32 compteur de lignes produites modulo), provenance ("synthetic","replay","hil","live"), event (enum ci-dessous), data (objet). req_id u32 non nul pour response ordinaire, null pour STOP ; status OK/ERR/BUSY et code selon diagnostics.md. Aucune réponse assimilée à preuve de mesure. Seule exception au champ token interdit : réponse transitoire bench prepare directement à la console locale, exclue de tout log, capture et export ; le token n'est jamais conservé ni rejoué. Chaque run a un manifeste séparé : run_id, provenance, SHA code/fixtures ou null, config_digest, seed (simu uniquement), matériel/révision anonymisés, instrument si HIL, unités, date UTC de collecte, pertes de log. t_sim_us entier non négatif seulement synthetic/replay si disponible ; aucun calcul de temps distant à partir de local_ms. Un reboot change boot_id, séquences et timestamps repartent, ne pas concaténer en un temps continu sans provenance.

Types data : entier signé/non signé suivant contracts.md, bool JSON, valeur inconnue null (pas sentinelle wire exportée). Unités dans noms, aucune force en N·m ni vitesse inventée. CRC/COBS/codec déjà défini pour les liens internes : console distincte, JSONL n'est jamais reçu comme commande radio/UART. Session_id pseudonyme par boot (ordinal local), pas nonce brut, corrélation inter-nœuds via instrumentation ou manifeste d'essai, pas clé.

| event | Champs data minimaux |
|---|---|
| boot | target, firmware_version, reset_cause, flash_bytes, psram_bytes, config_valid |
| state | local_state, remote_state (null inconnu), fault_mask, reason, mode, run_allowed, ffb_allowed |
| fault | fault_mask, reason, active_mask, latched_mask, source |
| hid | valid, input_epoch, raw_steering, raw_accel, raw_brake, steering_permille, accel_permille, brake_permille, buttons, report_id, report_len |
| imu | valid, age_ms, ax_cms2, ay_cms2, az_cms2, gx_ddeg_s, gy_ddeg_s, gz_ddeg_s, fifo_overruns |
| radio | session_id, tx_seq, rx_seq, ack_seq, rx_age_ms, ack_age_ms, rtt_ms, rssi_dbm, accepted, dropped, rejected, reject_reason |
| pwm | run_allowed, steering_pwm_us, esc_pwm_us, nc_clear, local_cap_pct, source ("logical_command" ou "inhibited") |
| ffb | allowed, command_permille, cap_permille, gain_pct, center_millionths, damping_millionths, lateral_millionths, yaw_millionths, road_millionths, dynamic_millionths, activity_permille, freshness_permille, saturated, stop_requested |
| ui | snapshot_seq, rendered_seq, render_counter, snapshot_age_ms, render_age_ms, available, driver_fault |
| config | record_kind, revision, valid, marker_present, operation, result |
| health | loop_us, max_loop_us, heap_free_bytes, stack_min_bytes, queue_depth, log_dropped_total |
| bench | phase, actuator, preset, lease_remaining_ms, result (aucun token) |
| capture | channel, duration_ms, sample_count, dropped_count, result |
| response | data object ou null, status et code au niveau enveloppe |

Tous les champs non disponibles null ; pour valid=false, mesures liées invalides null, pas données de dernière valeur présentées actuelles. pwm est consigne, pas mesure. Pour FFB OFF, command_permille=0, stop_requested indique demande, pas confirmation physique. Les mesures scope/multimètre sont dans preuves HIL séparées, pas intégrées artificiellement au log live. Pour radio reject_reason enum CRC,LENGTH,VERSION,PAIR,TUPLE,SEQ,ACK,AGE,FLAGS,QUEUE,OTHER ou null ; aucun paquet brut contenant des secrets.

## Débit et sécurité

Proposition : événements boot/state/fault/bench/response immédiatement mis en file prioritaire bornée ; health et radio agrégés 1 Hz, hid/imu/pwm/ffb/ui agrégés ou dernier état 5 Hz max en exploitation. Aucun printf bloquant, aucune allocation dynamique dans chemins critiques, pas de journalisation en ISR/callback radio. Capture service 1..10 s, échantillonnage ciblé et buffer borné ; ne pas promettre capture intégrale 208 Hz sur UART 115200. Débit série théorique 11520 octets/s en 8N1 ; budget ordinaire <=6000 octets/s, capture <=8000 octets/s total, priorité sécurité hors log. Si saturation, abandonner détails, compter log_dropped_total et publier résumé lorsque possible. Les événements critiques ne doivent pas être perdus dans la machine sécurité même si leur log est perdu. Aucun write de log ne renouvelle un lease. DEV-19/18 mesure heap/latence et dimensionne files ; chiffres de budget proposés, pas mesure.

## Analyse et rejeu

JSONL canonique d'entrée ; export CSV dérivé par type, colonnes unités explicites, null vide, ne pas fusionner les horloges. Validation stricte des lignes, signaler numéros invalides ; ne pas masquer trous seq/boot ni ignorer CRC en entrée réelle. Rejeu des données synthétiques ou capturées via modèle C++ natif DEV-19, jamais envoyer sur radio ou actionneur. p50/p95/p99 nearest-rank (tri, rang ceil(p*n), 1-indexé), n et fenêtre indiqués, n=0 -> null. RTT depuis TX local ACK accepté et nouveau ; ne pas confondre avec délai capteur->FFB. Taux de pertes : préciser dénominateur, sens, intervalle, distinguer compteurs radio, drops de capture/log et rejets ; pas de taux calculé si dénominateur inconnu. Rapports PASS/FAIL/SKIP, SHA, provenance, configuration et preuves. Aucun PASS matériel sans mesures.

Fixtures de format dans tests/fixtures/diagnostics/v1.json ; exemple synthétique et référence parser/lease non embarquée. DEV-19 finalise schéma machine/outil replay, compatibilité versionnée et tests ; aucun firmware compilé ici.

## Complément v4
Événement state : operating_mode NORMAL/DEGRADED_CYD, active_mask, blocking_mask, indicator_qualified, indicator_healthy ; FFB : ffb_preference, locked, session_marker_present, live_gain_qualified, profile_transition_active, blend_elapsed_ms ; config : steering_expo_pct, accel_progress_pct, preference et marker operation ; PWM : mode frein local, toujours consigne. Champs bool/entiers/null si inconnus, pas de secrets. Les valeurs d'extension sont requises pour traces v4 et absentes dans traces historiques v1-v3 ; distinguer manifest contract_version. Pas de fausse mesure d'indication ou d'arrêt.
