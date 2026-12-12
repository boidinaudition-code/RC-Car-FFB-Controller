# Protocole radio et logiciel — v4

**Évolution demandée le 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md), 10 étapes, sans PC en usage normal. Socle v4 inchangé pour reproductibilité ; extension v5 à geler/revoir avant S1. Aucun lancement d'agents ni validation matérielle.


**Cible de production : [contrat v5 strict candidat](contracts.md), sections 1–3 et 5–6**, non gelé avant revue indépendante DEV-02 ; v1–v4 rejetées sans repli. La synthèse v4 ci-dessous est historique pour les règles inchangées de conduite et de session, pas une seconde version acceptée. Les [vecteurs v4](../tests/fixtures/contracts/v4.json) restent une régression intacte ; les [vecteurs v5](../tests/fixtures/contracts/v5.json) sont distincts et indépendants du futur codec DEV-03. Ne pas implémenter l'ancien header 24 octets.

## Transport et sécurité

ESP-NOW unicast chiffré, pair MAC autorisé, clés uniques hors Git. Enveloppe radio 32 octets + CRC16, little endian, max 128 octets. HELLO/OFFER/CONFIRM établissent un tuple neuf (nonce station et epoch voiture), commandes 42 octets et télémétrie 68 octets, 50 Hz par sens. STOP et DISARM distincts, ARM one-shot et confirmation voiture avant RUN. Aucun reverse. Vérifier format, tuple, seq, ACK et fraîcheur ; le retour ACK n'atteste pas un mouvement physique. Aucun retry de commande de mouvement. Voir contracts.md pour les offsets et règles exactes.

## Machine d'états (résumé ; [matrice normative](safety-matrix.md))

```mermaid
stateDiagram-v2
  [*] --> BOOT
  BOOT --> DISARMED: autotests et sorties sûres
  BOOT --> FAILSAFE: défaut
  DISARMED --> ARMED: session valide + neutre 500 ms + ARM volontaire
  ARMED --> FAILSAFE: STOP / timeout / défaut
  ARMED --> DISARMED: SELECT DISARM
  FAILSAFE --> DISARMED: cause locale disparue + session neuve + neutre 500 ms
  DISARMED --> FAILSAFE: défaut local
```
Le diagramme représente la voiture ; la station dispose aussi d'ARM_PENDING. En récupération, V revient DISARMED avant S ; START relâché est vérifié côté station uniquement. Priorités, délais inclusifs, défauts simultanés et cas de tests dans safety-matrix.md. La voiture reste neutre après ARM jusqu'au premier RUN valide. Timeout commande 120 ms, télémétrie et progression ACK 150 ms, sur horloge locale. Invalidation session à STOP/DISARM/défaut bloquant armé, aucun réarmement automatique. GT STOP et NC prioritaires, perte câble NC = défaut. Failsafe = ESC neutre calibré, recentrage direction borné, arrêt FFB station ; perte radio = état distant inconnu. Si ESC ne s'arrête pas sur perte d'impulsion, suspendre roulage jusqu'à protection indépendante. Le véhicule peut continuer en roue libre ; arrêt physique accessible obligatoire.

## Direction et pédales
Calibration des axes min/centre/max et inversion ; zone morte initiale 2–3 %. Frein prioritaire : accelerator ignoré si brake > seuil. PWM initial 50 Hz (période 20 ms) sous réserve de qualification ; neutre et bornes uniquement mesurés et validés, aucune impulsion hypothétique autorisée. Calibration servo/ESC séparée. Ne jamais forcer les butées servo ; déterminer min/max réels à faible vitesse. Exemple direction us = centre + steering*(limite gauche ou droite-centre), convention signée vérifiée. Le mode Traxxas Sport/Training peut interpréter un signal sous neutre comme frein puis marche arrière ; identifier l'ESC et sa logique avant activation.
MVP sans marche arrière : station et véhicule limitent indépendamment l'accélération à 20 % maximum de la course calibrée (radio 0..200 millièmes) ; aucun flag reverse ; pour freinage proportionnel actif qualifier localement un mode ESC sans marche arrière sur toutes séquences et pertes ; tant que non qualifié, frein pédale = neutre. V2 marche arrière optionnelle avec bouton dédié, vitesse nulle confirmée et séquence ESC conforme, jamais en répétant aveuglément le frein.

## Tâches/logs
Véhicule : IMU, contrôle PWM matériel, radio RX/TX, sécurité timer/watchdog, logs. Poste : lecture USB non bloquante, commande périodique, modèle FFB, télémetrie RX, journal. Format JSONL canonique selon log-format.md ; CSV export dérivé DEV-19, identifiants de session pseudonymisés (jamais nonce brut), seq, ack, dt, rssi, axes IMU, wheel, pedals, pwm, state, fault, u. Enregistrer pertes, latences et clipping. Ne pas retarder la boucle pour écrire un log. Les versions et paramètres calibrés doivent être enregistrés dans le journal.

V4 : radio 42/68 octets inchangée hors version. La station envoie direction exponentielle et accélération progressive selon driving-v4.md, neutralité pré-courbe ; aucune commande reverse ou mode dégradé radio. Voiture applique limites locales et frein prioritaire qualifié.
