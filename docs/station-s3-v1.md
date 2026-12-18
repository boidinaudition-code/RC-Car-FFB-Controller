# Firmware intégré `station-s3` V1 (banc isolé)

## 1. Statut

- **Développé & testé en natif** : `components/station_core`, `components/usb_transport` (partagé avec `diag-g29`), `components/g29_input`, `firmware/station-s3`, correctif indicateurs CYD dans `components/cyd_ui/src/render.cpp`.
- **Compilation ESP-IDF 5.4.2** : cible `esp32s3` vérifiée via CI GitHub Actions (`.github/workflows/ci.yml`) et reproductible sous Windows.
- **Validation physique sur banc** : à exécuter sur le matériel (`COM6` station + `COM5` CYD + G29 OTG).

## 2. Sécurité impérative V1

- `local_state` limité à `DISARMED` (aucun `ARM` ni `ARM_PENDING`).
- `car_state = UNKNOWN`, `RADIO_OK = 0`, `IMU_OK = 0`, `FFB_ENABLED = 0`, `FFB_COMMAND_ACTIVE = 0`, `ARM_ALLOWED = 0`, `ffb_permille = 0`.
- Aucun ESP-NOW, aucun FFB actif, aucune commande ESC/servo/actionneur, aucune persistance NVS.
- `CYD_OK` reflète uniquement la fraîcheur de `UiStatus` (< 1000 ms) et ne donne jamais d'autorisation de conduite.
- Utilisable sans alimentation 24 V du G29 (`steering_qualified = false`, `steering = 0`).

## 3. Fraîcheur USB HID et repos G29

- Le G29 peut suspendre les rapports Interrupt IN au repos.
- La santé USB (`USB_OK`) repose sur l'état `NativeReady` + interface 0 réclamée sans erreur de transfert.
- Les pédales ne sont exposées dans `Snapshot` (`INPUT_AXES = 1`) qu'après confirmation explicite de leur mapping (`pedal_map <accel> <brake> [clutch]`). Avant confirmation, elles restent observables en brut dans `Diag` (Page 5 CYD) et dans la console (`decoded`).
- Toute déconnexion USB ou changement d'epoch invalide immédiatement les entrées et exige le relâchement des boutons déjà pressés.

## 4. Commandes console série (`115200` bauds sur `COM6`)

- `help` : liste des commandes.
- `status` / `usb` / `g29` / `diag` : snapshot JSON USB Host (compatible `tools/g29_qualification.py`).
- `capture` / `report` : dernier rapport brut 12 octets.
- `switch_mode` : bascule manuelle contrôlée `046D:C294 -> 046D:C24F`.
- `desc` : VID/PID/bcdDevice et endpoints.
- `decoded` : D-pad, masque boutons 25 bits, direction brute, 3 pédales brutes et normalisées.
- `validity` : drapeaux de qualification partielle.
- `buttons` : boutons maintenus et bloqués.
- `cyd` / `uart` / `stats` : état navigation CYD et compteurs UART v5.
- `pedal_map <accel_ch> <brake_ch> [clutch_ch]` / `pedal_clear` : confirmation/raz du mapping pédales en RAM.
- `btn_map <validate|cancel|home|ffb_off|disarm|arm_hold|stop|degraded> <bit>` : affectation d'un bit bouton (0..24) en RAM.
