# Firmware intégré `station-s3` V1 / V2 (banc G29 USB + UART v5)

## 1. Statut
- **V1 (19/12/2026)** : banc isolé, USB passif + UART v5, D-pad navigation, mapping manuel.
- **V2 (19/12/2026)** : bascule native automatique, mapping par défaut, file HID robuste, ergonomie approuvée, validité v5, robustesse reconnexion.
- **Développé & testé en natif** : `components/station_core`, `components/usb_transport` (partagé avec `diag-g29`), `components/g29_input`, `firmware/station-s3`, `components/cyd_ui/src/pages.cpp`.
- **Compilation ESP-IDF 5.4.2** : cible `esp32s3` (station) et `esp32` (CYD) vérifiée via CI GitHub Actions (9/9 jobs verts, run `50497416338`) et reproductible sous Windows.
- **Tests natifs** : 52/52 passent (`ctest --test-dir build --output-on-failure`).
- **Validation physique sur banc** : à exécuter sur le matériel (`COM6` station + `COM5` CYD + G29 OTG).

## 2. Sécurité impérative V1/V2
- `local_state` limité à `DISARMED` (aucun `ARM` ni `ARM_PENDING`).
- `car_state = UNKNOWN`, `RADIO_OK = 0`, `IMU_OK = 0`, `FFB_ENABLED = 0`, `FFB_COMMAND_ACTIVE = 0`, `ARM_ALLOWED = 0`, `ffb_permille = 0`.
- Aucun ESP-NOW, aucun FFB actif, aucune commande ESC/servo/actionneur, aucune persistance NVS.
- `CYD_OK` reflète uniquement la fraîcheur de `UiStatus` (< 1000 ms) et ne donne jamais d'autorisation de conduite.
- Utilisable sans alimentation 24 V du G29 (`steering_qualified = false`, `steering = 0`).
- **Contraintes V2** : pas de qualification direction sans 24 V, pas de persistance réglages non qualifiés, bascule native ≠ autorisation FFB, USB présence/qualification/fraîcheur distinctes, pas de CYD_OK comme autorisation implicite.

## 3. Fraîcheur USB HID et repos G29
- Le G29 peut suspendre les rapports Interrupt IN au repos.
- La santé USB (`USB_OK`) repose sur l'état `NativeReady` + interface 0 réclamée sans erreur de transfert.
- Les pédales ne sont exposées dans `Snapshot` (`INPUT_AXES = 1`) qu'après confirmation explicite de leur mapping (`pedal_map <accel> <brake> [clutch]`). Avant confirmation, elles restent observables en brut dans `Diag` (Page 5 CYD) et dans la console (`decoded`).
- Toute déconnexion USB ou changement d'epoch invalide immédiatement les entrées et exige le relâchement des boutons déjà pressés.
- **V2** : file d'événements HID 32 entrées avec timestamp/epoch, `report_fresh` basé sur file non vide, `hid_received_` comptabilisé même en débordement, crans molette détectés (bits 21/22).

## 4. Commandes console série (`115200` bauds sur `COM6`)
- `help` : liste des commandes.
- `status` / `usb` / `g29` / `diag` : snapshot JSON USB Host (compatible `tools/g29_qualification_v2.py`).
- `capture` / `report` : dernier rapport brut 12 octets.
- `switch_mode` : bascule manuelle contrôlée `046D:C294 -> 046D:C24F` (ajouté à la file si non déjà demandé).
- `desc` : VID/PID/bcdDevice et endpoints.
- `decoded` : D-pad, masque boutons 25 bits, direction brute, 3 pédales brutes et normalisées.
- `validity` : drapeaux de qualification partielle (bits validity + flags BENCH).
- `buttons` : boutons maintenus et bloqués.
- `cyd` / `uart` / `stats` : état navigation CYD et compteurs UART v5.
- `pedal_map <accel_ch> <brake_ch> [clutch_ch]` / `pedal_clear` : confirmation/raz du mapping pédales en RAM.
- `btn_map <validate|cancel|home|ffb_off|disarm|arm_hold|stop|degraded> <bit>` : affectation d'un bit bouton (0..24) en RAM.
- **V2** : `hid` (stats file + dernier événement), `map` (afficher pedal_map/button_map/auto_configured_epoch), `capture start|stop|show` (capture brute), `diag` (compteurs USB), `epoch` (usb/cyd), `validity` (détail).

## 5. Procédures de compilation et flash sous Windows (PowerShell + ESP-IDF 5.4.2)

Ouvrir un terminal **ESP-IDF 5.4 PowerShell** à la racine du dépôt :

```powershell
# 1. Récupérer main à jour
git pull origin main

# 2. Compiler et flasher station-s3 V2 sur COM6 (ESP32-S3 DevKitC-1-N16R8)
idf.py -C firmware/station-s3 set-target esp32s3
idf.py -C firmware/station-s3 build
idf.py -C firmware/station-s3 -p COM6 flash

# 3. Compiler et flasher dashboard-cyd V2 sur COM5 (ESP32-2432S028, 4 MiB flash)
# Nécessaire car components/cyd_ui/src/pages.cpp modifié (page_drive/page_quick/page_ffb)
idf.py -C firmware/dashboard-cyd set-target esp32
idf.py -C firmware/dashboard-cyd build
idf.py -C firmware/dashboard-cyd -p COM5 flash

# 4. (Indépendant) Compiler/flasher diag-g29 sur COM6 pour maintenance USB brute
idf.py -C firmware/diag-g29 set-target esp32s3
idf.py -C firmware/diag-g29 build
idf.py -C firmware/diag-g29 -p COM6 flash
```

**Note V2** : `dashboard-cyd` DOIT être reflashé car `components/cyd_ui/src/pages.cpp` a été modifié pour la validité v5, `page_drive`, `page_quick`, `page_ffb`.

## 6. Commandes PowerShell de test console (pyserial sur COM6)

