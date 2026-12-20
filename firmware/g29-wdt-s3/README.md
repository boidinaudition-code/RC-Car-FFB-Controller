# G29_WDT_S3_QUAL — ESP32-S3, USB seul

Débrancher physiquement le 24 V et la traction avant le flash. Garder le 24 V débranché pendant tout le protocole. La S3 ne le mesure pas. Console par le pont UART0 COM6, sans session OpenOCD/JTAG. Aucun CYD ni radio requis.

Depuis ce dossier, sous ESP-IDF 5.4.2, utiliser un dossier de compilation neuf.

```powershell
idf.py -B build-wdt -D IDF_TARGET=esp32s3 build
idf.py -B build-wdt -p COM6 flash
python -m serial.tools.miniterm COM6 115200
```

Le projet utilise le transport du profil LED. Au démarrage, le client USB de l’application reste arrêté. La ROM et le bootloader peuvent néanmoins intervenir sur le PHY. Le journal NVS s3wdqual ne touche pas aux calibrations et ne provoque aucune relance automatique.

1. Brancher le G29 en USB seul. Lancer wd_status puis wd_connect. Attendre la bascule native et le STOP/F5. Demander get_report puis wd_status. Attendre native=1, report_valid=1, stops positif et errors=0. Relâcher les boutons.
2. Filmer les LED de façade et, si possible, la console sur le même plan. Lancer une commande du tableau. Le marqueur reprend le témoin led_sof avec minuterie Logitech désactivée, sans consigne de couple. Il attend 750 ms après les LED puis trois secondes de silence HID avec port actif avant injection. Si queued=false, vérifier les entrées. En cas de marker_failed ou no_reset, conserver le relevé et redémarrer manuellement avant un autre essai.
3. Ne rien débrancher et ne pas fermer le terminal pendant le reset. Attendre le nouveau bandeau de boot puis wd_status. Relever previous, reset, raw_reset, la ligne inject, les messages de panique et le moment où les LED changent. Le champ led_ack revient à zéro au redémarrage. Observer encore cinq secondes sans wd_connect.
4. Lancer wd_connect puis après stabilisation get_report et wd_status. Noter une éventuelle extinction seulement à cet instant. Pour comparer à conditions identiques, entre deux essais débrancher puis rebrancher l’USB du G29 après avoir conservé les relevés. Un redémarrage intermédiaire efface la corrélation précédente.

| Commande | Injection | Indice attendu |
|---|---|---|
| wd_run soft 24V_OFF | esp_restart, référence | software |
| wd_run task 24V_OFF | tâche fictive ffb_sim inscrite puis endormie | task_wdt |
| wd_run usb 24V_OFF | blocage de la vraie tâche cliente hors verrou, démon USB indépendant | task_wdt |
| wd_run progress 24V_OFF | utilisateur TWDT no_progress volontairement non nourri, client encore actif | task_wdt |
| wd_run irq 24V_OFF | section critique bornée à environ 1,2 s sur le CPU de la tâche principale | interrupt_wdt |
| wd_run rtc 24V_OFF | RTC WDT matériel, premier étage reset système | wdt |

Seuils nominaux de qualification TWDT 2 s, IWDT 300 ms, RWDT 750 ms. Les latences de panique et redémarrage s’ajoutent. Une cause différente exige l’analyse du log. previous est une intention journalisée avant injection et consommée au boot suivant, jamais une preuve de cause. Le cas progress simule la perte de progression, il ne détecte pas automatiquement une panne réelle. Le reset peut être précédé d’une panique volontaire. Aucun essai ne demande de bloquer un moteur ni de retirer le courant USB.

Un changement de LED ne prouve ni un reset USB électrique, ni une disparition du VBUS, ni une extinction du couple. Le compteur epoch est local à chaque démarrage. Comparer les observations pendant le reset et lors de la reprise manuelle. Ne pas utiliser ce binaire en conduite ni avec le 24 V.

Tests hôte depuis la racine du dépôt

```sh
g++ -std=c++17 -Wall -Wextra -Werror firmware/g29-wdt-s3/test_plan.cpp -o /tmp/wdt_plan && /tmp/wdt_plan
```

Références ESP-IDF v5.4.2 : components/esp_system/port/soc/esp32s3/system_internal.c, components/hal/wdt_hal_iram.c, components/esp_system/include/esp_task_wdt.h. L’ancienne API rtc_wdt.h est réservée aux ESP32 et ESP32-S2 dans cette version.
