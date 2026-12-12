# DEV-12 — transport radio v5 strict

Implémentation locale, **pas de qualification RF, de firmware de conduite ni de GO matériel**. Base d'intégration DEV-03 : `0c07839b01ecfdb5efaaa8b7c663ae4340fd8c28`. Contrats inchangés : [contracts.md §§1/3/5.1](../../docs/contracts.md). La v4 reste historique, refusée en production.

## Frontières et propriété

- `Session` est un objet mono-propriétaire, dans la tâche radio ; `tick(now_ms)` doit tourner même sans RX. Horloge monotone locale u32, intervalles <2^31 ms. Ni mutex applicatif, allocation, NVS, actionneur, log bloquant, attente d'ACK ou retransmission de mouvement.
- `Backend` injecte l'émission bornée, la disponibilité du pair chiffré et le générateur de nonce. Le backend IDF utilise `esp_fill_random` uniquement après activation Wi-Fi et attestation locale de qualification de l'entropie. Échec, zéro ou répétition immédiate du nonce local : aucune nouvelle session. Un backend de test ne constitue pas une source d'entropie réelle.
- La machine HELLO/OFFER/CONFIRM ne donne aucune autorisation motrice. Côté voiture, fournir le vrai `Telemetry` et `set_outputs_safe(true)` **seulement** depuis la sécurité locale avant l'offre/confirmation. Défaut : BOOT, sorties sûres non attestées. Défauts persistants et FAILSAFE restent visibles, pas convertis en DISARMED.
- `begin()` démarre explicitement une tentative station ; HELLO cible 100 ms, offre voiture au plus 500 ms, doublons sans prolongation. Confirmation perdue/tentative expirée : appeler de nouveau `begin()` dans le contexte sûr de reconnexion, jamais renvoyer ARM. Aucun message IMU ne crée une session.
- Aucun code n'initialise le Wi-Fi depuis `main`, ne flashe ou ne commande une sortie. Les trois applications restent les fondations DEV-01. Le composant est compilé par leur découverte CMake, pas instancié au démarrage ; il n'est pas à démarrer sur le CYD.

## Admission et informations pour DEV-13/18

1. `EspNowBackend::poll(session, now)` : vérifie configuration chiffrée, défaut TX et overflow ; une perte invalide la session et purge RX. Puis expiration **avant** admission, au plus huit copies RX par appel.
2. Admission : pair/destination autorisés, codec v5 strict, tuple actif, séquence strictement nouvelle modulo, ACK présent/réel dans l'historique TX 64 et âge local `<120 ms` voiture, `<150 ms` station. ACK futur, régressant, évincé, visant IMU/OFFER, version1–4, CRC/longueur/flags/réserves invalides : pas de rafraîchissement. Les horodatages du callback sont conservés ; un séjour dans la file ne rajeunit pas une donnée. Un ACK ne peut viser une émission postérieure à sa réception locale.
3. Chaque sens partage la séquence conduite/IMU. `0xffffffff→0` permis ; compteur de distance RX et de nombre TX u64 empêche la réutilisation de la première séquence après un cycle complet. Historique, suivi ACK, B1 et compteurs d'admission/rejet repartent au nouveau tuple ; `RadioLog.session_id` est seulement un ordinal local non secret.
4. COMMAND ordinaire ne remplace que la dernière commande (`take_command`), jamais une FIFO de mouvement. **ARM/RUN sans ACK admissible ne sont pas livrés.** STOP et DISARM structurellement valides de tuple actif et séquence nouvelle sont livrés hors slot ordinaire (`take_stop` / `take_disarm`) même sans ACK ; STOP domine, tuple invalidé, dernier mouvement/service purgé. Ces événements sont des demandes logicielles, pas une preuve d'arrêt physique.
5. `observation(now)` donne une copie cohérente du tuple, télémétrie optionnelle complète, état/faute et validités, trois `Health`, identité d'émission ARM et preuve B1. Un retour distant périmé est UNKNOWN, jamais un ancien ARMED. ACK répété admissible : RX peut avancer, mais ni progression ACK ni RTT ne sont rafraîchis. RTT sur nouvel ACK = réception locale − instant TX local, pas latence capteur/FFB.
6. B1 : identité ARM créée uniquement si la soumission TX réussit, jamais sur une simple intention ou échec synchrone. L'acceptation asynchrone du SDK n'est pas une preuve RF : son callback d'échec invalide au prochain `poll`, aucune confirmation motrice avant TELEMETRY admissible. ACK ARM ou **neutre strict** post-ARM présent dans l'historique, lié à la demande/epoch d'entrée ; ACK pré-ARM ou commande non neutre ne donne pas cette preuve. La preuve expire, ne survit ni au tuple, ni à l'abandon, ni au changement d'epoch d'entrée (`input_epoch_changed`), ni au défaut/STOP/SELECT. ARM one-shot par tuple, attente station 150 ms inclusive.
7. `Session` ne remplace **pas DEV-04** : page, geste START, neutralité physique, config/IMU/USB/CYD, marqueur FFB, ARM/RUN et sorties restent décidés par les modules de sécurité/service. Côté voiture, traiter l'ARM admis immédiatement : si interlock refusé, `invalidate()` avant toute télémétrie d'acceptation ; ne jamais publier un ACK d'ARM refusé. Attente du premier RUN, délai 150 ms et sécurité des sorties sont à composer dans DEV-13. Tout défaut local actif imposant l'arrêt appelle `invalidate()` avant sortie ; timeout commande 120 ms reste autonome et prioritaire.