```powershell
# Vérifier l'état général / USB Host (JSON)
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); time.sleep(0.2); s.write(b'status\r\n'); print(s.readline().decode(errors='replace'))"

# Déclencher la bascule native contrôlée (046D:C294 -> 046D:C24F)
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=2); s.write(b'switch_mode\r\n'); print(s.readline().decode(errors='replace'))"

# Lire les valeurs décodées (D-pad, boutons 25 bits, 3 pédales brutes & permille)
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); s.write(b'decoded\r\n'); print(s.readline().decode(errors='replace'))"

# Confirmer le mapping pédales en RAM (exemple : ch0=accel, ch1=brake, ch2=clutch)
# V2 : mapping auto-configuré au NativeReady (ch0=0, ch1=1, ch2=2), mais commande manuelle possible
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); s.write(b'pedal_map 0 1 2\r\n'); print(s.readline().decode(errors='replace'))"

# Consulter état CYD / UART / validités / boutons / mapping / file HID
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); s.write(b'cyd\r\n'); print(s.readline().decode(errors='replace')); s.write(b'validity\r\n'); print(s.readline().decode(errors='replace')); s.write(b'map\r\n'); print(s.readline().decode(errors='replace')); s.write(b'hid\r\n'); print(s.readline().decode(errors='replace'))"

# V2 : Vérifier auto-configuration par epoch
python -c "import serial,time; s=serial.Serial('COM6',115200,timeout=1); s.write(b'epoch\r\n'); print(s.readline().decode(errors='replace'))"
```

## 7. Protocole d'essais physiques sur banc V1/V2

1. **Câblage** : Station `GPIO17 TX` -> CYD `GPIO22 RX`, Station `GPIO18 RX` <- CYD `GPIO27 TX`, GND commun. CYD sur `COM5`, Station sur `COM6`, G29 sur le port USB-C OTG de la station (sans 24 V requis pour tester boutons/pédales).
2. **Liaison initiale** : vérifier sur le CYD l'apparition de la page 1 (`Conduite`) et l'état `DISARMED` (`car_state = UNKNOWN`, `FFB OFF`, aucune radio/actionneur).
3. **Bascule native G29 V2** : 
   - Brancher G29 → vérifier bascule automatique `046D:C294` → `046D:C24F` sans intervention console.
   - Envoyer `status` sur `COM6` → vérifier `state: native_ready`, `claimed: true`, `switch_attempts: 0`.
   - Envoyer `map` → vérifier `pedal_map: 0 1 2` et `button_map` avec 18 entrées, `auto_configured_epoch` == `usb_epoch`.
4. **Observation des pédales** : appuyer successivement sur chaque pédale → vérifier réaction barres sur CYD (page 5 `Diag` et page 1 `Conduite`). `pedal_map` déjà configuré par défaut.
5. **Navigation D-pad & boutons (ergonomie V2 approuvée 19/12)** :
   - D-pad gauche/droite : changement de page (1→2→3→4→5→1)
   - D-pad haut/bas : sélection ligne (pages 2/3/4/5)
   - **Croix OU centre molette** : entrée en édition (pages 2/3) ou validation
   - **Rond** : annulation et retour (sortie édition, ou retour page 1)
   - **Triangle** : accueil (page 1)
   - **Molette horaire (CW, bit 21)** : +1 pas du paramètre en édition
   - **Molette antihoraire (CCW, bit 22)** : -1 pas du paramètre en édition
   - **Aucun changement** par la molette hors édition
6. **Pages CYD V2 - correspondance paramètres** :
   - Page 2 `Réglages rapides` : GainPct(1), ProfileId(2), BrightnessPct(4), SteeringExpoPct(13), AccelProgressPct(14), WheelRangeDeg(10)
   - Page 3 `FFB avancé` : CenterPct(5), DampingPct(6), LateralPct(7), YawPct(8), RoadPct(9), GainPct(1)
   - Vérifier limites/pas affichés vs `components/contracts/include/contracts/parameters.hpp`
   - Valeurs non qualifiées → affichage `--`
7. **File HID robuste** : 
   - Tourner molette rapidement → vérifier `hid` stats : `cw_ticks`/`ccw_ticks` incrémentés, `dropped == 0`
   - Envoyer `capture start`, actions rapides, `capture stop`, `capture show` → vérifier pas de perte
8. **Perte USB / reconnexion physique V2** :
   - Débrancher G29 → vérifier `USB_OK=0`, invalidation entrées, `expected_reconnect_=true`
   - Rebrancher G29 → vérifier bascule auto nouvelle connexion (`switch_attempts` reset à 0), mappings conservés si même `usb_epoch` (sinon réinitialisés)
9. **Perte UART & redémarrages indépendants** :
   - Débrancher puis rebrancher le fil TX/RX → vérifier reprise automatique page `Conduite`
   - Redémarrer station seule (bouton EN/RST) → CYD affiche « Pas de snapshot frais » puis reprise
   - Redémarrer CYD seul → station détecte nouvelle `cyd_epoch`, réinitialise état CYD, renvoie HELLO
10. **Validation outils** :
    - Lancer `python tools/g29_qualification_v2.py --port COM6 --auto` → qualification guidée 15 étapes, export JSON.

## 8. Limitations restantes V2
- **Direction non qualifiée** : reste marquée invalide (`steering_qualified = false`, `steering = 0`) tant que les essais sous alimentation 24 V ne sont pas réalisés. Flag `BENCH` (bit 10 `s.flags`) = 1 sur banc.
- **Mapping pédales/boutons auto mais RAM** : configuré au `NativeReady` par `usb_epoch`, volatil au redémarrage station.
- **Aucune persistance NVS** : les réglages RAM sont volontairement volatiles sur cette version de banc.
- **Fonctions de conduite désactivées** : aucun `ARM`/`ARM_PENDING`, aucun FFB, aucun ESP-NOW, aucune commande ESC/servo.
- **Alimentation 24 V absente** : direction et FFB non testés, reportés.
- **Erreurs RX UART** : 5 erreurs observées en V1 (à investiguer) ; V2 classifie les erreurs mais ne les supprime pas.
- **diag-g29** : conservé indépendant et manuel, pas de bascule auto.

