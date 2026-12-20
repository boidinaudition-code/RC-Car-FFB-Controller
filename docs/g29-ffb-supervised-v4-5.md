# DEV-07 — G29_FFB_SUPERVISED_V4_5

Essais temporaires sur banc, en démarrage normal avec STOP complet. Aucun effet au démarrage ou à l'acquittement. Le mode [native_once de la V4.4](g29-ffb-supervised-v4-4.md) reste distinct et refuse center et mix tant que le ressort d'origine peut être actif.

## Installation

ESP-IDF 5.4.2 depuis firmware/station-s3. Fermer Miniterm, couper le 24 V, débrancher le volant USB. Préserver la NVS et le CYD.

    idf.py -B build-supervised-v45 -D SDKCONFIG=build-supervised-v45/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_5=ON build
    idf.py -B build-supervised-v45 -D SDKCONFIG=build-supervised-v45/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V4_5=ON -p COM6 flash
    python -m serial.tools.miniterm COM6 115200 --eol CRLF --echo --exit-char 24

## Commandes

| Commande | Fonction |
|---|---|
| center on | Essai ponctuel équivalent à center 1 60 |
| center S T | Recentrage du G29, S de 1 à 5 % de la consigne Linux, T de 30 à 150 ms par pas de 10 |
| center off ou ffb_stop | Annuler et arrêter les deux effets |
| mix S p+ N T linux | Ressort S et impulsion positive de niveau N sur 127, fenêtre totale T de 60 à 150 ms par pas de 10 |
| mix S p- N T new | Impulsion négative au format initial new-lg4ff |
| center_preview S | Affichage sans envoi de 1 à 15 % |

Pour mix les deux signes sont compatibles avec les deux méthodes. Suffixe facultatif, linux par défaut. Entiers et espaces simples. Limite combinée S + 100 × N / 127 ≤ 5. Pour S de 1, 2, 3 ou 4, N maximal respectif de 5, 3, 2 ou 1. S=5 réservé au ressort seul. Un réglage hors plage est refusé. Aucun réglage persistant. Les impulsions seules restent disponibles selon la [V4.3](g29-ffb-supervised-v4-3.md).

Le [pilote Linux](https://codebrowser.dev/linux/linux/drivers/hid/hid-lg4ff.c.html#524) configure le ressort par FE 0D puis l'active par 14. Dans la plage de banc, la pente entière vaut zéro et les gains codés valent 1, 3, 5, 7 et 9. L'effet peut rester imperceptible. Le réglage ne reproduit pas nécessairement celui du démarrage et le budget numérique ne mesure pas le couple.

## Procédure

1. Base fixée, voiture hors tension, jante dégagée, coupure indépendante du 24 V accessible. Attendre la fin de la calibration sans toucher la jante. Ne pas utiliser native_once. Saisir get_report puis sv_status. Vérifier le profil V4_5, native_live=0, healthy=1, boot_stop_ok=1, stop_ok=1 et errors=0. Acquitter uniquement un défaut identifié avec sv_ack puis vérifier fault=none.
2. CYD sur Conduite, paramètres sauvegardés. Saisir steer_display_on puis decoded. Vérifier la direction, centrer à ±200 du centre calibré, relâcher pédales et boutons. Lancer pulse_prepare et suivre gauche, droite, retour au centre stable. Cinq secondes par mouvement. Retirer les mains avant toute commande motorisée.
3. À READY, essayer center on seul. Contrôler sv_status après la fin. Exiger config_ack=1, play_ack=1, stop_ack=1, stop_ok=1, errors=0, fault=none et output_enabled=false. Ne pas retenir la jante. En cas d'effort inattendu, de perte de liaison ou de STOP incertain, couper immédiatement le 24 V puis débrancher l'USB.
4. Si cet essai se termine normalement et que le volant est stabilisé, attendre NEXT ou refaire pulse_prepare à la fin de la fenêtre. Exemple de comparaison ponctuelle avec le même ressort et la même durée, mix 1 p+ 1 60 linux. Vérifier en plus overlay_ack=1 et overlay_tx. Trois essais manuels au maximum dans les 30 s de READY. Ne jamais coller une liste de commandes.

## Chronologie et limites

T démarre à la soumission de 14 après confirmation du réglage. Une seule impulsion est soumise après confirmation de 14, avant 30 ms, avec contrôle du capteur et de la session USB. overlay_delay_ms indique le décalage. La demande d'arrêt des deux effets reste à T. Le délai USB s'y ajoute. STOP commence par F5 pour le ressort seul, par 13 si une impulsion a été soumise. En cas de pannes de transfert les tentatives alternent et le défaut reste verrouillé. Les acquittements portent sur les transferts USB. L'arrêt mécanique, la réponse réelle du ressort et la coexistence physique des effets doivent être vérifiés au banc.
