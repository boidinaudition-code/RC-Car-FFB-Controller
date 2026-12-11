# Tableau de bord CYD — conception v0.5

## Objectif
Combiné d'instrumentation 2,8 pouces fixé à la base immobile du Driving Force GT. ESP32-2432S028 déjà possédé. Le poste final reste autonome : volant, pédales, alimentation d'origine, boîtier CYD + ESP32-S3, alimentation 5 V indépendante. La vidéo Caddx est hors périmètre.

## Répartition
Le CYD (ESP32 classique + TFT 320x240) n'a pas d'USB host natif. Il ne pilote ni la voiture ni le moteur du volant. Le S3 gère le DFGT, FFB, radio, états de sécurité et paramètres persistants. Le CYD est une IHM déportée câblée. Pas de deuxième radio Wi-Fi : désactiver Wi-Fi/BLE du CYD. UART remappé exclusivement, UART0 réservé au diagnostic/flash.

```mermaid
flowchart LR
  P[Pédales] --> W[DFGT]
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
Alimentation : source 5 V régulée 2–3 A partagée via distribution USB protégée, chaque branche dédiée. S3 N16R8 : alimentation par USB-UART, adaptateur OTG sur USB natif. Vérifier VBUS, courant disponible, protection et absence de retour de tension avant DFGT ; si nécessaire interface host externe protégée. Ne pas appliquer les commandes de sélection VBUS de l'ancienne carte USB-OTG. Voir ../hardware/BOARD_PROFILE.md. Pas de double alimentation. CYD 5 V via son connecteur USB ou VIN 5 V confirmé, jamais via CN1 3V3. Pas de 24 V dans le boîtier, alimentation originale intacte. Tester brownouts avec volant actif et écran à pleine luminosité. Sur le banc, programmer avec source unique.

## UX 320x240 paysage

La [spécification UX v0.2](ui-preview.md) complète cette section : cinq pages accessibles directement, édition, alertes et [maquettes SVG](ui/cyd-wireframes.svg). Elle précise la navigation et les tests DEV-02/06/08/14/15/16/17/21 sans modifier le protocole local v1 ni les limites de sécurité. MVP : tactile désactivé, même désarmé ; les nouveaux champs UI sont à figer par DEV-02.
Style OEM sport : fond anthracite, chiffres clairs, accent cyan ; vert uniquement état prêt/actif, rouge défaut/stop, ambre avertissement. Pas d'animation bloquante ni de texte minuscule. Écran non tactile dans le MVP ; tactile éventuel hors MVP. Afficher des valeurs réellement mesurées, pas de fausse vitesse.

### Page conduite (écran par défaut)
- Bandeau 24 px : état véhicule DISARMED/ARMED/FAILSAFE, liaison, FFB actif/off.
- Zone centrale : gain FFB utilisateur 0–100 % (fraction du plafond de couple calibré, pas du moteur), profil actif, barre de force signée instantanée séparée.
- Bas : barres accélérateur et frein, direction signée, qualité radio (RSSI/âge télémétrie). Batterie affichée en V uniquement si mesurée ; sinon « -- V ». Pas de compteur km/h tant que vitesse non mesurée.
- Défaut : bandeau persistant STOP/LIAISON PERDUE, données périmées grisées, couple 0 demandé par maître. Démarrage CYD sans maître : « STATION INDISPONIBLE », aucun faux ARMED.
- Option page télémétrie : ay en m/s², lacet deg/s, pertes, RTT estimé à partir d'écho, tension, état IMU et PWM. Unités lisibles.

### Pages réglages
Gain global, recentrage, amortissement, effort latéral, lacet, bosses, profil, luminosité. Paramètres sensibles (plage volant, limites servo, calibration pédales, plafond couple, limite accélération) accessibles uniquement désarmé, moteur déconnecté pour calibration des sorties. Les valeurs 0–100 % règlent chaque coefficient dans une plage validée, jamais au-delà des plafonds du maître. Pas de réglage qui puisse supprimer le deadman ni le failsafe.
Profils initiaux : SOFT 30 %, ROUTE 50 %, TERRE 40 % (exemples relatifs, pas essais). Modifier un profil uniquement à l'arrêt désarmé ; réduction rapide du gain et FFB OFF toujours autorisées, augmentation/édition détaillée seulement désarmé dans les premières versions.
Plafond initial Umax=0.05 sur banc, ensuite au maximum 0.15 après validation (cf. force-feedback.md). u_out borné par Umax * gain/100, avec arrêt immédiat prioritaire ; 100 % signifie plafond validé et non moteur pleine puissance. Gain initial 30 %. Réduction immédiate si la nouvelle limite est plus basse, montée lissée.

## Commandes DFGT (UX v0.2 approuvée, HID à valider)
- D-pad gauche/droite : cycle Conduite, Réglages rapides, FFB avancé, Télémétrie, Système ; armé : Conduite/Télémétrie seulement. Haut/bas sélectionne les lignes. Pas de menu principal obligatoire.
- Molette rouge : gain ±5 points sur Conduite (hausse interdite armé), ajustement en édition uniquement ailleurs. Enter : accès rapide réglages désarmé, ouvrir/valider. Rond : retour/annulation ; Triangle : accueil immédiat. D-pad verrouillé en édition.
- Carré : FFB OFF unidirectionnel ; réactivation explicite uniquement désarmé. START : ARM volontaire après maintien ~1 s et interverrouillages ; SELECT : désarmement immédiat ; bouton central GT : STOP prioritaire ; palette arrière gauche : deadman maintenu. Autres boutons réservés/inactifs.
- Le maître interprète les rapports HID, pas le CYD. Capturer tous les boutons, combinaisons et relâchements DEV-06/08 ; confirmer GT et maintien palette sur débattement autorisé. Si non reconnu/inadapté, bloquer validation et soumettre remappage au propriétaire. Aucune reprise automatique. Arrêt physique obligatoire.
- STOP/deadman/SELECT/Carré indépendants des pages et prioritaires sur l'édition ; ARM ne résulte jamais d'une action de menu. DEV-02 fige la traduction du désarmement et les champs UI sans modifier unilatéralement le contrat radio/UART. Voir [règles détaillées](ui-preview.md).

## Contrat local (distinct du protocole ESP-NOW)
COBS + CRC16-CCITT-FALSE (même variante que protocol.md), little endian. Trame décodée <=128 octets, en-tête : magic 0x4442 (u16), version 1 (u8), type (u8), sequence (u32), len (u16), payload, CRC (u16). Chaque sens séquence indépendante, compteur wrap, session d'interface renouvelée sur HELLO. Rejeter longueur, CRC, version et champs invalides. Files depth=1 pour snapshots ; file bornée pour événements. Jamais de blocage boucle commande/FFB sur l'écran.
- 0x01 HELLO CYD->maître : boot_id u32 ; maître réinitialise état UI.
- 0x02 SNAPSHOT maître->CYD 10–20 Hz : boot_id maître u32, state u8, fault u8, page u8, selection u8, gain_pct u8, profile_id u8, ffb_permille i16, steering i16, accel u16, brake u16, battery_mv u16 (0xffff absent), ay_cms2 i16, yaw_ddeg_s i16, rssi i8 (-128 absent), flags u8 (bit0 USB OK, bit1 radio OK, bit2 IMU OK, bit3 FFB actif), telemetry_age_ms u16, rtt_ms u16 (0xffff inconnu), param_revision u32. Snapshot complet, pas delta ; valeurs absentes signalées par flags.
- 0x03 UI_CONFIG maître->CYD : param_revision u32, recentrage/amortissement/latéral/lacet/bosses u8 chacun (0–100 relatif), luminosité u8, mode écran u8 ; émis à HELLO et sur modification.
- 0x04 UI_STATUS CYD->maître : boot_id u32, dernière séquence snapshot u32, fault u8 ; heartbeat 5 Hz. V1 pas de commandes venant du tactile, uniquement navigation depuis volant ; une future requête tactile devra être validée par maître désarmé.
- Si snapshot absent >500 ms : afficher écran indisponible. Si heartbeat absent >1 s : maître coupe FFB, désarme et demande STOP pour la version intégrée ; pas de réarmement au retour. En version banc sans CYD, mode explicite bench sans IHM, uniquement désarmé au changement. Un CYD qui continue à envoyer heartbeat mais dont écran est bloqué n'est pas forcément détectable : watchdog de rendu, arrêt physique accessible.

## Persistance
NVS maître, profils versionnés et bornés, défauts prudents si CRC/version invalides. Enregistrer sur validation explicite à l'arrêt ; la baisse rapide armée reste en RAM jusqu'à validation désarmée, pas d'écriture à chaque cran. CYD garde seulement réglages locaux d'affichage éventuels ; pas d'ancienne configuration de couple faisant foi. Au boot, toujours DISARMED, couple 0, ne jamais reprendre automatiquement le roulage.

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