## 9. Checklist essais physiques V2 (à cocher sur banc)

| # | Test | Critère d'acceptation | ✓ |
|---|------|----------------------|---|
| 1 | Branchement G29 à froid | Bascule auto `C294`→`C24F`, `native_ready`, `claimed=true` | |
| 2 | `status` console | `usb_epoch > 0`, `switch_attempts=0`, `compat=false` | |
| 3 | `map` console | `pedal_map: 0 1 2`, 18 boutons mappés, `auto_configured_epoch == usb_epoch` | |
| 4 | Pédales (accel/brake/clutch) | Barres CYD réagissent 0-100%, valeurs `--` disparues | |
| 5 | D-pad G/D | Pages 1→2→3→4→5→1 cyclique | |
| 6 | D-pad H/B pages 2/3 | Sélection ligne 0..max (5 sur p2/p3) | |
| 7 | Croix (bit 0) page 2 | Entre en édition sur ligne sélectionnée | |
| 8 | Centre molette (bit 24) page 2 | Entre en édition (alternative Croix) | |
| 9 | Molette CW en édition | Paramètre +1 pas, respect limite max | |
| 10 | Molette CCW en édition | Paramètre -1 pas, respect limite min | |
| 11 | Molette CW/CCW hors édition | **Aucun** changement paramètre | |
| 12 | Croix/centre molette en édition | Valide, sort édition, valeur persistée RAM | |
| 13 | Rond en édition | Annule, sort édition, valeur restaurée | |
| 14 | Rond page 3 | Retour page 1 | |
| 15 | Triangle n'importe où | Retour page 1 | |
| 16 | Page 2 lignes (6) | IDs 1,2,4,13,14,10 affichés avec noms/limites/pas exacts | |
| 17 | Page 3 lignes (6) | IDs 5,6,7,8,9,1 affichés avec noms/limites/pas exacts | |
| 18 | Valeurs non qualifiées | Affichage `--` (pas 0) | |
| 19 | `hid` stats après molette rapide | `cw_ticks`/`ccw_ticks` > 0, `dropped == 0`, `max_occupancy <= 32` | |
| 20 | Déconnexion G29 physique | `USB_OK=0`, entrées invalidées, `expected_reconnect_=true` | |
| 21 | Reconnexion G29 physique | Nouvelle bascule auto, `switch_attempts` reset, mappings conservés si epoch inchangé | |
| 22 | Coupure TX/RX UART | CYD « Pas de snapshot frais » → page 1, reprise auto au rebranchement | |
| 23 | Redémarrage station (EN) | CYD perte liaison → reprise, `station_boot` inchangé | |
| 24 | Redémarrage CYD | Station détecte nouveau `cyd_epoch`, renvoie HELLO, CYD page 1 | |
| 25 | `g29_qualification_v2.py --auto` | 15 étapes OK, JSON exporté valide | |

## 10. Livrables V2
- Firmware `station-s3` V2 : `firmware/station-s3` + composants `usb_transport`, `station_core`, `g29_input`, `cyd_ui`, `wire`, `contracts`.
- Firmware `dashboard-cyd` V2 : reflash requis (modifications `components/cyd_ui/src/pages.cpp`).
- Tests natifs : 52/52 passent, CI 9/9 jobs verts.
- Outil `tools/g29_qualification_v2.py` (698 lignes).
- Documentation : `README.md`, `docs/station-s3-v1.md`, `docs/ROADMAP.md` actualisés.
- Commit `4fe3a7c` sur `main`.

## 11. Correctifs V2.1 (2026-12-19)
- **File HID FIFO réelle** : `UsbRuntimeService::hid_pop` protégé par `std::mutex`, consommé en lot borné (`kMaxHidEventsPerStep = 16`) dans `StationApp::step`, purge sur déconnexion/changement d'epoch, détection et signalement de débordement.
- **Centre molette bit 23 vs PS bit 24** : `StationApp::action_pressed` valide sur bit 23 (centre molette) et jamais sur bit 24 (PS).
- **Silence HID en position constante (`SET_IDLE` / `GET_REPORT`)** :
  - `IdfHostSession` envoie `SET_IDLE` (20 ms, `wValue=0x0500`) à l'attachement natif `046D:C24F` et expose `send_set_idle(ms)` / `request_get_report(0, 12)` (commandes console `set_idle [ms]` et `get_report`).
  - Compteurs séparés : `identical_reports`, `changed_reports`, `last_report_gap_ms`, `max_report_gap_ms`, `set_idle_*`, `get_report_*`.
  - Séparation stricte : `usb_ok` (présence USB), `pedals_mapping_qual` (mapping qualifié sur la session), `report_fresh` (fraîcheur Interrupt IN), `pedals_qual` (validité opérationnelle). Un ACK contrôle ou `GET_REPORT` ne rafraîchit jamais `last_report_ms`.
  - **Affichage banc CYD (`dashboard-cyd`, reflash requis sur `COM5`)** : en mode banc (`bench_only`) uniquement, affiche `%d%% STALE` (jaune) pour la dernière valeur connue si `!report_fresh`, tout en conservant `kValidPedals=0` et `arm_blocked=1`.
- **Console & qualification** : alias `map` et `hid`, export JSON partiel `--allow-partial` (direction et FFB jamais déclarés qualifiés sans 24 V).
- **Critères `sw_attempts` et `station_boot`** : `sw_attempts` est compté par connexion physique (sans remise à zéro lors de la réénumération interne C294→C24F) ; `station_boot_id` reste constant tant que la station ne redémarre pas.
- **Protocole d'essais physiques V2.1 (PowerShell `COM6` / `COM5`)** :
  1. Flash `station-s3` (`COM6`) et `dashboard-cyd` (`COM5`) : `idf.py -p COM6 flash` et `idf.py -p COM5 flash`.
  2. `python tools/g29_qualification_v2.py --port COM6 --cyd-port COM5 --allow-partial --out qual_v2_1.json`.
  3. Maintien pédales à 0 %, 25 %, 50 %, 75 %, 100 % pendant 60 s chacun, relevé `hid` (`identical_reports`, `set_idle_*`, `get_report`), déconnexion USB physique et blocage simulé.

