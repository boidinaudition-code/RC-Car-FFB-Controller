# DEV-07 — G29_FFB_SUPERVISED_V4_4

Comparaison sur banc fixe, voiture hors tension, jante dégagée, coupure indépendante du 24 V accessible. Un effort permanent est possible dès la connexion. Les délais logiciels supposent un hôte fonctionnel. Un acquittement USB ne garantit pas la disparition du couple. Si l'effort est inattendu, la liaison perdue ou le STOP incertain, couper immédiatement le 24 V puis débrancher le volant USB.

## Démarrage

Depuis firmware/station-s3 dans ESP-IDF 5.4.2, volant débranché et 24 V coupé. Conserver la NVS.

    idf.py -B build-supervised-v44 -D SDKCONFIG=build-supervised-v44/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_4=ON build
    idf.py -B build-supervised-v44 -D SDKCONFIG=build-supervised-v44/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_4=ON -p COM6 flash

Le mode normal conserve le STOP complet de la [V4.3](g29-ffb-supervised-v4-3.md). En cas de défaut mémorisé, effectuer une session normale, vérifier le STOP complet, identifier la cause avant sv_ack et vérifier fault=none. Couper ensuite le 24 V et débrancher l'USB du volant avant de remettre la station sous tension. Un défaut persistant interdit l'essai.

## Essai ponctuel

1. Station démarrée sans volant USB, CYD sur Conduite, calibration valide, paramètres sauvegardés, fault=none. Vérifier sv_status. Saisir native_once CONFIRM avant toute connexion. Attendre NATIVE ONCE. La fenêtre de 20 s inclut le changement de mode USB. ffb_stop annule également l'attente.
2. Connecter le G29 alimenté, sans toucher la jante pendant la calibration. En mode natif la S3 envoie 13, 23, 43, 83, F8 81 84 03, 0D avec remplissage nul. Seule la trame F5 est omise. Aucun ordre d'activation du ressort. Pas de garantie qu'il soit présent.
3. Vérifier sv_status après stabilisation. Attendre native_live=1, native_init=1, healthy=1, fault=none, errors=0. stop_ok=0 et boot_stop_ok=0 sont attendus. output_enabled=true indique un effort possible. Ne pas acquitter pendant l'essai. Le délai global de 60 s démarre à l'initialisation USB native, y compris calibration et préparation. Le CYD ne mesure pas le couple.
4. Premier passage sans impulsion. Observer la fin de calibration. Ne pas contrer un effort. Envoyer ffb_stop et vérifier native_live=0, stop_ok=1, output_enabled=false, errors=0. En l'absence de liaison, utiliser la coupure physique.
5. Pour une comparaison séparée, répéter depuis un démarrage propre. Après stabilisation, steer_display_on puis decoded. Vérifier la direction avant pulse_prepare. Gauche, droite, centre, 5 s par étape. Si le ressort gêne le contrôle, annuler. À READY NATIVE uniquement, mains dégagées, une seule commande p+ 1 60 linux ou p+ 1 60 new. Pas de commande automatique. L'échéance globale prime sur READY. Aucune autre intensité, durée ou configuration du ressort dans cette fenêtre. Comparer à une session normale à consigne identique.
6. Relever play_tx, min_delta_raw, max_delta_raw et sv_status. Exiger stop_ack=1 après impulsion, stop_ok=1 et native_live=0. Après arrêt, toute nouvelle préparation relève du mode normal. Une reconnexion ne réactive pas l'essai.

Validation sur doubles USB et revue statique. La calibration physique, le ressort et la suppression du couple restent à vérifier au banc.
