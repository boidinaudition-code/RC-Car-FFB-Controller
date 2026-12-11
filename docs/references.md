# Sources et limites (recherche du 11 décembre 2026)

| Source | Apport |
|---|---|
| [Compte Instagram rc.rclub](https://www.instagram.com/rc.rclub/) | Inspiration fournie par le porteur du projet ; publication exacte et électronique non vérifiées. |
| [LogiWheelHost](https://github.com/botsofcog/LogiWheelHost) | Bibliothèque MIT de lecture USB Logitech sur S3, support DFGT annoncé ; FFB constant à développer. |
| [new-lg4ff](https://github.com/berarma/new-lg4ff) | Pilote Linux amélioré pour les volants Logitech dont DFGT. |
| [Linux hid-lg4ff](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-lg4ff.c) | Référence protocole et effets Logitech classiques. |
| [API FFB Linux](https://www.kernel.org/doc/html/v6.9/input/ff.html) | EV_FF, FF_CONSTANT et gestion des effets. |
| [Alimentations Logitech](https://support.logi.com/hc/en-150/articles/360023376193-AC-adapters-for-Logitech-Wheels) | DFGT 24 V / 0,75 A référence 190211-A030 ; vérifier étiquette. |
| [ESP32-S3 USB OTG](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-usb-otg/user_guide.html) | Port host, alimentation VBUS, sélection USB. |
| [ESP32 DevKitC V4](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html) | Brochage et alimentation exclusive. |
| [ESP-NOW](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html) | API radio, canaux, chiffrement et callbacks. |
| [Adafruit LSM6DSOX](https://learn.adafruit.com/lsm6dsox-and-ism330dhc-6-dof-imu/pinouts) | Brochage breakout, I2C 0x6A/0x6B. |
| [Pololu D24V10F5](https://www.pololu.com/product/2831) | Buck 5 V 1 A, limites à vérifier pour la batterie réelle. |
| [Manuel XL-5 reproduit](https://www.manualslib.com/guide/4419176/traxxas-xl-5-electronic-speed-control-instructions.html) | Profils Sport/Training et calibration ; ne pas extrapoler à un ESC non identifié. |
| [Raspberry Pi documentation](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html) | Ports USB et alimentation Pi 3. |

Les fiches techniques ne valident pas une intégration complète. Le Rustler existe en plusieurs versions, la vidéo Instagram exacte n'a pas été vérifiée, le protocole FFB natif S3 reste à implémenter. Les gains, fréquences et latences sont des objectifs initiaux, pas des résultats mesurés. Prix BOM = enveloppes indicatives non devis, hors livraison. Total A avec réemploi Pi et son alim, hors options : 58–99 EUR (les lignes 04 à 13). B remplace passerelle et câble par carte host : 70–124 EUR, hors alimentation S3 et options. Aucun achat.

## Extension CYD v0.2
- [Brochage CYD communautaire](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md), GPIO22/27 et variantes.
- [Guide CYD](https://randomnerdtutorials.com/esp32-cheap-yellow-display-cyd-pinout-esp32-2432s028r/).
- [Dimensions CYD](https://www.tinytronics.nl/en/development-boards/microcontroller-boards/with-wi-fi/jingcai-esp32-2432s028r-2.8-inch-tft-lcd-display-320-240-pixels-with-resistive-touchscreen-esp32), 86x50 mm nominal.
- [Guide S3 USB OTG](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-usb-otg/user_guide.html), VBUS et extended pins.
- [DFGT mapping indicatif](https://docs.librecorsa.org/porting/wheel-hardware/), relever les événements réels.

## Références mécaniques DFGT
Voir [dossier photographique](../hardware/enclosure/references/README.md), incluant photos Wikimedia Commons avec licences et crédits, vues complémentaires externes, fiche Logitech et références CAO non validées.

## Veille v0.3
[Analyse des projets et sources épinglées](prior-art.md) : LogiWheelHost, DFGT Control, g29emu, lgff_wheel_adapter, ESP32-S3 RC Race Car, Open RC Spotter, Sim2RC et autres. Attention : LogiWheelHost reconnaît C29A mais son décodeur et sa bascule native ne sont pas validés DFGT dans le code inspecté. Les références de rapport DFGT Control sont à reproduire sur banc ; aucun code importé.

## Décision v0.4
Les références Raspberry Pi/Linux historiques ne font plus partie de la BOM ni de l'architecture cible. Linux reste seulement une source de documentation ou un outil de capture facultatif sur PC de développement. Voir ROADMAP.md.