## Relevé physique G29 — 19 décembre 2026, révision 6401

Banc isolé, sélecteur cassé non actionnable, G HUB fonctionnel après réparation mécanique de butée. VID/PID 046D:C24F, interface 0, IN 81 MPS 16, OUT 01 MPS 64, configuration 66 octets, rapport 12 octets. Correctif 322b8c92 confirmé physiquement : native_ready, claimed=true, err=0. Direction brute : gauche 0, -90° 26483, centre 33007, +90° 39899, droite 65535 ; autres centres observés 32705–33170. Calibration persistante non qualifiée. Pédales ch0 accélérateur, ch1 frein, ch2 embrayage, 255 relâché/0 enfoncé, mapping confirmé en RAM. Boutons : Croix 0, Carré 1, Rond 2, Triangle 3, palette droite 4, gauche 5, R2 6, L2 7, Share 8, Options 9, R3 10, L3 11, + 19, - 20, molette horaire 21, antihoraire 22, centre molette 23, PS 24. D-pad haut/droite/bas/gauche 0/2/4/6, neutre 8. Un cran physique a donné 119→120 CW puis 44→45 CCW, sans variation opposée.

Avant correctif FIFO : received=8436, consumed=0, dropped=8404, occupancy=32, UART tx_err=rx_err=0. Le code effectivement compilé ne consommait pas la FIFO malgré la description V2.1 ci-dessus. Nouveau chemin snapshot_and_drain : lot borné à 32 sous mutex partagé avec publication USB, navigation FIFO sans rejouer le dernier snapshot, hid_pop console désactivé pour éviter un second consommateur. Toute perte comptabilisée inhibe les entrées jusqu'au redémarrage de la station ; édition annulée, FFB et armement toujours interdits. Centre molette bit 23, PS bit 24 distinct. La fraîcheur utilise le timestamp USB en production ; aucun SET_IDLE/GET_REPORT ajouté par ce correctif. La répétition D-pad sans nouveaux rapports n'est pas garantie. Tests natifs ajoutés (front bref, PS vs centre, perte), non exécutés ici. Build IDF et qualification physique après flash restent requis ; ne pas déclarer la sécurité de conduite ou le FFB qualifiés.


## Qualification suivante : maintien des axes HID (19/12/2026)

Après flash 71892d2 : 3723 rapports reçus et consommés, 0 perte, occupation max 3/32. CYD reconnecté : HELLO reçu, 1019 snapshots, 1841 UI_STATUS ; erreurs RX cumulées pendant débranchement à recontrôler. Navigation physique 8/8 (D-pad, Croix, molette deux sens, centre, Rond, Triangle). Pédale à fond : raw=0, permille=1000, native_ready, report_valid=true, report_fresh=false, pedals_qual=false. Le timeout de 500 ms explique la disparition de la jauge ; silence exact à mesurer.

Station seule : SET_IDLE automatique interface 0 native, 5 unités de 4 ms (20 ms). Console set_idle [ms] (0 à 1020, multiples de 4), get_report (Input ID 0, 12 octets, diagnostic uniquement, pas de réinjection), idle_status. Résultats : 0 non tenté, 1 en cours, 2 succès du transfert, 3 échec. queued=true signifie demande mise en attente, pas succès USB ; vérifier compteur attempts. Refus de transfert non fatal, timeout EP0 fatal avec drainage des callbacks. Pas de fallback GET_REPORT périodique ni de prolongation artificielle de fraîcheur. Tests mock SET_IDLE succès/refus ajoutés, non exécutés. Vérifier build, idle_status, report_seq croissant et report_fresh=true après 60 s de pédale à fond, FIFO sans pertes, navigation sans faux fronts, déconnexion invalidante. Si SET_IDLE refusé ou ignoré, poursuivre qualification GET_REPORT sans activer FFB/armement.


### Repli GET_REPORT sur G29 6401
Essai physique : SET_IDLE résultat 3, GET_REPORT résultat 2, report_seq 1166 inchangé (ancien diagnostic sans injection). Nouveau firmware station : interrogation après 100 ms sans rapport, une requête EP0 en vol, intervalle minimal 100 ms, révisions 6400/6401 interface 0. Réponse de 12 octets, contrôle hat et bits réservés, epoch valide, rejet si IN plus récent depuis soumission. Les quatre octets boutons/hat du dernier rapport sont conservés pour ne pas générer de fronts artificiels ; axes issus d'EP0. Cette stratégie est uniquement de banc : la fraîcheur des boutons ne peut pas être déduite d'un poll d'axes, et les répétitions de boutons maintenus doivent être requalifiées avant armement. Compteurs get_accepted, get_superseded, get_invalid via idle_status. Timeout 500 ms conservé, FFB/radio/armement interdits. Tests automatisés spécifiques au repli et compilation non réalisés ici. Vérifier contenu des axes à repos, mi-course et butée, maintien 60 s, relâchement, absence de pertes et déconnexion.


### Jauge DIRECTION existante (banc uniquement)
Après confirmation physique du maintien des jauges pédales avec GET_REPORT, ajout station seule. CYD page 1 inchangée. Après alimentation 24 V et calibration mécanique du G29 6401, bouger le volant puis envoyer steer_display_on pendant rapport frais ; steer_display_off désactive. Autorisation volatile par epoch, perdue sur déconnexion ou perte FIFO. Valeur signée -1000..1000 sur course physique complète, centre provisoire 33007, zone morte +/-400 brut, pas d'expo ni plage logique appliquées. Convention CYD existante : bit BENCH retiré uniquement quand direction affichable ; FFB_LOCKED, DISARMED et interdictions de BenchSafetyPolicy inchangés. INPUT_AXES commun : direction affichable seulement si pédales également qualifiées. Ce n'est pas une calibration de conduite ni une détection électrique du 24 V. Tests natifs ajoutés (bornes, centre, timeout, déconnexion), non exécutés. Reflasher station uniquement et vérifier jauge, immobilité, sens, retour centre et déconnexion.