## Service IMU : transport uniquement

`send_service(ImuCalRequest/ImuCalStatus, now)` utilise les seuls nouveaux types autorisés, v5, ACK=0/absent. `take_service()` rend un `ServiceEnvelope` (trame admise et **received_ms local**). Dernière donnée seulement, effacement à l'invalidation ; pas de trame IMU dans l'historique ACK de conduite et dernier ACK conduite distinct de la séquence RX partagée. Aucun statut/requête IMU ne rafraîchit les délais 120/150 ms, ne confirme ARM ou ne fournit une permission.

`inhibit_driving(true)` avant service, puis maintien par le propriétaire ; le latch du tuple interdit ARM/RUN même si le booléen est ensuite relâché. Seul un nouveau tuple l'efface. Sur contradiction reçue, invalidation et arrêt. La lecture QUERY seule n'est pas une entrée automatique en service.

DEV-11/15/13/18 gardent la transaction : corrélation transaction/request/étape, déduplication d'effet, réponse `<300 ms`, fraîcheur statut `<300 ms`, retries identiques `>=100 ms` sans glissement de délai, états terminal/QUERY et délais 60/300 s. Les enveloppes/validités du transport ne sont **pas** des acquittements de transaction. Les flux neutres/TELEMETRY à 50 Hz doivent être émis en premier par l'ordonnanceur de composition ; service 10 Hz seulement après eux et sans TX en vol. Aucun nouveau scheduler ni double machine de calibration dans DEV-12.

## Adaptateur ESP-IDF 5.4.2 et provisioning local

1. Au banc isolé, traction déconnectée et sorties sûres attestées, provisionner hors dépôt, via une procédure **locale** distincte et revue, le MAC unicast partenaire, le canal fixe légal/mesuré et une PMK/LMK uniques au couple (16 octets chacune, différentes, non nulles). Aucun canal ni clé utilisable par défaut. Ne pas publier les MAC réels. Le composant ne sauvegarde ni n'exporte les clés et n'offre aucune commande réseau de provisioning/maintenance.
2. Le propriétaire initialise Wi-Fi STA, respecte le pays/canal légal, le fixe et le démarre ; aucun AP, scan, changement de canal ni BLE ici. Charger les clés depuis un stockage local hors Git, jamais depuis une fixture ou une constante source. `LocalPairing` exige attestations isolation/sorties/opérateur/entropie ; ce sont des prérequis locaux, pas des mesures produites par le transport.
3. Appeler une fois `EspNowBackend::start_local(config)` depuis la tâche d'initialisation exclusive. Refus si prérequis absents, MAC multicast/nulle/locale, canal non concordant, clés nulles/identiques ou erreur SDK. Configuration native `encrypt=true`, PMK explicite, pair STA unique, jamais broadcast. Échec après réservation : reboot local sûr requis, pas de reconfiguration à chaud. L'appelant efface son `LocalPairing`/ses buffers secrets après usage ; les copies transitoires LMK dans le composant sont effacées. Ne pas détruire/replacer l'instance ou reconfigurer le Wi-Fi/peer depuis un autre propriétaire.
4. L'instance IDF vit tout le boot en `DRAM_ATTR`, tampons inclus ; callbacks sérialisés Wi-Fi producteur, tâche radio unique consommateur. RX copie au plus 128 octets dans huit slots fixes, refuse pair inconnu/destination non locale et longueur invalide. Overflow lève un latch de perte hors file. TX : un seul en vol, copie SDK avant retour, pas d'attente de callback et aucun retry automatique. Erreur/busy => refus explicite et invalidation par `Session` ; erreur asynchrone => invalidation par `poll`.
5. L'API `esp_now_recv_info_t` ne fournit pas un bit CCMP vérifiable par paquet. Le rejet cryptographique RX dépend du SDK et du pair `encrypt=true`, contrôlé à l'initialisation et à chaque `poll`/TX ; le booléen du callback **n'est pas une preuve d'authentification**. Tests natifs : configuration/filtrage/copies/rejets seulement. Chiffrement réellement sur l'air, résistance aux trames en clair/usurpées, entropie et intégration SDK restent à vérifier au banc sous DEV-21, aucune preuve physique annoncée.
6. N16R8/PSRAM peut activer `STDATOMIC_S32C1I_SPIRAM_WORKAROUND` : pas de promesse lock-free. Les atomiques du SDK peuvent utiliser ses sections critiques ; pas d'attente de file, mutex applicatif, log, NVS, I2C, PWM ou parsing dans les callbacks. Budgets, priorités de tâches, RAM/stack et temps complets de sécurité restent à instrumenter dans la composition puis au banc. La seule exception de warning pedantic concerne les tableaux flexibles des headers C du SDK, pas nos sources.

