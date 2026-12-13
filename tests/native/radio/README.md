# DEV-12 — preuves natives et limites

Commandes : [README du composant](../../../components/radio/README.md#vérification-reproductible). Toutes les données ci-dessous sont synthétiques. Les tests exécutent le vrai codec DEV-03 et le vrai consommateur `Session`, jamais un DTO mocké pour simuler l'admission. Les contrôles `CHECK` restent exécutés en Release (pas d'assert supprimé par NDEBUG).

| Groupe `radio_test.cpp` | Vérification locale effective |
|---|---|
| `Pair`, `handshake_loss` | tuple non nul neuf, santé station après vraie TELEMETRY, commande voiture initialement absente ; absence de preuve sorties sûres, offre/HELLO dupliqués, expiration inclusive, CONFIRM perdu, redémarrage avec nouveau nonce, nonce zéro refusé |
| `ack_admission` | ARM/RUN structurels sans ACK rejetés, aucun timer/commande publié ; ACK réellement émis, RTT local, répétition sans progression ; STOP sans ACK et purge |
| `expiry`, `ack_history_and_clock` | réception au seuil 120/150 ne sauve pas une session, ACK régressant/hors historique 64, ACK impossible émis après réception, wrap horloge locale |
| `adversarial` | doublons/réordonnancement, trous autorisés, demi-espace et wrap séquence ; mauvais tuple, ACK futur/âgé ; versions1–4 et réserve avec CRC recalculé, CRC corrompu et longueur tronquée : santé inchangée ; DISARM sans ACK domine RUN |
| `b1`, `b1_adverse` | identité ARM au succès TX, epoch d'entrée et temps/seq exacts ; ACK de cet ARM ou neutre postérieur dans historique ; ACK pré-ARM et commande non neutre sans preuve ; mauvais ACK sans fraîcheur ; changement d'epoch/échec TX purge ; contradiction ARM en service refuse et arrête |
| `imu_separation` | requête/STATUS v5 et timestamp RX transmis au propriétaire ; pas de santé conduite ni de progression ACK par service ; ACK visant seq IMU rejeté ; dernier ACK conduite distinct du dernier STATUS ; timeout voiture malgré service valide |
| `callback_ingress` | pair inconnu/chiffrement non configuré refusés, copie avant retour, ring borné huit slots et latch overflow ; timestamp de file ne rajeunit pas une commande |
| `provisioning` | défaut sans clés/inhibition/attestations, MAC multicast, canal absent et PMK=LMK refusés ; clés fictives de test seulement |
| `lifecycle` | observation télémétrie optionnelle périmée, session perdue et nouveau tuple, ancien ARM/rejeu refusé, preuve purgée ; latch service non réactivable dans le tuple, cycle complet de séquences refuse réutilisation |
| `deadlines_and_latest`, `capture` | ARM non confirmé expire à 150 ms même avec trafic santé fraîche ; dernière commande seulement ; capture 1–10 s bornée32 et drops, arrêt capture, backend non chiffré indisponible => session perdue |

`radio_adapter_test` compile le **vrai `esp_now_backend.cpp`**, en remplaçant seulement les APIs C SDK : attestations et configuration encrypt/PMK/LMK/pair/canal ; un TX en vol sans accumulation ; callback TX en échec ; filtrage MAC et destination ; vrai handshake reçu via callback→ring→poll→Session ; overflow à neuf packets invalide le tuple et purge les mouvements. Une configuration de pair devenue non chiffrée est indisponible. Ce mock ne produit ni CCMP, ni RF, ni entropie qualifiée.

## Résultats historiques de l'auteur (lot `fd55342`, avant raccord CTest)

- CMake/build/CTest radio normal : **2/2 PASS**.
- Debug ASan/UBSan : **2/2 PASS**, aucun diagnostic sanitizer.
- CMake/build/CTest racine préexistant : **6/6 PASS** ; radio non inscrite au hotspot partagé. Ne pas annoncer 8 tests via la seule commande racine.
- Préflight `verify_preparation.mjs` : **21/21 PASS**, préparation seulement.
- Cinq mutations locales compilées puis refusées par la suite (exit1 chacune) : progression ACK répétée, santé conduite rafraîchie par IMU, preuve B1 non neutre, timeout exclusif, doublon séquence accepté. Script et résultats joints aux preuves ; ce n'est pas une analyse exhaustive.
- Trois builds ESP-IDF **v5.4.2**, commit SDK `f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0`, cross-toolchain `esp-14.2.0_20241119` : station-s3/car/dashboard-cyd réussis ; compilation des deux sources radio vérifiée. Aucune instance radio dans les `main` existants ; aucune liaison matérielle activée.
- Le premier build S3 a effectivement révélé une assertion lock-free incompatible avec le workaround PSRAM IDF et les warnings pedantic des tableaux flexibles SDK ; journal conservé. Après correction ciblée, builds relancés. Pas de désactivation globale de warning, de contrôle de version ou de dépendance.

## Résiduels, pas des PASS d'intégration

La tâche livre le transport/service radio, pas les autorités de sécurité et de transaction : application de STOP/neutralisation PWM/FFB, interlocks d'ARM, attente RUN voiture, timers service300/60000/300000, corrélation/déduplication d'effet IMU et rendu sont à consommer et tester dans leurs modules DEV-04/11/13/15/18/20. Ordonnancement réel50 Hz et priorité conduite/service, console/JSONL et budget mémoire/latence à intégrer. Preuve CCMP RX, rejets en clair/usurpation, unicité/qualité des clés/entropie, canal légal mesuré, portée/pertes, temps de callback et arrêt réel restent au banc DEV-21 avec accord propriétaire. Aucune permission matérielle ni autorisation de publication issue de ces tests.

Revue `independent_critical` demandée à Jean Vérif sur le commit candidat ; aucune auto-approbation et aucun `VALIDATION_OK` revendiqué par l'auteur. Aucun push, aucune CI distante exécutée pour DEV-12. Contrats, fixtures historiques, `main`, configuration de firmware et CMake racine inchangés.
