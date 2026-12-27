# DEV-07 — G29_FFB_SUPERVISED_V4_6

## Objet

La commande `center native 24V_OFF` demande une activation seule par 14 00 00 00 00 00 00, sans réécriture FE 0D. Le pilote programme F5 puis 13 après 60 ms, sous réserve de fonctionnement de la S3 et du lien USB. Le premier STOP de démarrage est conservé. Aucune mesure ni restauration des réglages d'usine. L'appareil peut conserver des réglages antérieurs. Cette commande est destinée à la qualification USB avec alimentation moteur physiquement débranchée. Le texte 24V_OFF est une déclaration de l'opérateur. La S3 ne mesure pas la tension et ne peut pas plafonner le gain mémorisé par le G29.

## Installation

Fermer Miniterm, débrancher le 24 V et l'USB du volant. Depuis firmware/station-s3 dans ESP-IDF 5.4.2, conserver la NVS et le CYD.

    idf.py -B build-supervised-v46 -D SDKCONFIG=build-supervised-v46/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_6=ON build
    idf.py -B build-supervised-v46 -D SDKCONFIG=build-supervised-v46/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_6=ON -p COM6 flash
    python -m serial.tools.miniterm COM6 115200 --eol CRLF --echo --exit-char 24

## Qualification USB

1. Base fixée, voiture hors tension, jante dégagée, coupure 24 V accessible. Démarrage normal sans native_once. Laisser le cycle de calibration se terminer sans toucher la jante. Vérifier get_report puis sv_status. Attendre healthy=1, stop_ok=1, boot_stop_ok=1, native_live=0, trial_id=0 et errors=0. Acquitter uniquement un défaut identifié puis vérifier fault=none.
2. CYD sur Conduite, paramètres sauvegardés. Activer steer_display_on puis vérifier decoded. Le capteur exige le 24 V pendant la préparation dynamique. Exécuter pulse_prepare et suivre gauche, droite, retour au centre. Ne lancer aucune commande d'effet pendant cette étape.
3. À READY, couper puis débrancher physiquement le 24 V tout en gardant la liaison USB. Vérifier sv_status. Le capteur peut se figer. Une valeur centrée ne prouve ni l'absence de tension ni la position réelle. Si la liaison change, que READY expire ou que le 24 V reste incertain, annuler avec ffb_stop et interrompre l'essai.
4. Uniquement avec le moteur hors tension, pendant la fenêtre READY de 30 secondes, envoyer une seule fois `center native 24V_OFF`. Ne pas envoyer de liste. Première session native normale, premier essai uniquement. Aucune superposition ni répétition NEXT. ffb_stop et center off restent prioritaires.
5. Contrôler sv_status. Attendre method=enable_only, enable_only=1, config_ack=0, play_tx=14000000000000 dans le résultat série, play_ack=1, stop_ack=1, stop_ok=1, errors=0. level=0 signifie que le firmware n'a transmis aucun réglage de gain. Aucun mouvement n'est attendu. Les acquittements ne prouvent pas le retour physique du ressort.
6. Maintenir le 24 V débranché et déconnecter l'USB du G29 avant toute remise sous tension. Ne pas restaurer le 24 V dans une session où la position a pu se figer.

## Recentrage personnalisé

Dans une session normale séparée, `center on` reste l'alias de `center 1 60`. Les réglages `center S T`, l'aperçu sans émission et les superpositions `mix` conservent les limites de la [V4.5](g29-ffb-supervised-v4-5.md). Ne pas confondre avec native_once qui laisse le ressort natif en place au démarrage.

Tests sur doubles USB et revue statique. La validation matérielle reste ouverte.
