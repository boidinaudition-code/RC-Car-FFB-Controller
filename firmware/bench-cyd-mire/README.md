# Mire de banc — CYD seul sur un câble USB

Essai du profil **ST7789/BGR**, pas une identification du contrôleur. Branchements d’extension vides ; aucune station, carte SD, alimentation secondaire ni liaison UART. Le pont USB de programmation reste utilisable. Ce projet IDF indépendant ne démarre ni radio, ni tactile, ni actionneur ; il dessine une fois, sans détection ni second pilote.

## Pourquoi ce brochage ?

Sur le banc, la photo #597 (HW-06) et le recoupement #598 montrent le format micro-USB + USB-C, logo NM, marquage ESP32-2432S028. Le diagramme mono-USB #600 ne correspond pas à cette carte ; #603 ne mesure pas les pistes. Le retour communautaire [Hardware notes, carte 1](https://github.com/dannysheehan/cyd-projects) motive l’essai BGR, distinct de la TPM408-2.8/RGB. La [configuration CYD2USB épinglée, lignes 55–206](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/0564a140c76de76ef34a8b7115044e7c6c852695/DisplayConfig/CYD2USB/User_Setup.h#L55-L206) documente ST7789, BGR, inversion désactivée et les signaux internes suivants :

| Signal | GPIO ESP32 | Usage ici |
|---|---:|---|
| SCLK / MOSI | 14 / 13 | SPI2, écriture à 10 MHz |
| MISO | 12 | non configuré, pas de lecture |
| CS / D-C | 15 / 2 | sélection / commande-données |
| BL | 21 | actif haut après transfert |
| RESET | −1 | pas de GPIO dédié ; reset logiciel |

Ces sources documentent un profil, pas la continuité sur l’exemplaire. HW-06 UART reste indépendant et non qualifié. Pour identifier les fils de l’extension, suivre le [repérage passif hors tension](../../docs/wiring.md#banc--repérage-passif-des-deux-fils), séparément de l’essai de mire.

## Construction hors matériel

Depuis la racine du dépôt, environnement ESP-IDF **v5.4.2** activé (Xtensa esp-14.2.0_20241119, esptool **4.14.0**) et répertoire de build neuf :

```sh
cc -std=c17 -Wall -Werror firmware/bench-cyd-mire/test_pattern.c -o ./test-mire && ./test-mire
idf.py -C firmware/bench-cyd-mire -B "$PWD/build/mire" -D IDF_TARGET=esp32 build
(cd build/mire && python -m esptool --chip esp32 merge_bin -o ../../cyd-mire-0x0.bin @flash_args)
sha256sum cyd-mire-0x0.bin
```

L’image fusionnée contient bootloader à `0x1000`, table à `0x8000` et application à `0x10000` ; son adresse de départ est **0x0**. Ne pas écrire ce fichier à l’adresse de l’application. Comparer à l’empreinte du paquet relu.

## Opérateur uniquement — après revue et feu vert de l’orchestrateur

1. CYD seul, un seul câble USB **de données**. Repérer le port qui apparaît au branchement, fermer les moniteurs série. Utiliser un répertoire privé neuf, assez d’espace pour deux sauvegardes. Remplacer `PORT` par ce port (p. ex. `/dev/ttyUSB0` ou `COM5`). Pour les commandes ci-dessous : shell POSIX, Python avec esptool 4.14.0. **S’arrêter à toute erreur.**
2. En lecture seule : `python -m esptool --chip esp32 -p "$PORT" flash_id` puis `python -m espefuse --chip esp32 -p "$PORT" summary`. Continuer seulement si ESP32 classique, flash détectée **4 Mo**, secure boot et chiffrement flash inactifs et accès lecture/écriture non restreint. Si doute, arrêter ; ne modifier aucun eFuse, ne jamais forcer.
3. Sauvegarder **toute la flash avant écriture**, pas seulement l’application. Elle peut contenir des données privées : ne pas joindre le dump au ticket. Vérifier deux lectures, puis conserver une copie et son empreinte sur un autre support :

   ```sh
   set -eu
   python -m esptool --chip esp32 -p "$PORT" read_flash 0 0x400000 original.bin
   python -m esptool --chip esp32 -p "$PORT" read_flash 0 0x400000 controle.bin
   test "$(wc -c < original.bin)" -eq 4194304
   cmp original.bin controle.bin
   sha256sum original.bin > original.sha256
   ```

4. Vérifier `sha256sum -c cyd-mire.sha256` avec le manifeste livré et le SHA approuvé. Si la sauvegarde manque, diffère ou n’est pas récupérable, **ne pas flasher**. Sinon, sur ce même CYD seulement :

   ```sh
   python -m esptool --chip esp32 -p "$PORT" write_flash 0x0 cyd-mire-0x0.bin
   python -m esptool --chip esp32 -p "$PORT" verify_flash 0x0 cyd-mire-0x0.bin
   ```

5. Redémarrer. En paysage, lettres droites : **R rouge, V vert, B bleu** de gauche à droite, cadre blanc entier sur quatre côtés et triangle blanc en haut à gauche. Photographier l’écran avec la position des ports USB visible ; noter date, carte, SHA, couleurs par lettre, cadre, orientation et anomalie. Si blanc/noir, couleurs inversées, miroir, bandes décalées ou cadre tronqué, arrêter et transmettre la photo ; ne changer ni pilote ni câblage. Une mire correcte confirme le rendu de ce profil sur cette unité, pas la référence de la dalle ni l’UART.
6. Pour revenir à l’état initial, sur **la même unité**, vérifier `sha256sum -c original.sha256`, puis `python -m esptool --chip esp32 -p "$PORT" write_flash 0x0 original.bin` et `python -m esptool --chip esp32 -p "$PORT" verify_flash 0x0 original.bin`. Redémarrer et vérifier l’application d’origine. Aucun effacement global préalable.
