# Tableau de bord CYD — conception v0.5

**Migration G29 (18/12/2026) :** le G29 est la cible unique ; les mappings, qualifications et références DFGT ci-dessous sont historiques et ne font pas foi pour le G29. Voir [spécification prioritaire](g27-migration.md). Aucun ARM/FFB avant qualification G29.


**Formats wire :** le [contrat v5 strict candidat, §4](contracts.md#4-uart-cyd-v5--snapshot-complet) prime sur les tailles/sous-pages historiques v4 ci-dessous : payload SNAPSHOT 97, décodé 125, COBS 126 + séparateur, CAL_IMU=5 avec miroir de validité et QUERY hors service 0/0 frais <300 ms. v1–v4 rejetées en production ; les fixtures v4 restent une régression, pas un repli. Aucun gel S1 avant revue indépendante.

**Évolution propriétaire du 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md) requis pour la prochaine cible. Les interdictions IMU distante ci-dessous décrivent le socle v4 historique uniquement ; l'extension v5 reste à geler par DEV-02 avant S1. Les autres opérations véhicule restent exclusivement locales, aucune commande d'actionneur distante.


## Objectif
Combiné d'instrumentation 2,8 pouces fixé à la base immobile du Driving Force GT. ESP32-2432S028 déjà possédé. Le poste final reste autonome : volant, pédales, alimentation d'origine, boîtier CYD + ESP32-S3, alimentation 5 V indépendante. La vidéo Caddx est hors périmètre.

## Répartition
Le CYD (ESP32 classique + TFT 320x240) n'a pas d'USB host natif. Il ne pilote ni la voiture ni le moteur du volant. Le S3 gère le G29, FFB, radio, états de sécurité et paramètres persistants. Le CYD est une IHM déportée câblée. Pas de deuxième radio Wi-Fi : désactiver Wi-Fi/BLE du CYD. UART remappé exclusivement, UART0 réservé au diagnostic/flash.

```mermaid
flowchart LR
  P[Pédales] --> W[G29]
  W <-->|USB axes boutons et FFB| S[S3 maître]
  S <-->|UART 3,3 V| D[CYD écran]
  S <-->|ESP-NOW chiffré| C[ESP32 Rustler]
  C --> I[Servo ESC]
  G[IMU] --> C
  A[Bloc Logitech 24 V] --> W
  B[Alimentation 5 V] --> S
  B --> D
```

## Liaison locale S3 - CYD
UART 115200 8N1, fils courts (<30 cm cible), TX/RX croisés et masse. Sur S3 N16R8 double USB-C : GPIO17 TX et GPIO18 RX, à confirmer physiquement sur la carte reçue. Croiser vers GPIO22 RX et GPIO27 TX du CYD, masse commune. Sur CYD, CN1 GPIO22 RX et GPIO27 TX (si GPIO22 non routé sur CN1, utiliser P3 GPIO22 après mesure de continuité). Vérifier que les deux broches sont libres sur la variante. Ne pas utiliser GPIO21 rétroéclairage ni GPIO35 en sortie. Résistances série 220–330 ohms facultatives, aucune tension 5 V sur GPIO. Ne pas connecter le 3V3 entre cartes. UART1 ou UART2 remappé, pas UART0 de debug/flash.
Alimentation : source 5 V régulée 2–3 A partagée via distribution USB protégée, chaque branche dédiée. S3 N16R8 : alimentation par USB-UART, adaptateur OTG sur USB natif. Vérifier VBUS, courant disponible, protection et absence de retour de tension avant G29 ; si nécessaire interface host externe protégée. Ne pas appliquer les commandes de sélection VBUS de l'ancienne carte USB-OTG. Voir ../hardware/BOARD_PROFILE.md. Pas de double alimentation. CYD 5 V via son connecteur USB ou VIN 5 V confirmé, jamais via CN1 3V3. Pas de 24 V dans le boîtier, alimentation originale intacte. Tester brownouts avec volant actif et écran à pleine luminosité. Sur le banc, programmer avec source unique.

## UX 320x240 paysage

