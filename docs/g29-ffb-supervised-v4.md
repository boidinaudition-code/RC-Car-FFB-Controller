# DEV-07 — G29_FFB_SUPERVISED_V4

Profil de qualification USB sur banc isolé, G29 046D:C24F révision 6401. Ne pas utiliser en conduite. La V4 peut émettre une vraie commande de force constante. Pour la première qualification débrancher physiquement le 24 V avant le flash et le laisser débranché pendant tout l'essai. Voiture hors tension, CYD connecté en page conduite. Ne jamais remettre le 24 V sur une session d'essai, même après un STOP confirmé. Débrancher aussi l'USB du volant en fin d'essai.

Le signal envoyé est le niveau brut 129 ou 127 autour du neutre 128. Référence de protocole consultée [Linux hid-lg4ff](https://codebrowser.dev/linux/linux/drivers/hid/hid-lg4ff.c.html#451). La durée demandée de 60 ms est assurée par le logiciel de la S3. En cas de panne, l'effet pourrait persister. Ni les LED, ni les accusés USB, ni le watchdog de la S3 ne démontrent la coupure du couple. L'interrupteur manuel reste indépendant du logiciel. Aucun essai sous tension moteur n'est qualifié par cette procédure.

## Construction

Dans firmware/station-s3 depuis ESP-IDF 5.4.2, sans effacer la NVS

    idf.py -B build-supervised-v4 -D SDKCONFIG=build-supervised-v4/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4=ON build
    idf.py -B build-supervised-v4 -D SDKCONFIG=build-supervised-v4/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4=ON -p COM6 flash
    python -m serial.tools.miniterm COM6 115200 --eol CRLF --echo --exit-char 24

Le test PSRAM au démarrage reste désactivé comme en V3. Les injections et les commandes LED sont exclues. Aucune commande de force au démarrage, à la reconnexion, par le CYD ou pendant la calibration.

## Essai de transport

1. Vérifier la déconnexion du 24 V. Relâcher boutons et pédales. Centrer le volant sur le centre enregistré. Saisir get_report puis sv_status. Vérifier le profil V4, healthy=1, boot_stop_ok=1, errors=0. En cas de défaut reset connu après un essai précédent, sv_ack puis sv_status. Si défaut inexpliqué, interrompre.
2. Saisir steer_display_on si nécessaire, vérifier validity puis decoded. Vérifier les jauges du CYD et la position. La fenêtre de centre est de ±800 unités brutes. Vérifier que les réglages sont enregistrés.
3. Saisir pulse_prepare, puis sv_status. Attendre phase ready. Dans les dix secondes, saisir une seule fois pulse_run + CONFIRM. Ne pas coller les commandes en bloc. L'autre sens utilise le signe moins lors d'une nouvelle session. ffb_stop demande un arrêt prioritaire et annule une préparation.
4. Attendre une seconde puis sv_status. queued indique uniquement la mise en file. Attendre phase done, sign 1, play_ack 1, stop_ack 1, stop_ok 1, errors 0, locked true et output_enabled false. Le défaut trial interdit une seconde tentative. Au redémarrage, la NVS conserve un verrou reset. Ne pas réarmer automatiquement.
5. Conserver le JSON complet. Si abort, STOP absent, déconnexion ou valeur incohérente, laisser le 24 V coupé. Un output_enabled vrai après perte de transport signale une commande dont l'arrêt reste incertain. Couper la liaison USB du G29 avant toute nouvelle configuration.

## Mesures et limites

Interrogation HID ciblée toutes les 10 ms pendant la capture, avec comptage des rapports réellement reçus, y compris les interruptions. Avant envoi, au moins sept échantillons sur environ 100 ms et variation maximale de 32 unités. Interruption à partir de 30 ms sans rapport ou au-delà de 180 unités de déplacement après envoi. Un bouton ou une pédale interrompt l'essai. Le STOP de slot et la désactivation du recentrage sont prioritaires. stop_request_ms et stop_ack_ms sont relatifs à la soumission de la trame, avec la résolution de la tâche USB. Les extrema sont calculés sur la position brute. Un essai sans mouvement avec 24 V débranché qualifie uniquement le transport.

Tests natifs g29_supervised_v4_test avec faux USB. Deux sens, délais, expiration, retrait, annulation, pédale, bouton, déplacement, manque de rapports, échec de STOP et refus de répétition. La validation matérielle reste séparée.
