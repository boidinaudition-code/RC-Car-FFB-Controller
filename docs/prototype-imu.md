# IMU du prototype voiture

La voiture S3 lit un **LSM6DSOX** et conserve sa calibration en NVS. Le CYD affiche les étapes et les boutons du G29 les valident. Pour une première calibration, le profil local peut omettre toutes les valeurs PWM. Les sorties restent alors inhibées.

## Raccordement et profil local

Débranche l’accu pour le câblage et la programmation USB. Sur le breakout Adafruit #4438, relie VIN au 3V3 de la S3 voiture, GND à GND, SDA au GPIO8 et SCL au GPIO9. Vérifie les résistances de tirage vers 3,3 V et garde les fils courts. Le pilote utilise 400 kHz. Valide d’abord le bus selon le [câblage](wiring.md). L’adresse 7 bits du #4438 est normalement `0x6a`, ou `0x6b` selon le pont d’adresse. Le pilote lit uniquement l’adresse déclarée et attend `WHO_AM_I = 0x6c`.

Fixe rigidement la carte IMU au châssis. Dans [rc_car_config.py](../tools/rc_car_config.py), indique `--dir` avec le dossier privé utilisé pour l’appairage, `--address` avec l’adresse vérifiée et `--axes` avec les **trois axes bruts signés donnant l’avant, la gauche et le haut de la voiture**, dans cet ordre. Si les axes du capteur correspondent déjà à ce repère, utilise `--axes=+X+Y+Z`. Si son +Y pointe vers l’avant et son +X vers la droite, utilise `--axes=+Y-X+Z`. Les axes doivent former un repère direct. Le micrologiciel refuse un montage absent ou incohérent.

Renseigne les six identifiants réels de l’installation indiqués par `python tools/rc_car_config.py --help`. Garde les mêmes lors des recompilations à matériel identique. Un changement de carte, de montage, d’adresse ou d’identifiant modifie l’empreinte et demande une nouvelle calibration. Générer ce profil sans les mesures PWM retire aussi les autorisations PWM du prochain firmware. Recompile la voiture avec le même dossier privé après toute modification.

## Calibration sur le CYD

1. Déconnecte physiquement le moteur de traction et l’alimentation du servo. Dégage les roues, vérifie l’arrêt local NC et stabilise le châssis sur un support. Les S3 doivent communiquer, la voiture doit rester désarmée et le retour de force arrêté. Conserve le volant au centre et les pédales relâchées pendant au moins 0,5 s.
2. Sur la page 5 du CYD, sélectionne la troisième ligne, **IMU**. Valide pour ouvrir. À la première consigne, **haut** consulte seulement la calibration en mémoire. Pour effectuer les mesures, confirme l’isolement avec une nouvelle validation.
3. Positionne la voiture avant de valider chaque face. Maintiens-la immobile pendant 3 s. Respecte l’ordre affiché, roues en bas, roues en haut, nez en haut, nez en bas, côté droit en bas, côté gauche en bas. Relâche le bouton entre deux validations.
4. À l’étape 8, remets-la à plat et laisse-la immobile pendant les deux fenêtres de 3 s. À l’étape 9, valide à plat, attends les **50 %** de progression, puis pivote doucement le nez vers la gauche d’environ 45° en 1 à 2 s, sans incliner le châssis. Reste immobile dans la position atteinte encore 3 s.
5. À l’étape 10, valide l’enregistrement puis attends la confirmation de relecture et la révision. Quitte l’assistant. Après une coupure pendant l’écriture, consulte l’état durable depuis une nouvelle session. Un résultat inconnu impose une vérification.

Une mauvaise face ou un mouvement demande de reprendre la capture affichée. Rond annule, Triangle revient à l’accueil. Une perte de liaison, un défaut capteur ou un arrêt peut imposer de recommencer. Le délai est de 60 s entre actions et de 5 min au total. Après démarrage, sauvegarde ou perte de mesure, laisse la voiture **à plat et immobile environ 4 s** pour initialiser l’attitude et les filtres.

## Ce que vérifie le firmware

Le flux FIFO associe accélération, rotation et horodatage du capteur à 208 Hz. Le pilote vérifie les compteurs d’échantillons, les fréquences déclarées, la cadence observée sur 32 intervalles et l’âge local. Une donnée de 15 ms ou plus perd sa validité. La télémétrie valide transmet l’accélération sans gravité et les vitesses de rotation dans le repère voiture. Le stockage A/B vérifie aussi l’empreinte du montage, la révision, le CRC et le contenu relu. Une révision à elle seule ne confirme aucune écriture.

Les tests natifs utilisent des mesures synthétiques. Le débit réel, l’orientation, la précision de l’âge et la tenue du bus sous vibrations restent à vérifier sur la voiture. La logique d’horodatage suit les documents ST [DS12814](https://www.st.com/resource/en/datasheet/lsm6dsox.pdf) et [AN5272, sections 9.5 et 9.11](https://www.st.com/resource/en/application_note/an5272-lsm6dsox-alwayson-3axis-accelerometer-and-3axis-gyroscope-stmicroelectronics.pdf).
