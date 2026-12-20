# DEV-07 — G29_FFB_SUPERVISED_V4_1

Banc uniquement. Le profil V4.1 remplace la procédure V4 sur cette branche. Le capteur du G29 testé reste figé après coupure du 24 V. Une position plausible et un rapport USB récent ne suffisent donc pas. Le champ steer_qual de decoded reste un indicateur d'affichage. Seul sensor_ok dans sv_status indique une vérification dynamique récente et une fenêtre de commande ouverte. Ce test ne mesure pas l'alimentation et ne détecte pas une coupure intervenant après le dernier mouvement.

## Build ESP-IDF 5.4.2 depuis firmware/station-s3

Fermer Miniterm, débrancher le 24 V et l'USB du volant. Conserver la NVS et le CYD.

    idf.py -B build-supervised-v41 -D SDKCONFIG=build-supervised-v41/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_1=ON build
    idf.py -B build-supervised-v41 -D SDKCONFIG=build-supervised-v41/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_1=ON -p COM6 flash
    python -m serial.tools.miniterm COM6 115200 --eol CRLF --echo --exit-char 24

## Première qualification sans impulsion

Fixer la base, laisser la jante dégagée, voiture hors tension, CYD sur Conduite, arrêt matériel 24 V accessible sans traverser le volant. Pour la lecture dynamique, alimenter le volant puis connecter son USB. Laisser finir la calibration automatique sans toucher la jante. Vérifier la liberté du volant. Si effort inattendu, couper le 24 V immédiatement.

1. Entrer get_report puis sv_status. Contrôler le profil, healthy=1, boot_stop_ok=1 et errors=0. Acquitter uniquement un défaut expliqué avec sv_ack puis relire sv_status. Exiger fault=none. Entrer steer_display_on puis decoded. Vérifier la variation et revenir au centre enregistré à ±200 unités, pédales et boutons relâchés.
2. Entrer pulse_prepare une fois. Le terminal annonce turn_left, turn_right puis center. Tourner lentement à gauche de 15 à 20 degrés, marquer une courte pause, puis à droite de 15 à 20 degrés par rapport au centre. Les deux seuils exigent trois rapports d'horodatages distincts au-delà de 900 unités. Limite de déplacement ±2500 unités. Chaque étape dispose de 5 secondes. Le terminal affiche chaque seconde le temps restant et delta_raw par rapport au centre. Viser environ −1100 puis +1100 puis zéro. En cas d’arrêt, relever reason. La confirmation dispose aussi de 5 secondes. Respecter les valeurs brutes si les angles diffèrent.
3. Revenir à ±200 du centre, stabiliser au moins 500 ms dans ±48 de la position de référence, au moins 20 échantillons. Relâcher complètement. Vérifier ready puis sv_status, sensor_ok=1, remaining_ms positif, output_enabled=false. Aucune commande automatique de force. Pour le premier contrôle laisser expirer les cinq secondes. Attendre abort et vérifier play_ack=0 et locked=true. ffb_stop annule également.
4. Si le capteur se fige, si le 24 V est interrompu, en cas de perte USB ou d'erreur, ne pas lancer de commande. Couper le 24 V, débrancher le volant USB puis redémarrer la S3 pour un nouvel essai. Ne jamais restaurer le 24 V sur une session conservée.

## Refaire une préparation

Après expiration ou interruption avant toute confirmation moteur acceptée, attendre la fin du STOP et vérifier sv_status (healthy=1, stop_ok=1, errors=0, fault=none, output_enabled=false). Recentrer et relancer pulse_prepare sans redémarrage. Chaque tentative exige le parcours complet. Une confirmation acceptée consomme la tentative moteur même si la suite échoue. En cas de défaut, ne pas réessayer avant diagnostic.

## Fonctions de banc motorisé

Après validation du contrôle précédent, après une nouvelle vérification complète, une seule commande explicite est admise. Ne jamais envoyer les deux ni préparer un collage de plusieurs lignes. Commencer la saisie après READY, puis valider par Entrée dans les cinq secondes. Ne rien pré-saisir. Sans confirmation, aucune impulsion. Les anciennes commandes CONFIRM sont rejetées.

- `p+` ou `pulse_run + MOTOR_CONFIRM` sélectionne le niveau brut 129.
- `p-` ou `pulse_run - MOTOR_CONFIRM` sélectionne le niveau brut 127.

Le neutre vaut 128. Le signe ne garantit pas le sens mécanique. Jante libre et mains éloignées, opérateur à la coupure 24 V. En cas de doute ou de mouvement persistant, couper immédiatement le 24 V. La fenêtre de saisie est de 5000 ms après ready, le reste des 6000 ms est réservé à la file et au contrôle final. Avant envoi, contrôle sur 100 ms avec au moins 7 observations, écart maximal 32 unités. Une perte de rapport de 30 ms en phase prête ou de capture entraîne l'arrêt. Interruption si déplacement supérieur à 180 unités après envoi, bouton ou pédale. STOP demandé à 60 ms par la S3. Une constante Logitech peut persister en cas de perte USB. Aucun délai mécanique garanti. Le watchdog ne remplace pas la coupure physique.

Lire sv_status après une seconde. Vérifier phase done, play_ack=1, stop_ack=1, stop_ok=1, locked=true, output_enabled=false et errors=0. Conserver stop_request_ms, stop_ack_ms, pre, samples, post, max_gap_ms, min_delta_raw et max_delta_raw. trial verrouille la tentative, même sans déplacement. En cas de STOP incertain couper l'alimentation moteur. Ne pas augmenter le niveau pour compenser une absence de mouvement. Aucun essai motorisé validé par les tests natifs.