La [spécification UX v0.2](ui-preview.md) complète cette section : cinq pages accessibles directement, édition, alertes et [maquettes historiques SVG](ui/cyd-wireframes.svg) et [Rapides V4](ui/cyd-rapides-v4.svg). Elle précise la navigation et les tests DEV-02/06/08/14/15/16/17/21 sans modifier les limites de sécurité. MVP : tactile désactivé, même désarmé ; les champs UI sont spécifiés dans contracts.md v4.
Style OEM sport : fond anthracite, chiffres clairs, accent cyan ; vert uniquement état prêt/actif, rouge défaut/stop, ambre avertissement. Pas d'animation bloquante ni de texte minuscule. Écran non tactile dans le MVP ; tactile éventuel hors MVP. Afficher des valeurs réellement mesurées, pas de fausse vitesse.

### Page conduite (écran par défaut)
- Bandeau 24 px : état véhicule DISARMED/ARMED/FAILSAFE, liaison, FFB actif/off.
- Zone centrale : gain FFB utilisateur 0–100 % (fraction du plafond de couple calibré, pas du moteur), profil actif, barre de force signée instantanée séparée.
- Bas : barres accélérateur et frein, direction signée, qualité radio (RSSI/âge télémétrie). Batterie affichée en V uniquement si mesurée ; sinon « -- V ». Pas de compteur km/h tant que vitesse non mesurée.
- Défaut : bandeau persistant STOP/LIAISON PERDUE, données périmées grisées, couple 0 demandé par maître. Démarrage CYD sans maître : « STATION INDISPONIBLE », aucun faux ARMED.
- Option page télémétrie : ay en m/s², lacet deg/s, pertes, RTT estimé à partir d'écho, tension, état IMU et PWM. Unités lisibles.

### Pages réglages
Gain du profil actif, recentrage, amortissement, effort latéral, lacet, bosses, profil, luminosité. Paramètres sensibles : plage volant, calibration pédales et limite accélération uniquement désarmé ; limites servo/ESC et plafond couple en service local uniquement, moteur déconnecté pour calibration des sorties. Les valeurs 0–100 % règlent chaque coefficient dans une plage validée, jamais au-delà des plafonds du maître. Pas de réglage permettant de contourner le failsafe.
Profils initiaux : SOFT 30 %, ROUTE 50 %, TERRE 40 % de gain, effets différenciés selon [driving-profiles.md](driving-profiles.md). Comparaisons synthétiques exécutées, aucune validation physique. Modifier les effets uniquement désarmé ; changement profil/gain/luminosité armé NORMAL si qualifiés, transition profil progressive 500 ms. Baisse et OFF prioritaires.
Plafond initial Umax=0.05 sur banc, ensuite au maximum 0.15 après validation (cf. force-feedback.md). u_out borné par Umax * gain/100, avec arrêt immédiat prioritaire ; 100 % signifie plafond validé et non moteur pleine puissance. Gain initial 30 %. Réduction immédiate si la nouvelle limite est plus basse, montée lissée.

## Commandes G29 (UX à valider pour G29)

> **Le G29 dispose de 11 boutons sur le volant + 4 sur le levier de vitesses + 2 palettes**

- D-pad gauche/droite : cycle Conduite, Réglages rapides, FFB avancé, Télémétrie, Système ; armé NORMAL : Conduite/Rapides/Télémétrie ; Rapides n’autorise que baisse du gain, hausse qualifiée, profil et luminosité qualifiés. En DEGRADED_CYD, aucune navigation. Haut/bas sélectionne les lignes. Pas de menu principal obligatoire.
- **Note :** Le G29 possède bien une molette rouge crantée avec bouton central (correction 18/12/2026) ; le mapping HID exact sur Conduite reste à qualifier via `tools/g29_qualification.py`. Enter : accès rapide réglages NORMAL, ouvrir/valider. Rond : retour/annulation ; Triangle : accueil immédiat. D-pad verrouillé en édition.
- Carré : FFB OFF unidirectionnel ; réactivation explicite uniquement désarmé. START : ARM volontaire après maintien ~1 s et interverrouillages ; SELECT : désarmement immédiat ; bouton dédié STOP G29 (à confirmer DEV-08) : STOP prioritaire ; palettes G29 : disponibles pour mapping. PS : demande mode dégradé après STOP et conditions v4 ; autres boutons réservés/inactifs.
- Le maître interprète les rapports HID, pas le CYD. Capturer tous les boutons, combinaisons et relâchements DEV-06/08 ; confirmer GT et SELECT accessibles sur débattement autorisé. Si non reconnu/inadapté, bloquer validation et soumettre remappage au propriétaire. Aucune reprise automatique. Arrêt physique obligatoire.
- STOP/SELECT/Carré indépendants des pages et prioritaires sur l'édition ; ARM ne résulte jamais d'une action de menu. La traduction du désarmement et les champs UI sont spécifiés dans contracts.md v4, à revoir par DEV-02 sans modification unilatérale. Voir [règles détaillées](ui-preview.md).

