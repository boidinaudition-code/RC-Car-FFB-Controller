# DEV-07 — G29_FFB_SUPERVISED_V3

Banc uniquement. Débrancher physiquement le 24 V, mettre la voiture hors tension. La mention 24V_OFF est déclarative. Aucun effet de couple. Le profil conserve les interverrouillages V2 et les cinq injections antérieures. Le test PSRAM au démarrage est désactivé pour ce banc uniquement, ce qui réduit la couverture des défauts mémoire. La PSRAM reste active.

Depuis firmware/station-s3 dans ESP-IDF 5.4.2, fermer Miniterm. Conserver la NVS.

    idf.py -B build-supervised-v3 -D SDKCONFIG=build-supervised-v3/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V3=ON build
    idf.py -B build-supervised-v3 -D SDKCONFIG=build-supervised-v3/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V3=ON -p COM6 flash
    python sv3_terminal.py COM6

Le terminal n'envoie aucune commande automatiquement. Quitter avec exit. Entrer une ligne à la fois.

1. Lire sv_status. Si nécessaire get_report puis attendre. Vérifier le profil V3, locked=true, output_enabled=false, healthy=1, stop_ok=1, errors=0. Si un défaut connu de l'essai précédent persiste, sv_ack puis sv_status. N'injecter que depuis fault=none.
2. Essai témoin avec sv_run led 24V_OFF puis sv_status. Attendre led=1 et voir les LED de régime allumées pendant au moins trois secondes. Envoyer sv_run off 24V_OFF puis sv_status. Attendre led=2 et extinction. Le code 0 signifie sans confirmation, 3 échec, 4 en cours. Un transfert confirmé ne prouve pas l'état optique.
3. Rallumer avec sv_run led 24V_OFF. Vérifier led=1 et observer le volant. Envoyer sv_run rtc 24V_OFF seul. Le superviseur donne un dernier feed RTC puis continue le TWDT sur progression normale en laissant expirer le RTC nominal de 500 ms. Aucune commande LED OFF explicite dans cet intervalle. Noter le comportement pendant le reset et la reconnexion. Rechercher rst:0x9 (RTCWDT_SYS_RST), pas simplement un reboot. Si autre cause, le RTC reste non qualifié. Si aucun redémarrage en deux secondes, interrompre les essais, garder le 24 V débranché et relever la console.
4. Après SV3_STOP, vérifier sv_status avant acquittement. Attendre fault=reset, previous=rtc si la mémoire RTC a survécu, stop_ok=1 et locked=true. detect_ms=0 indique une mesure indisponible. Si la trace RTC est perdue, conserver la ligne ROM comme preuve de cause. Ne pas poursuivre si la preuve STOP manque.
5. Pour comparer le TWDT, après acquittement et contrôle, lancer sv_run model 24V_OFF. Conserver les lignes PC, rst et sv_status.

Le PC mesure par horloge monotone entre lignes série reçues. queued précède ou suit légèrement l'injection réelle. ROM indique le premier message ROM reçu, APP l'entrée dans app_main, STOP la première observation de la séquence USB complète par la station. Les intervalles incluent les latences UART, USB et Windows. Ne pas soustraire inject_ms aux horodatages ESP-IDF. Les LED ne prouvent ni le silence électrique du bus ni l'arrêt du couple.
