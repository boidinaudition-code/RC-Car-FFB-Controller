# Contrat radio et logiciel v1

Spécification de conception, pas d'implémentation livrée. C++ encode/décode explicite little endian, pas de cast de struct. USB série A : 115200 bauds 8N1, trames COBS terminées par 0x00, même contenu radio, CRC16-CCITT-FALSE (poly 0x1021 init 0xffff, test "123456789" -> 0x29b1). La radio utilise également le CRC applicatif pour validation de format, pas pour authentification. ESP-NOW chiffré avec PMK/LMK uniques, pas de secrets commités.

## Enveloppe commune (24 octets avec CRC)
| Octets | Champ |
|---|---|
| 0–1 | magic 0x5243 |
| 2 | version 1 |
| 3 | type 1 commande, 2 télémétrie |
| 4–7 | session uint32 (identifiant frais au démarrage station) |
| 8–11 | sequence uint32, par émetteur |
| 12–15 | timestamp_ms uint32 monotone local, wrap géré |
| 16–19 | ack_seq uint32 dernier paquet distant accepté |
| 20–21 | payload_len uint16 |
| 22.. | payload |
| fin 2 octets | CRC sur header + payload |

Commande payload 8 octets (32 total) : steering int16 -1000..1000 (+ gauche), accelerator uint16 0..1000, brake uint16 0..1000, flags uint16 : bit0 deadman, bit1 demande ARM (front montant), bit2 STOP (prioritaire), bit3 reverse_request (désactivé par défaut). Autres bits à zéro.
Télémétrie payload 24 octets (48 total) : ax, ay, az int16 en centi-m/s² après correction gravité ; gx, gy, gz int16 en dixièmes deg/s ; battery_mv uint16 (0xffff si non mesuré), steering_pwm_us uint16, esc_pwm_us uint16, state uint8 (0 boot,1 disarmed,2 armed,3 failsafe), fault uint8 bits IMU/radio/stop/voltage/PWM ; rssi int8 dBm (-128 inconnu), reserved uint8=0, imu_age_ms uint16. Les accélérations et gyro saturés doivent être signalés par fault IMU. Le compteur timestamp distant ne sert jamais de timer local de failsafe sans synchronisation. ACK sert à vérifier progression aller-retour, pas à relancer des commandes anciennes.

## Contrôle
Commandes 50 Hz, télémétrie 50 Hz, timer monotone local. Vérifier version, longueur exacte, CRC, MAC, session, plages, séquence strictement nouvelle modulo uint32 ; rejeter doublon/retard. Nouveau session => DISARMED et demande de réarmement ; verrouiller session pendant ARMED, accepter changement seulement avec stop ou après timeout. Éviter rejouer un ancien ARM ; une session est négociée à l'arrêt, clés radio réelles. Appairage physique au banc. Callback radio copie la dernière trame dans une file, pas de PWM ou I2C bloquant dans callback.
Passerelle série : trame hôte non rafraîchie >100 ms => ne jamais renvoyer une ancienne commande active, émission STOP puis arrêt/neutral. Le poste arrête si ACK n'avance plus 150 ms ou si USB détaché/entrée invalide. Vérifier cadence réelle des rapports HID DFGT : si périphérique n'émet que sur changement, ne pas confondre immobilité et perte USB ; surveiller l'état de la liaison et tester le débranchement. Heartbeat hôte toutes les 20 ms indépendamment des mouvements, seulement si backend déclaré sain. Si la fraîcheur des données d'entrée ne peut pas être démontrée, pas d'armement.
Télémétrie absente ou IMU en faute : station coupe FFB et demande STOP en V1 ; véhicule localement désarme si défaut bloquant. Watchdogs tâches et brownout actifs ; au reset aucun réarmement automatique.

## Machine d'états
```mermaid
stateDiagram-v2
  [*] --> BOOT
  BOOT --> DISARMED: autotests et PWM neutre
  DISARMED --> ARMED: liaison valide + commandes neutres 500 ms + deadman + ARM volontaire
  ARMED --> FAILSAFE: timeout 120 ms / STOP / deadman relâché / défaut
  FAILSAFE --> DISARMED: cause disparue + neutre + ARM relâché
  ARMED --> DISARMED: arrêt volontaire
  DISARMED --> FAILSAFE: défaut local
```
Vérifier arrêt NC local à chaque cycle. Ouverture = défaut, perte de câble = défaut, jamais redémarrage seul. Failsafe = ESC neutre calibré (ne pas supposer freinage automatique), direction recentrée à pente bornée, couple volant coupé. Si ESC ne s'arrête pas sur perte d'impulsion, suspendre projet jusqu'à protection indépendante. Le véhicule peut continuer en roue libre ; zone de sécurité obligatoire. Le bouton stop logiciel ne remplace pas un arrêt physique.

## Direction et pédales
Calibration des axes min/centre/max et inversion ; zone morte initiale 2–3 %. Frein prioritaire : accelerator ignoré si brake > seuil. PWM initial 50 Hz (période 20 ms), 1500 us neutre seulement hypothèse, limites conservatrices +/-100 us puis calibration servo/ESC séparée. Ne jamais forcer les butées servo ; déterminer min/max réels à faible vitesse. Exemple direction us = centre + steering*(limite gauche ou droite-centre), convention signée vérifiée. Le mode Traxxas Sport/Training peut interpréter un signal sous neutre comme frein puis marche arrière ; identifier l'ESC et sa logique avant activation.
V1 pas de marche arrière automatique : limiter accélération à 20% de la course calibrée, désactiver les demandes de marche arrière ; pour freinage actif choisir un profil ESC sans marche arrière si disponible (ex. Race), sinon caractériser frein et transition à l'arrêt. Sans vitesse validée et mode sûr, frein pédale = neutral uniquement pendant premiers tests. V2 marche arrière optionnelle avec bouton dédié, vitesse nulle confirmée et séquence ESC conforme, jamais en répétant aveuglément le frein.

## Tâches/logs
Véhicule : IMU, contrôle PWM matériel, radio RX/TX, sécurité timer/watchdog, logs. Poste : lecture USB non bloquante, commande périodique, modèle FFB, télémetrie RX, journal. Format CSV monotone : session, seq, ack, dt, rssi, ax/ay/az, gx/gy/gz, wheel, pedals, pwm, state, fault, u. Enregistrer pertes, latences et clipping. Ne pas retarder la boucle pour écrire un log. Les versions et paramètres calibrés doivent être enregistrés dans le journal.