## Contrat local v4 (distinct du protocole ESP-NOW)
La [spécification normative](contracts.md#4-uart-cyd-v4--snapshot-complet) remplace les anciens formats v1/v2/v3. UART 115200 8N1, COBS + CRC16, trame décodée <=128 octets. Header 26 octets, CRC 2, HELLO 28, SNAPSHOT complet 109, DIAG 68, UI_STATUS 41. Snapshot contient configuration, édition, valeurs/validités, états locaux/distants, défauts et révisions. Aucun UI_CONFIG séparé ; aucune commande CYD vers véhicule. Epoch CYD et boot station identifient le lien ; status confirme un snapshot réellement rendu. 20 Hz cible, status 5 Hz, DIAG optionnel 5 Hz. À 500 ms sans snapshot afficher indisponible, à 1000 ms sans rendu sain station STOP. Le diagnostic ne rafraîchit pas la santé. Mode banc sans CYD explicite, roulage sans écran uniquement en DEGRADED_CYD explicitement acquis et qualifié selon driving-v4.md. Voir [fixtures](../tests/fixtures/contracts/v4.json).

## Persistance
NVS maître, record ordinaire schéma 2, autosave désarmé, modifications armées RAM puis confirmation après SELECT sain. Préférence FFB persistée ; force uniquement après ARM neuf confirmé qualifié, marqueur durable avant ARM et verrouillage après défaut/coupure. Aucun mode dégradé persisté, aucun réarmement automatique. Le CYD ne possède pas de configuration faisant foi.

## Implémentation future
firmware/dashboard-cyd (ESP-IDF, esp_lcd et rendu partiel ou LVGL avec buffers par lignes ; choix/version après test mémoire et compilation DEV-01 ; pas de double framebuffer plein écran si RAM insuffisante). Driver ILI9341 ou ST7789 selon carte, rotation et couleurs vérifiées, code non bloquant. Rafraîchir chiffres et barres modifiés seulement. Priorité commandes/FFB/radio sur maître, IHM 10–20 Hz indépendante. Un prototype écran synthétique peut être développé avant validation USB FFB.

## Sources
- https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md (broches et variantes)
- https://randomnerdtutorials.com/esp32-cheap-yellow-display-cyd-pinout-esp32-2432s028r/
- https://www.tinytronics.nl/en/development-boards/microcontroller-boards/with-wi-fi/jingcai-esp32-2432s028r-2.8-inch-tft-lcd-display-320-240-pixels-with-resistive-touchscreen-esp32 (dimensions nominales)
- https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html (référence DevKitC-1, clone à vérifier)
- https://docs.librecorsa.org/porting/wheel-hardware/ (indices de mappage DFGT, à confirmer localement)

## Mappage HID de référence v0.3
[Capture DFGT Control du 29/07/2026](https://github.com/tears-mysthrala/dfgt-control/blob/426d7007a1d40e4d2de5c5873959620f9066ec1c/INPUT-MAPPING.md) : usages HID 15 = pression molette, 17/18 = crans horaire/antihoraire, 16/19 = plus/moins ; 9/10 = Select/Start ; 13/14 = palettes. Ce sont des numéros d'usage HID et non des masques du buffer USB. Le D-pad est un hat. Vérifier format brut, appui/relâchement et impulsions sur notre modèle ; ne pas prendre les masques G923 de LogiWheelHost. Ajouter une page diagnostic axes bruts/calibrés et boutons, défauts USB/IMU et indicateur de saturation FFB, visible à l'arrêt ; la logique de sécurité reste au maître. Verrouillage des paramètres sensibles indépendant de l'écran.

## Calibration guidée
[Procédures v1](calibration.md) : volant/pédales via CYD (5 étapes chacun, capture passive), véhicule/IMU et appairage locaux sur banc. Service isolé distinct de l'exploitation, aucune autorisation RUN ; formats de records et invalidation persistante définis. Le CYD n'émet aucune commande actionneur.

V4 : [driving-v4.md](driving-v4.md) et [maquette Rapides](ui/cyd-rapides-v4.svg). Indicateur indépendant station à qualifier avant mode sans CYD ; pas de choix de GPIO ni perçage sans validation. Contrat CYD v4, payload 81/total 109, champs courbes, préférence, mode, qualifications.
