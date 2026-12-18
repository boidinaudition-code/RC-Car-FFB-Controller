# DEV-05 — Préparer la capture USB passive du G29

**Migration G29 :** le projet de capture a migré vers `firmware/diag-g29` (ancien chemin station-dfgt). Le firmware inclut désormais la commande `mode switch` pour basculer le G29 de mode compatible (`0xC294`) vers mode natif (`0xC24F`) sur banc isolé. Build et mocks ne qualifient ni le comportement du volant ni l'arrêt du couple.

**Procédure matérielle préparatoire, non exécutée.** La recette sur matériel est réservée au propriétaire (DEV-08 / G1). Le [profil diagnostic DEV-05](../firmware/diag-g29/components/usb_transport/README.md) ne démarre ni radio ni FFB, et n'envoie aucun rapport HID de sortie ou commande de changement de mode *sauf sur demande explicite `mode switch`*. Build et mocks ne qualifient ni le comportement du volant ni l'arrêt du couple.

## Périmètre logiciel et provenance

Projet volontaire `firmware/diag-g29` ; `firmware/station-s3` reste inchangé. Transport, hôte IDF et console passive repris de DEV-05 `07eb76f54198737a5272f7eb6b85952f04a4825f` (carte `t_db8dc6c3`). DEV-06 `f3574c8951696212b21501310a6ba21b7ab28d12` (carte `t_5c18b607`) exige un layout vérifié et n’en livre aucun pour le matériel. Son décodeur n’est donc ni réécrit ni activé. `raw_valid` qualifie la copie d’un paquet, jamais un axe, un bouton ou un neutre. Un transfert vide ou au-delà du maximum de l’endpoint est rejeté ; sans layout attesté, une longueur admissible ne valide pas la sémantique du rapport.

La porte physique du [BOARD_PROFILE](../hardware/BOARD_PROFILE.md) n’est pas franchie : aucune mesure, aucun branchement, aucun flash ni autorisation de banc. Cette notice ne clôt ni G1 ni DEV-19/20.

## 1. Qualifier VBUS sans brancher le volant

1. Isoler le banc : voiture hors tension, volant et bloc Logitech débranchés. Identifier et noter la révision du S3 N16R8, du pont USB-UART et de l'adaptateur USB-C mâle → USB-A femelle OTG. Confirmer les deux ports par sérigraphie, documentation ou vérification : **port USB-UART = alimentation et UART0** ; **port natif = Host, D− GPIO19 / D+ GPIO20**. Ne pas utiliser USB Serial/JTAG natif pour les logs, ni GPIO17/18 (lien CYD). Si les ports ne sont pas identifiés, arrêter.
2. Alimenter uniquement par le pont USB-UART, avec une source 5 V stable. Brancher l'adaptateur au port natif et mesurer VBUS par rapport à GND côté USB-A avec un testeur ou breakout qui laisse le rôle USB-C/CC intact. Relever polarité et tension à vide. Confirmer le rôle hôte d'après l'adaptateur et la révision réelle ; la présence de 5 V ne prouve pas l'énumération.
3. Avec une charge d'essai adaptée au calibre et aux limites documentées de la carte, relever courant, tension sous charge et éventuels resets. Vérifier la limitation de courant et la protection anti-retour vers les alimentations et le PC à partir du circuit réel et d'une méthode de banc protégée. Ne pas court-circuiter VBUS pour tester la limite et ne pas injecter de 5 V dans le port du PC. Noter instruments, conditions, limites applicables et mesures ; ne pas substituer une valeur du profil véhicule à une limite USB non vérifiée.
4. **Ne pas connecter le G29** si VBUS manque, chute hors des limites documentées, si le rôle est incorrect ou si la protection reste inconnue. Pas de câble Y passif ni de deuxième source 5 V non isolée. Si nécessaire, faire valider une interface hôte à alimentation protégée, limitée en courant et anti-retour, puis refaire les contrôles. Aucun contrôle logiciel de BOOST, mux ou `DEV_VBUS_EN` de l'ancienne carte Espressif USB-OTG.

## 2. Capturer après validation VBUS et disponibilité du firmware