Correction de signe après essai physique : la jauge CYD respecte déjà contracts.md (+gauche). La station inverse la normalisation brute : gauche +1000, droite -1000, centre 0. Aucun changement CYD. Tests de bornes adaptés, non exécutés.


## FFB preflight — 19/12/2026
Direction page 1 validée physiquement après 7f785ca, signe +gauche. STALL EP0 au démarrage probablement SET_IDLE (à confirmer par idle_status). Nouveau profil opt-in : depuis firmware/station-s3, idf.py -B build-ffb -D RC_FFB_PREFLIGHT=ON build puis idf.py -B build-ffb -p COM6 flash. Profil normal inchangé, aucun USB OUT FFB, aucun ARM/radio. Console ffb_status (identité, endpoint, fraîcheur, pertes), ffb_preview (vecteurs existants candidats, non émis). Encoder g27_raw et writer existants non qualifiés sur G29. Avant activation : vérifier vecteurs et taille via capture G29 réelle ou référence indépendante, corriger révocation writer (set_authorized(false) ne purge pas actuellement), transport unique avec callback de fin, STOP prioritaire et watchdog, limite initiale et coupure 24 V physique accessible. Préflight non compilé ici ; aucun couple autorisé. Ne pas considérer les vecteurs affichés comme une preuve de compatibilité.


### FFB OUT expérimental
Préflight physique confirmé : 130 GET_REPORT acceptés/130, zéro rejet/perte, OUT 01 MPS64. Référence Linux drivers/hid/hid-lg4ff.c : slot constant 11 08 xx 80 00 00 00, désactivation 13 00 00 00 00 00 00, autocenter off F5 00 00 00 00 00 00. F3 non qualifié, non utilisé par ce chemin. Profil RC_FFB_PREFLIGHT uniquement : ffb_stop (13 puis F5), ffb_prepare (même séquence, autorisation volatile 10 s), ffb_test 1/-1 (une unité, une impulsion, 250 ms max avant demande STOP, fraîcheur <200 ms, OUT timeout 100 ms). Etat 0 verrouillé, 1 arrêt, 2 prêt, 3 impulsion, 4 défaut. queued ne signifie pas exécuté. Vérifier d'abord ffb_stop et deux callbacks réussis, aucune force. Aucun ARM/radio. Pas de preuve d'arrêt mécanique : transfert bloqué, tâche bloquée, déconnexion ou alimentation indépendante peuvent maintenir le couple ; coupure physique 24 V indispensable. Le watchdog est logiciel, pas indépendant du MCU. GET_REPORT suspendu pendant impulsion, arrêt anticipé possible. Les commandes de force ne doivent pas être essayées avant validation STOP et revue des tests. Compilation et tests de ce nouveau chemin non exécutés ici. Le writer historique reste exclu, pas de réutilisation de sa FIFO.

### DEV-07 — Verrouillage des essais sous couple

La version de banc ESP32-S3 avec RC_FFB_PREFLIGHT conserve STOP, F5, préparation passive et calibration. Même après préparation, aucune impulsion ni aucun ressort ne sont autorisés. Le pilote vérifie les sept octets de chaque commande FFB avant soumission. Le simulateur natif ffb_sim_test utilise des périphériques factices et sa permission est interdite sur ESP-IDF.

Dès que le G29 natif est identifié et son interface disponible, la station redemande STOP et F5 même en défaut verrouillé. L’état 4 reste verrouillé. Sans retour du transfert précédent, le tampon reste indisponible. Une déconnexion physique peut rendre tout arrêt USB impossible. STOP OK indique la fin des deux transferts et ne mesure aucun couple.

La perte de rappel après annulation, le blocage de la tâche USB et le retrait du câble restent incompatibles avec une garantie logicielle de coupure. Avant DEV-08 sous couple, documenter et qualifier une limite autonome du volant ou un dispositif indépendant de coupure, avec mesures de durée lors de ces pannes. Revoir séparément toute implémentation active. Le ressort exige ensuite une polarité vérifiée et une autorisation spécifique. La validation humaine reste requise.

## DEV-07 — Réglages et calibration du banc G29 6401

Cette évolution nécessite de mettre à jour **station-s3 et dashboard-cyd** ensemble. Le protocole accepte désormais la sélection 5 sur la page 3 (gain global). Le CYD reste un écran UART, la navigation se fait au volant.

- Page 2, choisir P1 (Soft), P2 (Route) ou P3 (Terre). Page 3, haut/bas choisit une ligne. Croix ou clic molette ouvre et confirme, la molette ou le pavé ajuste, Rond annule. Les six valeurs appartiennent au profil actif.
- Page 5, choisir Volant ou Pédales, puis Croix. Garder les axes stables au moins 0,5 s avant chaque validation. Volant horizontal, gauche puis droite sans forcer, retour horizontal, confirmation. Pour les pédales, repos, accélérateur seul à fond, frein seul à fond, repos, confirmation. Rond abandonne avant confirmation. Après confirmation attendre le retour à la liste puis la disparition de « Non sauvegarde » avant de couper. La calibration du centre ne déplace pas mécaniquement le volant.
- Vérification passive après redémarrage, sans essai moteur. Vérifier le profil et les six valeurs, le zéro à l’horizontale, la direction aux deux butées et le retour à zéro des deux pédales. Un enregistrement invalide conserve les valeurs par défaut et bloque les essais. Pas d’effacement automatique de partition.
- Stockage de banc dans rc_station/g29_6401_v1 sur le S3. Un blob de 50 octets contient OrdinaryV2, plage, centre, repos et extrêmes des pédales, gauche, droite et CRC16. Écriture différée de 750 ms hors essai, commit puis relecture. Le statut de qualification et les autorisations moteur restent volatils. Cette sauvegarde de banc est liée au modèle et à la révision, sans identité individuelle ni journal de qualification de conduite. Recalibrer en cas de changement de volant.
- Les valeurs des profils sont enregistrées. Les effets moteur restent interdits sur le matériel.

