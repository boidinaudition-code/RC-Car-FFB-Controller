# G29_FFB_SUPERVISED_V1

Banc seul, 24 V moteur débranché, voiture hors tension. Station S3 avec CYD existant. Aucun essai de couple. Le reset du contrôleur ne garantit pas l'arrêt mécanique du G29.

Depuis la racine dans ESP-IDF 5.4.2 PowerShell

    cd firmware/station-s3
    idf.py -B build-supervised-v1 -D SDKCONFIG=build-supervised-v1/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V1=ON build
    idf.py -B build-supervised-v1 -D SDKCONFIG=build-supervised-v1/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_SUPERVISED_V1=ON -p COM6 flash
    python -m serial.tools.miniterm COM6 115200

Ne pas effacer la NVS. Vérifier le profil avec sv_status. Connexion USB automatique. Après énumération, utiliser get_report si nécessaire, attendre puis relire sv_status deux fois à une seconde d'intervalle. Attendre healthy=1, errors=0, state=0, stops positif et progression de usb_cycles, station_cycles, model_cycles et feeds. locked=true et output_enabled=false restent invariants. healthy décrit les préconditions de l'acquittement. Vérifier fault séparément. Après reset avec fault=reset, sv_ack doit acquitter uniquement le défaut. Vérifier les jauges du CYD.

Une fois le lien valide, débrancher le câble USB du volant seul. Vérifier fault=usb, healthy=0 et refus de sv_ack. Rebrancher, attendre un rapport récent et STOP, vérifier que le défaut persiste avant sv_ack. En cas d'erreurs cumulées, conserver le verrouillage et relever sv_status. Aucun réarmement automatique.

Modèle inhibé à 100 Hz. La progression des trois boucles conditionne le réarmement des watchdogs de progression. Seuil logiciel 100 ms, TWDT 200 ms, IWDT 300 ms, RTC WDT 500 ms nominaux. Les délais ne constituent pas une borne d'arrêt du moteur. La perte HID et le blocage CPU sont traités séparément. Le profil de qualification wd_run reste dans son projet distinct.
