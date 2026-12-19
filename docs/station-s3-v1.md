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

## 5. Procédures de compilation et flash sous Windows (PowerShell + ESP-IDF 5.4.2)

Ouvrir un terminal **ESP-IDF 5.4 PowerShell** à la racine du dépôt :

```powershell
# 1. Récupérer main à jour
git pull origin main

# 2. Compiler et flasher station-s3 sur COM6 (ESP32-S3 DevKitC-1-N16R8)
idf.py -C firmware/station-s3 set-target esp32s3
idf.py -C firmware/station-s3 build
idf.py -C firmware/station-s3 -p COM6 flash

# 3. (Optionnel) Mettre à jour le CYD définitif sur COM5 (correctif indicateurs creux)
idf.py -C firmware/dashboard-cyd set-target esp32
idf.py -C firmware/dashboard-cyd build
idf.py -C firmware/dashboard-cyd -p COM5 flash

# 4. (Indépendant) Compiler/flasher diag-g29 sur COM6 pour maintenance USB brute
idf.py -C firmware/diag-g29 set-target esp32s3
idf.py -C firmware/diag-g29 build
idf.py -C firmware/diag-g29 -p COM6 flash
```

## 6. Commandes PowerShell de test console (pyserial sur COM6)

```powershell
# Vérifier l'état général / USB Host (JSON)
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); time.sleep(0.2); s.write(b'status\r\n'); print(s.readline().decode(errors='replace'))"

# Déclencher la bascule native contrôlée (046D:C294 -> 046D:C24F)
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=2); s.write(b'switch_mode\r\n'); print(s.readline().decode(errors='replace'))"

# Lire les valeurs décodées (D-pad, boutons 25 bits, 3 pédales brutes & permille)
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); s.write(b'decoded\r\n'); print(s.readline().decode(errors='replace'))"

# Confirmer le mapping pédales en RAM (exemple : ch0=accel, ch1=brake, ch2=clutch)
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); s.write(b'pedal_map 0 1 2\r\n'); print(s.readline().decode(errors='replace'))"

# Consulter état CYD / UART / validités / boutons
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); s.write(b'cyd\r\n'); print(s.readline().decode(errors='replace')); s.write(b'validity\r\n'); print(s.readline().decode(errors='replace'))"
```

## 7. Protocole d'essais physiques sur banc V1

1. **Câblage** : Station `GPIO17 TX` -> CYD `GPIO22 RX`, Station `GPIO18 RX` <- CYD `GPIO27 TX`, GND commun. CYD sur `COM5`, Station sur `COM6`, G29 sur le port USB-C OTG de la station (sans 24 V requis pour tester boutons/pédales).
2. **Liaison initiale** : vérifier sur le CYD l'apparition de la page 1 (`Conduite`) et l'état `DISARMED` (`car_state = UNKNOWN`, `FFB OFF`, aucune radio/actionneur).
3. **Bascule native G29** : envoyer `status` puis `switch_mode` sur `COM6` ; vérifier le passage de `046D:C294` à `046D:C24F` et `state: native_ready`, `claimed: true`.
4. **Observation des pédales** : appuyer successivement sur chaque pédale en interrogeant `decoded` (ou page 5 CYD `Diag`) pour relever les canaux `ch0/ch1/ch2`, puis exécuter `pedal_map <accel> <brake> [clutch]` ; vérifier la réaction des barres sur le CYD.
5. **Navigation D-pad & boutons** : utiliser D-pad gauche/droite (changement de page) et haut/bas (sélection), observer `buttons` sur `COM6` pour qualifier les bits 0..24 (`btn_map <action> <bit>`).
6. **Perte USB** : débrancher le G29 ; vérifier le passage immédiat de `USB_OK` à 0, invalidation des entrées/boutons et réinitialisation de l'édition en cours.
7. **Perte UART & redémarrages** : débrancher puis rebrancher le fil TX/RX ; vérifier « Pas de snapshot frais » puis reprise automatique de la page `Conduite` ; tester le redémarrage indépendant de la station puis du CYD.

## 8. Limitations restantes V1

- **Direction non qualifiée** : reste marquée invalide (`steering_qualified = false`, `steering = 0`) tant que les essais sous alimentation 24 V ne sont pas réalisés.
- **Mapping pédales & boutons non figé** : nécessite confirmation manuelle en RAM par session (`pedal_map`, `btn_map`) tant que la qualification physique complète n'est pas enregistrée.
- **Aucune persistance NVS** : les réglages RAM sont volontairement volatiles sur cette version de banc.
- **Fonctions de conduite désactivées** : aucun `ARM`/`ARM_PENDING`, aucun FFB, aucun ESP-NOW, aucune commande ESC/servo.
- **Silence HID au repos** : le G29 peut cesser d'émettre des rapports Interrupt IN lorsqu'il est immobile ; `report_fresh` passe à `false` après 1,5 s sans nouveau rapport tandis que `USB_OK` reste piloté par l'état USB Host.