### Observation du watchdog Classic G29 (USB seul)

Débrancher physiquement le 24 V du G29 avant le branchement USB, le laisser débranché pendant tous les essais. Aucun capteur ne vérifie cette condition. Station seule, aucune commande de force. Le modèle 046D:C24F révision 6401 doit être reconnu. Si ce mode est indisponible sans 24 V, arrêter la procédure.

Construire station-s3 avec -D RC_G29_WATCHDOG=ON dans un répertoire séparé. Après STOP/F5, vérifier wd_status (idle, state 0, stops positif). Envoyer wd_probe 50 24V_OFF, attendre deux secondes, puis wd_status. Débrancher l’USB du G29 et redémarrer la station avant de répéter avec wd_probe 100 24V_OFF. Ne jamais rebrancher le 24 V pendant cette qualification. Après les mesures, débrancher le G29 et restaurer le profil passif habituel.

Protocole Logitech Classic V1.6 §§3.1.9 et 3.1.12. Fixed Time Loop (0D 01), Set Watchdog (0A 32 ou 0A 64), silence OUT FFB pendant une seconde, puis si connecté désactivation (0A 00), sortie du mode fixe (0D 00), STOP/F5. Les lectures HID continuent. Les ACK sont des fins de transfert USB. elapsed_ms part du callback de Set Watchdog. usb_disconnect est une observation de retrait, sans preuve de sa cause. Comparer les temps aux 100 et 200 ms théoriques. no_disconnect est non concluant car une réinitialisation interne peut ne pas réénumérer. interrupted, aborted et usb_error invalident la mesure. Aucun de ces résultats ne valide la disparition du couple ou une coupure indépendante. Un seul essai par démarrage.

### Renouvellement du watchdog avec des rapports FFB neutres

Le banc a signalé un retrait USB reproductible à 200 ms pour 100 cycles, sans mesure de couple. Le premier essai à 50 cycles était non concluant. Garder le 24 V débranché pendant tout le test. Même profil RC_G29_WATCHDOG. Après le STOP initial et un rapport frais, lancer une seule fois `wd_refresh 100 24V_OFF`. La mention 24V_OFF est déclarative. Aucune mesure de tension intégrée.

Après 0D 01 et 0A 64, dix STOP 13 00 00 00 00 00 00 sont espacés de 50 ms minimum depuis le dernier callback réussi. Ensuite aucun OUT FFB pendant une seconde, sauf arrêt prioritaire. Un bouton ou un retard de 100 ms pendant le renouvellement annule la mesure et verrouille la session. Lire `wd_status` après 3 secondes. Vérifier stop_acks=10, max_gap_ms inférieur à 100 et usb_disconnect autour de 200 ms depuis le dernier STOP. Les temps proviennent des callbacks du client USB. Un retrait avant la fin est un essai interrompu. Aucune validation mécanique ou permission d’actionnement. Débrancher l’USB du volant après la mesure.

### Observation G29 alimenté, profil WD24

Construire station-s3 dans un dossier neuf avec RC_G29_WD24=ON et RC_G29_WATCHDOG=OFF. Le profil USB seul reste distinct. WD24 exclut les essais à 50 cycles, les commandes 24V_OFF, les impulsions et les ressorts. Il ne mesure pas la tension ni le couple. Un redémarrage du volant peut toutefois lancer une calibration mécanique ou rétablir son ressort interne.

Flasher volant débranché. Sur banc isolé, sans véhicule, fixer la base, dégager la trajectoire, garder la coupure 24 V accessible sans passer près du volant. Après branchement et fin du cycle initial, vérifier wd_status (wd24, idle, état 0, stops positif). Ne pas lancer si le volant bouge encore. Une seule commande manuelle par démarrage, `wd24_run 200 CONFIRM` (100 cycles) ou `wd24_run 500 CONFIRM` (250 cycles). La commande sans durée est refusée. Ne pas toucher le volant. Couper immédiatement le 24 V en cas de mouvement inattendu, de perte de contrôle ou de défaut. Ne pas utiliser le bouton du volant comme coupure matérielle.

La boucle fixe et le watchdog 100 cycles sont suivis de dix STOP espacés de 50 ms puis du silence OUT. La fenêtre WD24 de 3 000 ms commence au dernier STOP acquitté. Lire wd_status après 5 secondes. target_ms est la consigne théorique et elapsed_ms la durée observée. Sans retrait, le nettoyage commence à 3 000 ms. Le profil USB seul conserve sa fenêtre de 1 000 ms. Après retrait USB, état 4 verrouillé. return_epoch indique le retour des entrées, stop_epoch la fin du STOP/F5. Comparer les deux à epoch et start_epoch. peak_delta_raw est le plus grand écart brut échantillonné depuis le départ, y compris après reconnexion, sans observation pendant la coupure. Un zéro ne prouve aucune absence de mouvement ou de couple. Couper le 24 V après la lecture et débrancher le volant. Ne pas réarmer automatiquement.

WD24 — queued confirme uniquement la mise en file. Si cycles reste nul, consulter result dans wd_status. wheel_off_center indique une position hors fenêtre, pedal_not_released une des trois pédales sous 250, button_held un bouton ou le pavé actif, stale_report un rapport âgé de 200 ms ou plus. queue_timeout et epoch_changed signalent un rejet avant exécution. Aucun refus ne valide un essai.

### LED et silence HID avec SOF — S3 seul, 24 V physiquement débranché

Profil expérimental RC_G29_LED_SILENCE=ON, incompatible avec les deux autres options watchdog. ESP-IDF 5.4.2, contrôleur USB OTG dédié au G29 sans hub. La console UART reste disponible. Aucune commande de couple. Le logiciel ne mesure pas le 24 V.

