# DEV-07 — G29_FFB_SUPERVISED_V2

Banc uniquement. Débrancher physiquement le 24 V, mettre la voiture hors tension. La mention 24V_OFF est déclarative. Aucun effet de couple. Le reset et les transferts USB ne prouvent pas la disparition d'un couple mécanique.

Dans firmware/station-s3 avec ESP-IDF 5.4.2

    idf.py -B build-supervised-v2 -D SDKCONFIG=build-supervised-v2/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V2=ON build
    idf.py -B build-supervised-v2 -D SDKCONFIG=build-supervised-v2/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V2=ON -p COM6 flash
    python -m serial.tools.miniterm COM6 115200

1. Vérifier sv_status, healthy=1, stop_ok=1, epoch=stop_epoch non nul, errors=0 et locked=true. Si nécessaire get_report puis attendre. Acquitter uniquement un défaut expliqué avec sv_ack. Toujours vérifier output_enabled=false.
2. Noter boot_stops. Retirer le G29 USB seul. Vérifier fault=usb, stop_ok=0 et refus de sv_ack. Rebrancher. Exiger une nouvelle epoch, stop_epoch identique à cette nouvelle epoch et boot_stops augmenté de un. Ce compteur cumule les séquences automatiques complètes de sept transferts depuis le démarrage. stops est propre à la session. Sans preuve après 500 ms en mode natif, le superviseur mémorise un défaut USB. Vérifier la persistance avant sv_ack.
3. Depuis fault=none et healthy=1, injecter UNE panne. Chaque ligne provoque un blocage volontaire. Refaire le contrôle après chaque redémarrage avant de poursuivre.

       sv_run model 24V_OFF
       sv_run usb 24V_OFF
       sv_run station 24V_OFF
       sv_run monitor 24V_OFF
       sv_run irq 24V_OFF

4. Relever le premier message watchdog et la ligne rst de la ROM, puis sv_status. Vérifier previous, reset, fault différent de none, STOP de la nouvelle session et verrouillage. Un défaut reset est mémorisé avant injection, deadline peut être observé en direct. previous utilise la mémoire RTC et peut être perdu si celle-ci est réinitialisée. inject_ms indique le temps depuis le boot précédent à l'injection. detect_ms mesure le délai observé par le superviseur, zéro signifie indisponible, notamment si le superviseur ou les interruptions sont bloqués. Pour estimer le délai jusqu'au reboot, horodater côté PC la réponse queued et la première ligne ROM. Ce délai inclut la latence série. TWDT et IWDT peuvent se déclencher en concurrence. En absence de redémarrage ou de preuve STOP, interrompre les essais et garder le 24 V débranché.

Régression native avec CMake tests/native, cible g29_supervised_v2_test. La simulation vérifie la reconnexion, les sept paquets, le refus des autres commandes, la limite de 500 ms et les compteurs. Les temps matériels restent à qualifier sur S3.
