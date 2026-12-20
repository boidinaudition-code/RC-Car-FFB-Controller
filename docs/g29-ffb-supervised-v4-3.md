# DEV-07 — G29_FFB_SUPERVISED_V4_3

Profil de banc pour G29 046D:C24F 6401. Les commandes actives peuvent produire un effort réel. Les durées sont des consignes de STOP côté S3. Une panne USB peut laisser un effort actif. Les acquittements ne mesurent ni le couple ni sa disparition.

## Installation

Fermer le terminal. Débrancher le 24 V et l'USB du volant. Conserver la NVS et le CYD. Dans firmware/station-s3 sous ESP-IDF 5.4.2

    idf.py -B build-supervised-v43 -D SDKCONFIG=build-supervised-v43/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_3=ON build
    idf.py -B build-supervised-v43 -D SDKCONFIG=build-supervised-v43/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_3=ON -p COM6 flash
    python -m serial.tools.miniterm COM6 115200 --eol CRLF --echo --exit-char 24

Le test PSRAM au démarrage reste désactivé sur le banc. Les injections de panne sont exclues. Les anciens profils V4, V4.1 et V4.2 restent sur leurs branches.

## Commandes

| Syntaxe | Sens |
|---|---|
| p+ ou p- | Niveau 1 pendant 60 ms |
| p+ N T [linux|new] ou p- N T [linux|new] | N entier de 1 à 6 sur 127, T de 30 à 150 ms par pas de 10 |
| center N T | Recentrage automatique temporaire, N de 1 à 5 % de la consigne Linux, mêmes durées |
| center off ou ffb_stop | Demande prioritaire de désactivation et annulation de la série |
| center_preview N | Affichage seul des octets pour N de 1 à 15 %, aucune émission |
| sv_status | Dernier essai, état et extrema du capteur |

Une seule ligne à la fois, espaces simples (écrire `p- 1 60`, jamais `p-1 60`), sans unité. Hors plage ou syntaxe incomplète entraîne un refus. Le niveau et la durée ne sont jamais mémorisés comme valeurs par défaut. Les paramètres du CYD ne modifient pas ces essais.

Référence [Linux hid-lg4ff](https://codebrowser.dev/linux/linux/drivers/hid/hid-lg4ff.c.html#468). La force constante utilise par défaut le format linux 11 08 avec neutre 80 en hexadécimal. Le suffixe new sélectionne uniquement le format initial 11 00 du [pilote new-lg4ff](https://github.com/berarma/new-lg4ff/blob/master/hid-lg4ff.c#L532-L567). Chaque impulsion est indépendante et se termine par STOP. Aucune mise à jour continue 1C. Aucun choix mémorisé. Les crochets du tableau indiquent un argument facultatif.

Comparer séparément `p+ 1 60 linux` et `p+ 1 60 new` après préparation, avec un STOP confirmé et un retour au centre entre les deux. Vérifier la sortie play_tx issue du tampon USB acquitté (11088180000000 puis 11008100000000). Une absence de mouvement ne justifie pas une hausse automatique. Le champ method de sv_status décrit le réglage de l’essai, play_ack indique la réussite du transfert.

 Le ressort est réglé par FE 0D puis activé par 14 uniquement après confirmation de la configuration. Le STOP du ressort commence par F5 puis 13. L'ordre est inverse pour la constante. La pente entière du ressort vaut zéro sous le plafond de banc. Un retour perceptible n'est pas garanti, en particulier au centre où un ressort idéal n'exerce aucune force. Le réglage numérique ne mesure pas un pourcentage du couple mécanique.

## Procédure

1. Base fixée, voiture hors tension, jante dégagée, opérateur à la coupure matérielle. Laisser le cycle de calibration se terminer sans toucher la jante. Ne pas restaurer le 24 V après une coupure sur une session conservée.
2. Saisir get_report puis sv_status. Contrôler le profil, healthy=1, boot_stop_ok=1, errors=0. Acquitter uniquement un défaut identifié avec sv_ack puis vérifier fault=none. CYD sur Conduite, paramètres sauvegardés, steer_display_on puis decoded. Vérifier la direction.
3. Depuis le centre calibré ±200, sans appui sur boutons ou pédales, saisir pulse_prepare. Suivre turn_left vers −1100, turn_right vers +1100 puis center vers zéro pendant au moins 500 ms. Chaque étape a 5 secondes. La première vérification peut expirer sans impulsion.
4. À READY dégager les mains et conserver la coupure accessible. Une commande explicite par essai. Commencer par reproduire le niveau déjà essayé. Attendre le résultat et NEXT avant toute autre commande. Ne pas coller de liste. Pas de répétition automatique. Ne modifier qu'un paramètre à la fois. Ne pas retenir la jante pour tester le ressort.
5. Le pilote attend les deux confirmations STOP, la fin de la capture puis au moins 500 ms de stabilité avant NEXT. Trois commandes maximum dans la fenêtre initiale de 30 s à partir de READY. NEXT affiche le temps restant. Aucune commande ne prolonge la fenêtre. Si NEXT manque ou si le délai expire, vérifier sv_status. Après done sans défaut, pulse_prepare ouvre une nouvelle vérification sans redémarrage. Une tentative interrompue après acceptation moteur laisse le verrou trial. Le verrou de redémarrage reste mémorisé.
6. Relever trial_id, effect, level, requested_ms, play_ack, stop_ack, stop_ack_ms, min_delta_raw et max_delta_raw. Pour le ressort vérifier aussi config_ack. Un effort inattendu, un STOP incertain ou une perte du lien impose la coupure immédiate du 24 V. Débrancher aussi l'USB du volant avant réinitialisation.

Le plafond initial de 5 % est conservé. Le plafond futur du projet après validation est 15 %, soit au plus 19 niveaux sur 127. Ces niveaux supplémentaires ne sont pas activés. Une hausse au-delà de 5 % nécessite une qualification distincte des limites et de l'arrêt matériel. Aucun résultat de test simulé ne constitue une validation sur le volant.