Après STOP initial, vérifier wd_status (led_sof, idle, stops positif). Envoyer une seule commande parmi led_run 0 24V_OFF, led_run 200 24V_OFF et led_run 500 24V_OFF. Le premier essai désactive explicitement le watchdog. Pour tous les essais, arrêter les lectures IN, attendre le drainage EP0 et IN, activer la boucle fixe et les cinq paires de LED (F8 12 1F), attendre 750 ms puis envoyer 0A avec 0, 100 ou 250 cycles. Après le dernier ACK, laisser le port actif pour les SOF, sans relancer IN, OUT ou contrôle HID. Après 5 s lire wd_status. Débrancher le G29, redémarrer la station et rebrancher le G29 avant le prochain essai. Garder le 24 V débranché jusqu’au retrait du profil.

window_complete indique trois secondes sans suspension détectée. unexpected_suspend invalide la mesure. Le contrôleur génère les SOF normalement, sans mesure électrique du bus. Filmer les LED et comparer les durées au témoin en tenant compte des 750 ms initiales. Aucun résultat LED ne valide une coupure de couple.

### DEV-07 — G29_RAMP_QUAL, transport seul

Débrancher physiquement le 24 V avant de connecter le G29. La S3 ne mesure pas cette tension. Le profil envoie une vraie commande Download and Play. Ne jamais remettre le 24 V avec ce profil ou une session USB encore active. Débrancher aussi le G29 après chaque essai.

Depuis firmware/station-s3, compiler avec idf.py -B build-ramp -D IDF_TARGET=esp32s3 -D G29_RAMP_QUAL=ON build. Vérifier ramp_status (idle, stops positif), centrer et relâcher les commandes. Envoyer get_report puis ramp_run + 24V_OFF ou ramp_run - 24V_OFF. Un seul essai par démarrage. Lire ramp_status après une seconde. ffb_stop interrompt la séquence.

Logitech Classic v1.6 §3.2.10, tables 42–43. Boucle fixe demandée, F0, quatre pas d’une unité vers 128, T=10. Durée théorique 80 ms. STOP logiciel demandé à 120 ms du callback RAMP, puis restauration de boucle, STOP et F5. En cas de défaut, arrêt prioritaire, restauration non garantie. usb_complete valide uniquement les transferts. Les ACK et elapsed_ms ne mesurent ni le couple ni la durée interne. Aucune autorisation moteur. Le test natif g29_ramp couvre les deux signes, le débordement temporel, les refus et les interruptions.

### DEV-07 — G29_RAMP24, qualification physique sur banc

Profil expérimental distinct, G29 046D:C24F bcd 6401. Aucun armement véhicule. Aucun essai au démarrage. La S3 ne mesure ni la tension 24 V ni le couple. Une panne de la S3 ou du lien USB peut empêcher le STOP logiciel. L’interrupteur manuel ne garantit aucun délai de coupure.

#### Préparation

1. Déconnecter la traction du véhicule. Débrancher le G29 et couper le 24 V. Fixer la base, laisser la jante entièrement libre de tourner, dégager câbles, mains et objets. Vérifier la coupure physique accessible sans passer devant la jante. Prévoir une personne dédiée à la coupure pendant les commandes.
2. Depuis firmware/station-s3 sous ESP-IDF, exécuter les commandes suivantes.

```powershell
idf.py -B build-ramp24 -D IDF_TARGET=esp32s3 -D G29_RAMP24=ON build
idf.py -B build-ramp24 -p COM6 flash
python -m serial.tools.miniterm COM6 115200
```

3. Vérifier ramp_status avant alimentation. Seul le profil G29_RAMP24 convient. Brancher le volant, mains dégagées, puis alimenter le 24 V. Attendre la fin de l’autocalibration et du STOP initial. Couper en cas de calibration anormale, butée persistante, mouvement inattendu ou perte de console. Ne jamais retenir la jante.
4. Contrôler status, decoded et ramp_status. Attendre native_ready, report_valid true, direction cohérente au centre, pédales relâchées, aucun bouton, idle, state 0, stops positif et errors 0. Si nécessaire demander get_report. Ne pas forcer une entrée invalide.

#### Essai unique

1. Démarrer l’enregistrement avant la préparation. Envoyer ramp24_prepare puis, une seconde après, ramp_status. Attendre ready. La préparation n’envoie aucune rampe. Stabilité exigée pendant 500 ms, écart maximal de 48 unités brutes du point initial pendant toute la préparation. Délai total de 10 s depuis la préparation.
2. Uniquement si ready et zone libre, envoyer ramp24_run + CONFIRM. Une seule rampe F0 de quatre unités vers le neutre, sans rafraîchissement. Les signes indiquent les commandes, pas le sens mécanique. Tout bouton, pédale, perte de fraîcheur ou écart observé supérieur à 365 unités brutes interrompt la séquence. Ces limites dépendent des rapports reçus. ffb_stop demande un arrêt, sans remplacer la coupure matérielle.
3. Couper immédiatement le 24 V en cas de comportement anormal, effort persistant, bruit inhabituel ou blocage. Sinon couper le 24 V dès la fin de l’essai. Lire ramp_status sur la console en laissant l’USB connecté. Conserver le relevé et le film. Aucun nouvel essai après anomalie avant analyse.
4. Pour l’autre signe, seulement après analyse du premier essai, couper le 24 V, débrancher le G29, redémarrer la S3 et reprendre toute la procédure avec ramp24_run - CONFIRM. Ne pas changer le gain. Ne jamais débrancher l’USB ni provoquer un plantage sous couple.

#### Critères et limites