1. Consigner le SHA, la version ESP-IDF, la cible `esp32s3` et le profil passif. Construire depuis un checkout propre avec ESP-IDF 5.4.2 activé :

   ```sh
   cmake -S tests/native -B build/native
   cmake --build build/native
   ctest --test-dir build/native --output-on-failure
   idf.py -C firmware/diag-g29 -B "$PWD/build/station-dfgt" -D IDF_TARGET=esp32s3 build
   ```

   Seul ce projet optionnel, distinct de station-s3, est **exclusivement passif** (pas un firmware de conduite). Le flash reste une opération manuelle DEV-08 sur matériel préalablement identifié et autorisé. Ouvrir un journal brut de la console locale sur **USB-UART / UART0**, 115200 8N1, sans contrôle de flux ; terminal en LF ou CRLF, echo local désactivé et sauvegarde des octets reçus. Depuis l'environnement IDF, `python -m serial.tools.miniterm --raw --eol LF /dev/ttyUSB0 115200` est une possibilité de terminal (adapter le chemin au pont réellement identifié, conserver la trace via le terminal). Les caractères de contrôle locaux du terminal ne sont pas des commandes firmware. Voiture toujours hors tension. Ne mettre sous tension le bloc Logitech d'origine que selon la méthode DEV-08 approuvée ; garder la coupure du 24 V accessible et les mains hors trajectoire d'auto-calibration. **L'absence de sortie HID applicative ne supprime pas l'auto-calibration d'origine du volant**. Aucun essai de force ici.
2. Selon [diagnostics.md](diagnostics.md), envoyer les lignes ci-dessous, en attendant la réponse JSONL avec le même `req_id` avant l'étape suivante. Les IDs sont des u32 décimaux non nuls sans zéros initiaux, un espace entre tokens, 128 octets maximum avant LF ; envoyer chaque ligne entière (timeout partiel inclusif 250 ms). D'abord vérifier `status` et `health` sans périphérique (entrées indisponibles), puis brancher le G29 et entrer en service passif avec l'isolation effective. Le profil de bring-up implémente ce sous-ensemble passif seulement ; aucune autorisation de conduite/banc actif n'existe. Son fonctionnement UART physique reste à vérifier par cette recette.

   ```text
   1 status
   2 health
   3 service enter isolated
   4 usb describe          # PID observé (attendu 0xC294 en démarrage G29)
   5 mode switch           # bascule C294 → C24F (si pid=0xC294 et bcd_device=0x1350)
   6 usb describe          # confirmer PID natif 0xC24F
   7 usb axes
   8 capture usb 5
   ```

3. Conserver VID/PID, numéro d'interface et endpoints HID, descripteur de rapports brut, longueurs et ID observés, horodatage monotone, epoch de connexion, rapports et compteurs de pertes. `046D:C24F` est l'identité native référencée dans [g27-migration.md](g27-migration.md), pas la garantie que ce volant démarre dans ce mode ni une preuve de l'interface réelle. Consigner une identité refusée sans forcer une bascule. Ne pas interpréter un préfixe d'ID de rapport ou des offsets en l'absence de descripteur et de preuve de décodage. Si axes ou boutons ne sont pas décodés/valides, noter leur indisponibilité, pas des zéros interprétés comme neutre.
4. Refaire une fenêtre séparée (nouveau `req_id`) pour le repos, le centre et les butées, chaque pédale seule puis les trois, et chaque bouton et position du levier (appui et relâchement). Annoncer le geste dans la fiche d'essai. Vérifier l'arrêt en fin de fenêtre (durée permise `1..10 s`, ou plafond **512 rapports reçus**), l'annulation par `STOP` seul et le signalement de toute perte/troncature (`capture_dropped`, `sample_limit_reached`, `tx_dropped_total` dans `usb_capture_end`, puis `health`). Pas de flux brut permanent hors capture. Une absence de changement au repos n'est pas à elle seule une panne de transport. Les queues sont bornées (8 rapports, 8 commandes, 4 JSONL) : si un compteur augmente, garder la trace mais la déclarer partielle et refaire une fenêtre plus courte/sans congestion ; ne pas convertir une perte en répétition de donnée. Une saturation de la FIFO de rapports invalide le cache, purge la capture et renouvelle l'epoch : débrancher/rebrancher explicitement puis relancer une fenêtre neuve. Les pertes de la seule queue JSONL d'export sont distinctes et signalent une trace partielle.
5. Débrancher l'USB **pendant** une capture puis vérifier l'invalidation du snapshot et la fin de la capture. Rebrancher, vérifier qu'un nouvel epoch ne réutilise ni rapports ni état précédent, et lancer une nouvelle capture explicite. Contrôler que la console UART0 reste disponible. Quitter avec `<req_id> service exit`, en utilisant un ID encore libre. Si erreur de transfert, distinguer la perte électrique, l'échec d'énumération, le refus d'identité et l'erreur de réception ; ne pas déduire une santé suffisante pour ARM d'une énumération réussie.

## 3. Preuves à remettre

Remplir le [modèle de fiche](evidence/diagnostic-template.md) pour DEV-08 : mesures VBUS à vide/sous charge et preuve de protection, révisions et SHA, réponses console, traces par geste, état après retrait/reconnexion, pertes et raisons de refus. Retirer numéros de série USB, chaînes privées et secrets avant export. DEV-07 peut utiliser les traces pour vérifier son transport, sans en déduire une qualification FFB. Distinguer traces réelles et mocks ; sans mesure, marquer « Non mesuré ».
