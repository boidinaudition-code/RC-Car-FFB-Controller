# Validation du Rustler et reproduction des tests

[Guide du montage](../README.md) · [Fiche technique](technique.md) · [Brochage](brochage.pdf)

Le tableau distingue ce qui a été observé sur le véhicule, ce que reproduisent les tests sur ordinateur et ce qui demande encore une mesure. Une consigne PWM affichée ou un acquittement USB ne prouvent pas un mouvement mécanique.

## Observations sur le matériel du projet

| Ensemble | Résultat observé | Conséquence pour le montage |
|---|---|---|
| G29 et station S3 | Passage en mode natif, lecture de l’axe, des pédales et des boutons. Le G29 a piloté la direction du Rustler par ESP-NOW. | Conserver le port USB natif pour le volant. Le port USB-UART sert à l’alimentation et aux diagnostics. |
| CYD | Navigation au volant, affichage des pédales et de la direction, déconnexion et reconnexion UART et redémarrage indépendant des cartes essayés. | Le contrôle des réglages FFB de cette distribution reste à confirmer sur le CYD physique. |
| Génération PWM | Test avec 1 kΩ et relecture des impulsions par une autre broche réussis. L’ouverture du STOP a coupé les impulsions sans reprise après déverrouillage. | Le faisceau de conduite utilise deux résistances de 325 Ω en série, chacune sur son propre signal. Pas de pont D6–D7. |
| Direction | Mouvement à 1 450 et 1 550 µs, avec 1 450 µs vers la gauche. Butées relevées à 1 100 et 1 900 µs. | Neutre 1 500 µs. Les deux sens et les fins de course sont propres à ce châssis. |
| XL-5 et moteur | Le contact du fil de signal a été rétabli. Neutre accepté à 1 500 µs. Vers 1 550 µs, la LED s’éteint. Vers 1 600 µs, les roues libres tournent lentement vers l’avant et s’arrêtent au relâchement. | Vérifier le connecteur avant de modifier les consignes. Un BEC à 6 V ne prouve pas que le signal arrive au variateur. Ces seuils ont été observés à vide. |
| G29, ressort seul | Le réglage à 59 % a donné un ressenti satisfaisant au banc. | P2 isole le ressort. Ses paliers 55 et 60 % encadrent ce repère. Le test ne valide ni le mélange IMU ni le couple à 100 %. |

## Vérifications automatisées

Lance les commandes depuis la racine du dépôt. Les tests fonctionnent hors matériel. Ils utilisent des échanges USB et radio simulés et des identités de test. Ils n’ouvrent aucun port série physique.

### Linux, Python 3.10+ et C++17

Installer Python avec venv et Tk, GCC/G++, CMake, Make et les utilitaires GNU. Le lanceur Windows installe ses propres dépendances.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install esptool==5.1.0 pyserial==3.5
sh tests/verify.sh
```

| Contrôle | Couverture |
|---|---|
| [Images](../images/SHA256SUMS) et [lanceur](../tests/test_installation.py) | Empreintes des quatre fichiers, intégrité du D1, identification, refus d’un programme inconnu, sauvegarde, relecture et choix du profil. |
| [Appairage](../tests/test_pair.py) | Génération hors ligne avec identités fictives, relecture sans écrasement, format commun et secteurs vierges. |
| [Station et USB](../station/tests/) | Signal aux pédales, armement, pertes de liaison, expiration des délais, commandes de ressort aux deux butées, arrêt au centre, balayage du gain par pas de 5. |
| [Capteur](../tests/test_imu.cpp) | Initialisation, étalonnage statique, signes, perte des mesures et débordement de l’horloge. |
| [Radio et voiture](../tests/test_radio.cpp) | 24 scénarios incluant neutre, sens, STOP, coupures, changement de profil et de gain, lacet et bosses. Le signal est vérifié sur GPIO simulés. |
| [Menus](../tests/test_tuning_menu.cpp), [mémoire](../tests/test_tuning_store.cpp) et [écran](../station/firmware/dashboard-cyd/tests/ecran.cpp) | Boutons, crans, annulation, aller-retour UART, rendu, perte d’écran, écriture désarmée, erreurs et relecture NVS. |
| [Cohérence](../tests/test_coherence.py) | Contrats identiques entre les deux environnements de compilation, inventaire des images et liens relatifs des guides. |

Le scénario `imu_menu` commence sur P1, passe sur P2, règle 55 % puis confirme 60 % pendant l’armement. Il obtient les limites numériques 1, 140 et 153 sur 255, puis lit le gain enregistré après désarmement. Les [résultats du modèle](technique.md) précisent le profil de mesure employé pour isoler les effets de l’IMU.

### D1 mini Pro

```sh
python -m pip install platformio==6.1.18
pio run -d d1 -e g29
python controle_image.py d1/.pio/build/g29/firmware.bin
```

La cible PlatformIO fixe Espressif 8266 4.2.1, Arduino 3.1.2, flash DIO 16 Mo à 40 MHz. La distribution occupe 294 784 octets avant le secteur privé à `0x48000`. Il reste **128 octets** de marge brute. Le contrôle porte sur l’image combinée et l’arrondi aux secteurs. Si la compilation dépasse cette limite, ne flashe pas et ne déplace pas la paire sans migration coordonnée.

### Station et CYD

Dans un terminal ESP-IDF **5.4.2** avec les outils ESP32-S3 et ESP32, utilise un répertoire neuf par cible.

```sh
idf.py -C station/firmware/station-s3 -D IDF_TARGET=esp32s3 build
idf.py -C station/firmware/dashboard-cyd -D IDF_TARGET=esp32 build
```

Le chargeur, la table de partitions et l’application S3 distribués proviennent du même build. Le CYD se compile et se flashe indépendamment. Les fichiers de développement dans `build/` ne remplacent pas automatiquement ceux de [la distribution](../images/). Les métadonnées ESP-IDF peuvent changer l’empreinte à chaque compilation. Conserve le jeu d’images correspondant aux empreintes du lanceur.

La [CI](../.github/workflows/ci.yml) compile les trois cartes et exécute la suite de simulation. Elle ne flashe jamais de matériel.

## Essais à terminer sur les cartes

1. **Alimentation.** Vérifier les 5,00 V du MP1584EN avant le D1, puis leur stabilité lorsque le servo et le moteur sollicitent la batterie. Confirmer le calibre du fusible de dérivation et la tenue mécanique des connecteurs.
2. **Banc sans traction.** Contrôler le zéro de l’IMU, l’affichage des quatre pages, les signes droite et gauche du rappel, Carré, SHARE, la coupure du 24 V et la mémorisation du profil après redémarrage.
3. **Véhicule sur support.** Confirmer les deux butées sans contrainte, la marche avant à faible demande, le retour au neutre, le comportement réel du frein et la sélection AV/AR en Sport. Vérifier la réaction du XL-5 à D5 ouvert et à la perte de liaison. Le logiciel ne mesure pas l’arrêt des roues.
4. **Roulage progressif.** Mesurer la portée, la latence et la stabilité du retour de force à faible allure avant d’augmenter le gain. Les courses complètes de commande et les différents profils ne sont pas qualifiés en charge.

Un essai utile indique le montage, le profil XL-5, le profil FFB, la consigne, l’observation physique et les conditions du test. Retire les adresses matérielles et toute donnée d’appairage des comptes rendus publics.