- sequence_complete, fixed_ack et ramp_ack à 1, stop_request_ms proche de 120, stop_ack_ms entre la demande et 150, cleanup_ack à 1, errors 0 et state 0 décrivent uniquement la séquence USB. Les temps partent de la soumission RAMP. Un ACK tardif ne repousse pas l’échéance. late_stop, expiration, interruption ou erreur invalident l’essai.
- samples et peak_delta_raw mesurent des rapports de position et le déplacement signé maximal observé pendant la fenêtre. Un zéro ne prouve rien sur le couple. Filmer à 120 ou 240 i/s pour le mouvement. Une absence de mouvement est non concluante.
- Pour qualifier l’extinction, utiliser un banc instrumenté avec capteur de couple adapté, sans maintien manuel, avec protections et coupure indépendante. Enregistrer le couple à au moins 1 kHz et les trames USB sur une même base de temps. Mesurer le bruit au repos, repérer la réception RAMP puis le premier STOP. Vérifier un signal distinct du bruit, un retour durable dans la bande de repos autour de 80 ms avant STOP et une marge supérieure à l’incertitude de synchronisation. Comparer les signes. Sans signal exploitable, ou si le retour coïncide avec STOP, résultat non concluant. La présence d’un STOP ne démontre pas la sûreté lors d’une panne de la S3. Ne pas supprimer ce STOP pour tester.

### DEV-07 — G29_RAMP24_V2, acquisition HID à 100 Hz

Même banc, mêmes précautions, commandes et amplitudes que G29_RAMP24. Construire depuis firmware/station-s3 avec idf.py -B build-ramp24-v2 -D IDF_TARGET=esp32s3 -D G29_RAMP24_V2=ON build puis idf.py -B build-ramp24-v2 -p COM6 flash. Vérifier G29_RAMP24_V2 avant mise sous tension. Ne pas activer les anciennes options en parallèle.

Pendant la préparation et la mesure, le client programme GET_REPORT toutes les 10 ms si EP0 est disponible. Pas de rafale de rattrapage. Interrupt IN reste actif. La cadence réelle dépend de la tâche et du G29. Après la mesure, retour au comportement normal. Aucun transfert supplémentaire de force. STOP demandé à 120 ms de la soumission RAMP.

Lire ramp_status et ramp_trace après une seconde. Les 42 cases ms_raw donnent [temps relatif en ms, position brute] ou null si le rapport manque. Dernière position observée par créneau de 10 ms, sans interpolation. pre couvre les 100 ms avant soumission, samples les 120 ms suivantes, post les 200 ms à partir de +120 ms, y compris le nettoyage. Cibles respectives 10, 12 et 20. Le STOP effectif est à comparer à stop_request_ms et stop_ack_ms. Horodatage par la tâche hôte, pas par le capteur. max_gap_ms inclut les bords de la fenêtre de 120 ms. min_delta_raw et max_delta_raw incluent zéro et tous les écarts observés pendant cette fenêtre par rapport à origin_raw à la préparation. Une trace plate ne mesure pas le couple. En cas d’interruption ou d’erreur, écarter la trace.

Pilotes consultés pour comparaison
- https://codebrowser.dev/linux/linux/drivers/hid/hid-lg4ff.c.html — FF_CONSTANT envoyé via le type Classic 0x08.
- https://github.com/berarma/new-lg4ff/blob/master/hid-lg4ff.c — lg4ff_calculate_ramp et stop_at gérés par l’hôte. Aucun de ces chemins ne valide la rampe autonome 0x09 sur le firmware 6401.

### DEV-07 — Initialisation G29_RAMP24_V2 après passage en C24F

Comparaison des pilotes au 20 décembre 2026. La sélection du mode natif est distincte du démarrage des effets. Les deux pilotes emploient F8 09 05 01 01 00 00 pour la bascule avec détachement. Aucun changement de cette commande sur la station.

| Étape | Linux hid-lg4ff | new-lg4ff | Banc V2 corrigé |
|---|---|---|---|
| Ressort par défaut | F5 | F5 | STOP F0 puis F5 |
| Plage physique G29 | 900° | 900° | F8 81 84 03 00 00 00, sans toucher à la course logique du CYD |
| Boucle | Pas de réglage dans lg4ff_init | 0D 00 par défaut, 0D 01 en option | 0D 00 au départ puis 0D 01 seulement pour la rampe |
| Emplacements | 13 pour une consigne constante nulle | F0 constant au neutre 11 00 80 00 00 00 00 puis 23, 43, 83 | F0 arrêté, arrêt explicite F1 à F3 avant réglage de plage |
| Gain | Pas de commande USB d’activation dans cette initialisation | Deux gains logiciels à 0xffff | Aucun gain USB ajouté |
| Production de force | FF_CONSTANT via type 08 | Rampe calculée côté hôte et cumulée sur la constante de type 00 | Essai ponctuel du type 09 inchangé |

Ordre émis au démarrage du profil uniquement, avec remplissage à zéro sur sept octets, un transfert à la fois. 13 → F5 → 23 → 43 → 83 → F8 81 84 03 → 0D 00. Aucun Download and Play au démarrage. La désactivation du ressort ne désactive pas les effets personnalisés. La normalisation des emplacements et de la plage est une précaution de reproductibilité, sans preuve qu’elle rende 09 compatible. Aucun changement des paramètres de calibration, du STOP de secours, de l’échantillonnage ou de l’amplitude.

Contrôle initial avec 24 V physiquement débranché. Attendre ramp_status avec stops=1, state=0, errors=0. Le compteur stops compte une séquence complète, pas les sept transferts. Une erreur d’initialisation interdit la préparation. Les arrêts suivants gardent la paire 13 puis F5. Vérifier le test natif g29_ramp24_v2 avant reprise du protocole physique. Un acquittement USB ne qualifie pas le couple.

Références de comparaison, sans reprise de code des pilotes
- [Linux hid-lg4ff.c](https://github.com/torvalds/linux/blob/1e61db4fe7c354e8414e0ea90424301678ab0d41/drivers/hid/hid-lg4ff.c), lg4ff_init, lg4ff_set_autocenter_default, lg4ff_set_range_g25 et traitement de FF_CONSTANT.
- [new-lg4ff](https://github.com/berarma/new-lg4ff/blob/2092db19f7b40854e0427a1b2e39eda9f8d0c3cd/hid-lg4ff.c), lg4ff_init, lg4ff_init_slots, lg4ff_update_slot, lg4ff_set_gain et lg4ff_calculate_ramp. F3 est utilisé à la déinitialisation, pas pour activer le moteur.