## Diagnostics et cadence

- `status(now)` : `RadioLog` borné, ordinal session (pas nonce/MAC/clé), séquences, ACK et âges optionnels, RTT optionnel, total admis/rejetés et dernier motif de rejet.
- `start_capture(1..10 secondes, now)` / `take_capture` / `stop_capture` : au plus 32 **snapshots de diagnostic à la frontière RX**, sans octets bruts, nonces, clés, transaction brute ni MAC ; débordement compté par `capture_dropped`, aucun blocage. Autorisation SERVICE_PASSIVE et sérialisation JSONL/console `radio status` / `capture radio` appartiennent à la composition DEV-13/18, pas à une nouvelle console radio. La capture n'altère aucun délai de santé.
- Adaptateur : `rx_rejected`, `rx_dropped`, `tx_failed` sont des compteurs de boot séparés. Santé MAC TX et ACK applicatif ne se confondent pas.
- Cible nominale **50 Hz par sens (20 ms)** pour COMMAND/TELEMETRY, HELLO 10 Hz, service STATUS 10 Hz selon contrat. Il s'agit de cadences de conception, **pas de mesures, de garantie de portée, de débit ni de latence**. Aucun RTT p95, taux de pertes, RSSI ou durée de boucle réel inventé ; l'adaptateur n'invente pas de RSSI quand il n'en publie pas.

## Vérification reproductible

```sh
cmake -S tests/native/radio -B build/radio
cmake --build build/radio -j2
ctest --test-dir build/radio --output-on-failure
cmake -S tests/native/radio -B build/radio-sanitize -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
cmake --build build/radio-sanitize -j2
ctest --test-dir build/radio-sanitize --output-on-failure
cmake -S tests/native -B build/native
cmake --build build/native -j2
ctest --test-dir build/native --output-on-failure
node tools/reference/verify_preparation.mjs
```

Suite radio autonome pour préserver le hotspot `tests/native/CMakeLists.txt` des lots voisins ; rattachement `add_subdirectory(radio)` et CI à coordonner avec l'intégrateur avant fusion. Les deux tests exécutent les sources de production : Session/codec réels et adaptateur IDF avec API SDK mockée. CTest racine seul ne lance donc **pas** la radio.

Les trois commandes de build de [toolchain.md](../../docs/toolchain.md) compilent effectivement `session.cpp` et `esp_now_backend.cpp` par découverte du composant ; elles ne démarrent aucune radio. Les preuves du candidat sont jointes à la carte DEV-12 : journaux CTest normal/sanitizers, préflight, cinq mutants rejetés et trois builds IDF. Aucun test HIL, flash, clé réelle, CI distante ou intégration des sorties n'est couvert. Revue indépendante critique Jean Vérif requise au SHA exact avant toute acceptation ; **contrat local-only, aucun push autorisé**.
