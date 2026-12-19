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

### DEV-07 — qualification active : impulsions et recentrage (banc uniquement)

Les retours du banc ont confirmé STOP + F5 sans erreur, puis l'état READY (8 completions, 0 erreur, entrée fraîche, 0 perte). Cela confirme le transport, pas le mouvement ni le zéro mécanique.

Profil `RC_FFB_PREFLIGHT=ON` uniquement, station seule ; CYD, modèle dynamique de conduite et radio inchangés. Un transfert OUT dédié à EP 01 évite la contention avec EP0 : GET_REPORT continue pendant l'effet. Un seul writer et un transfert OUT en vol ; aucune FIFO de forces. Préparation STOP + F5 à renouveler avant chaque effet, lease 10 s. Deux commandes d'essai :
- `ffb_test 1` / `ffb_test -1` : impulsion 250 ms maximum avant demande de STOP ; amplitude entière ±1 à ±6, refus hors borne. Commencer à ±1 ; si nécessaire augmenter progressivement, jamais au-delà de 6 unités (6/127 = 4,72 % de la plage de commande, pas une mesure de couple).
- `ffb_center +` ou `ffb_center -` : ressort local de 3 s maximum, sans IMU ni télémétrie, à n'utiliser qu'après avoir confirmé le sens physique des impulsions. `+` signifie que la commande positive fait CROÎTRE la valeur brute HID (vers la droite sur ce G29), `-` l'inverse. Centre brut provisoire 33007 ; zone morte 400 ; pente 1 unité/800 unités brutes, plafond ±6, actualisation au plus toutes les 20 ms sans file, hausse d'une unité à la fois, baisse immédiate et inversion via ZERO (13). Aucune sauvegarde de polarité. Ce ressort est un essai du backend, pas le modèle FFB de conduite qualifié.

Départ près du centre 30000..36000, toutes pédales au repos (raw >=250). En cours d'effet, position 27007..39007, mêmes pédales, HID valide et âge <200 ms, même epoch et aucune perte FIFO ; à la première condition non satisfaite STOP (13 puis F5), sans reprise automatique. Perte de santé et défaut OUT verrouillent. STOP explicite prioritaire, y compris si un OUT est en vol ; retirer la qualification par `steer_display_off` demande également STOP. Timeout OUT 100 ms : tenter halt/flush, drainer le callback, clear puis STOP ; essais de récupération uniquement en défaut, état 4 conservé. En cas d'erreur IN/EP0 avec périphérique encore présent, tenter STOP avant fermeture. Sur retrait, aucun nouveau transfert, attendre le drainage. Les API IDF halt/flush/clear peuvent bloquer : voir [ESP-IDF 5.4.2 USB Host](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/usb_host.html). Les délais sont des seuils logiciels, jamais des garanties de coupure mécanique. `output_enabled` indique l'état d'autorisation d'essai, pas un couple mesuré (le ressort peut demander zéro).

Recette DEV-08 : banc isolé, sans véhicule ni traction, volant fixé, espace libre, coupure 24 V accessible immédiatement. Avant tout couple, vérifier STOP et F5 puis obtenir revue indépendante du chemin actif. Si réaction inattendue, défaut ou arrêt non constaté, couper le 24 V, ne pas relancer. Après flash, rétablir `steer_display_on`, STOP puis `ffb_status` (0, deux nouveaux callbacks, pas d'erreur) ; préparer (2), envoyer UNE impulsion dans les 10 s, constater arrêt et signe, puis préparer à nouveau pour l'autre signe. Ne pas lancer le ressort avant que le signe et l'arrêt aient été constatés. Aucun ARM, aucune qualification de conduite, aucun flash CYD.

Validation numérique : tests hôte C++17 `idf_host_test`, `mode_switch_test`, `ffb_bench_test` exécutés avec -Wall -Wextra -Werror -pedantic : PASS. Le nouveau mock couvre EP0 concurrent, bornes, trames exactes de force/STOP/F5, expiration, recentrage et inversion, pédale, fenêtre, perte de fraîcheur, wrap, timeout OUT/récupération, erreur IN et retrait en cours de transfert. Mock != preuve HIL. Build ESP-IDF non exécuté dans le workspace (toolchain absente) ; CI dédiée au profil actif. Validation physique, signe, latence réelle/arrêt, plage 270° et modèle avec IMU restent ouverts.

## DEV-07 — Réglages et calibration du banc G29 6401

Cette évolution nécessite de mettre à jour **station-s3 et dashboard-cyd** ensemble. Le protocole accepte désormais la sélection 5 sur la page 3 (gain global). Le CYD reste un écran UART, la navigation se fait au volant.

- Page 2, choisir P1 (Soft), P2 (Route) ou P3 (Terre). Page 3, haut/bas choisit une ligne. Croix ou clic molette ouvre et confirme, la molette ou le pavé ajuste, Rond annule. Les six valeurs appartiennent au profil actif.
- Page 5, choisir Volant ou Pédales, puis Croix. Garder les axes stables au moins 0,5 s avant chaque validation. Volant horizontal, gauche puis droite sans forcer, retour horizontal, confirmation. Pour les pédales, repos, accélérateur seul à fond, frein seul à fond, repos, confirmation. Rond abandonne avant confirmation. Après confirmation attendre le retour à la liste puis la disparition de « Non sauvegarde » avant de couper. La calibration du centre ne déplace pas mécaniquement le volant.
- Vérification passive après redémarrage, sans essai moteur. Vérifier le profil et les six valeurs, le zéro à l’horizontale, la direction aux deux butées et le retour à zéro des deux pédales. Un enregistrement invalide conserve les valeurs par défaut et bloque les essais. Pas d’effacement automatique de partition.
- Stockage de banc dans rc_station/g29_6401_v1 sur le S3. Un blob de 50 octets contient OrdinaryV2, plage, centre, repos et extrêmes des pédales, gauche, droite et CRC16. Écriture différée de 750 ms hors essai, commit puis relecture. Le statut de qualification et les autorisations moteur restent volatils. Cette sauvegarde de banc est liée au modèle et à la révision, sans identité individuelle ni journal de qualification de conduite. Recalibrer en cas de changement de volant.
- Le ressort de banc explicitement demandé utilise le centre, le gain et le recentrage. L’amortissement réduit uniquement la commande à l’approche du centre. Les impulsions de qualification restent indépendantes du gain. Effort latéral, lacet et bosses sont conservés sans application moteur en l’absence de télémétrie qualifiée. Aucun démarrage FFB depuis le menu. Conserver les exigences de revue indépendante et de qualification DEV-08.
