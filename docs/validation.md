# Rustler V11 · Essais et mesures

[Accueil](../README.md) · [Données techniques](technique.md) · [Galerie du CYD](galerie.md) · [Installation](appairage.md)

## Observations sur le matériel du projet

Les relevés ci-dessous proviennent des essais successifs du prototype. La validation des nouveaux écrans V11 sur la dalle et l’essai en roulage restent à faire.

| Ensemble | Observation au banc |
|---|---|
| G29, station et radio | Le G29 a piloté la direction du Rustler par ESP-NOW. Les pédales, les boutons et les changements de page ont été vus sur le CYD. |
| PWM et STOP | La boucle de mesure avec 1 kΩ a confirmé les impulsions. Le STOP les a coupées. Le déverrouillage mécanique seul ne les a pas relancées. |
| Servo de direction | Le servo tourne à gauche à 1 450 µs et à droite à 1 550 µs. Les deux fins de course mesurées valent 1 100 et 1 900 µs. |
| XL-5 et moteur | Après correction d’un faux contact sur le signal, le neutre à 1 500 µs est accepté. Premières rotations à vide vers 1 600 µs dans le bon sens et arrêt au relâchement. |
| LSM6DSOX | Une lecture de 12 secondes à l’arrêt a atteint l’état OK après 458 échantillons, avec un maximum de quatre mots en attente. Les valeurs varient quand le châssis bouge. Cette capture ne mesure pas la stabilité sur une sortie entière. |
| Retour de force | Le ressort de rappel et le retour automatique depuis un fort braquage ont été observés. Le couple réel de la jante et la latence complète n’ont pas été mesurés. |

## Temps de réponse simulés

Le [test de latence](../tests/latence.py) fait varier la phase des événements. Il totalise 8 000 observations de commande et 100 essais de roulis. Le 95ᵉ centile est la durée sous laquelle se trouvent 95 % des observations.

| Intervalle mesuré par le logiciel | Moyenne | 95ᵉ centile |
|---|---:|---:|
| Rapport G29 disponible → début de l’impulsion D6 | 15,10 ms | 25,60 ms |
| Rapport G29 disponible → début de l’impulsion D7 | 14,80 ms | 25,30 ms |
| Début du roulis imposé → première consigne FFB non nulle | 19,15 ms | 24,30 ms |

Ces chiffres n’incluent ni les délais réels de transport USB et radio, ni la réponse mécanique du servo, du variateur ou du G29. Le [banc de réactivité](../tests/reactivite/README.md) étudie séparément la montée en force à partir du premier échantillon affecté, pour plusieurs intensités et phases. Ses délais ont donc une origine différente.

## Vérifications automatisées

Sous Linux ou WSL, prévoir Python 3.10 ou plus récent avec venv et Tk, Bash, GCC/G++ avec C++17 et UBSan, CMake, Make et les utilitaires GNU. Depuis la racine du dépôt, lance la suite complète hors matériel.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install esptool==5.1.0 pyserial==3.5
sh tests/verify.sh
```

| Contrôle | Couverture |
|---|---|
| [Images](../images/SHA256SUMS) et [cohérence](../tests/test_coherence.py) | Empreintes, séparation du chargeur et de la table S3, contrats partagés, liens et dimensions des captures |
| [Installation](../tests/test_installation.py) et [mises à jour](../tests/test_mise_a_jour.py) | Identification, appairage, reconnaissance des applications, refus des images inconnues, absence d’écriture lorsque les programmes sont à jour |
| [Station et USB](../station/tests/) | 15 tests natifs, dont les rapports G29, les menus et le ressort |
| [Écran](../station/firmware/dashboard-cyd/tests/) | 459 trames série, 47 images de référence, priorités et délais d’expiration |
| [Radio et conduite](../tests/radio.sh) | 58 scénarios à deux cadences, profils, armement, changements de sens, arrêt, pertes de liaison et défauts |
| [Réactivité](../tests/reactivite/) | 2 100 combinaisons simulées de signaux, phases, sens et réglages |

La suite locale V11 a réussi les 91 tests Python et les 15 tests natifs, ainsi que les scénarios radio, les rendus et les contrôles de réactivité. Les 47 captures de la [galerie](galerie.md) correspondent pixel pour pixel aux références du moteur de rendu.

Pendant la préparation de la V11, des essais de migration supplémentaires sur les anciennes images ont couvert **256 simulations de station** et **31 simulations du CYD**, avec sauvegarde, refus, interruption, reprise et restauration. Ils utilisent aussi les archives de départ conservées séparément. La suite publique fonctionne sans ces archives et sans clés de l’utilisateur.

Pour isoler un test, exécute `sh tests/radio.sh latence` ou `bash tests/reactivite/run.sh`. Le script de [rendu](../station/firmware/dashboard-cyd/tests/ecran.sh) peut aussi générer les PNG avec ImageMagick.

## Compiler les trois cartes

### D1 mini Pro

```sh
python -m pip install platformio==6.1.18
pio run -d d1 -e g29
python controle_image.py d1/.pio/build/g29/firmware.bin
```

La cible utilise la plateforme Espressif 8266 4.2.1, Arduino 3.1.2 et une flash de 16 Mo en DIO à 40 MHz. L’[image D1](../images/D1.bin) occupe 276 320 octets. La fin arrondie au secteur est à `0x44000`. L’appairage commence à `0x48000`. Le D1 des kits V10 et V10.1 reste compatible.

### Station et CYD

Dans un terminal ESP-IDF 5.4.2 avec les cibles ESP32-S3 et ESP32, utilise un répertoire de compilation par projet.

```sh
idf.py -C station/firmware/station-s3 -D IDF_TARGET=esp32s3 build
idf.py -C station/firmware/dashboard-cyd -D IDF_TARGET=esp32 build
```

Les trois cibles ont été compilées localement. Les applications de distribution utilisent 877 824 octets pour la S3 et 1 198 672 octets pour le CYD. Les chemins de compilation des composants externes au projet ESP-IDF sont réduits à des chemins relatifs dans les messages d’erreur. Les lanceurs valident les empreintes des programmes distribués. Une recompilation locale peut avoir une autre empreinte.

La quatrième image, `S3-init.bin`, est réservée à l’[installation sur station vierge](appairage.md#première-installation-sur-deux-cartes-vierges). Elle réunit le chargeur de référence de 20 928 octets, un remplissage à `0xFF` puis la table de 3 072 octets à `0x8000`. La [CI](../.github/workflows/ci.yml) compile les trois cibles et lance les tests sans flasher de carte.

## Essais à terminer sur les cartes

1. **Moteur débranché**, vérifier le sens d’affichage, les deux progressions d’appui, la préparation par R3, l’armement par ☰ et le désarmement par PS.
2. Tester L3, le réglage de gain, la persistance des profils après désarmement et la dernière coupure avec Triangle. Comparer les mouvements de la voiture aux mesures et à la consigne FFB.
3. En Sport, vérifier les confirmations AV et AR au neutre et le refus lorsque les pédales sont enfoncées. En Race, vérifier l’indisponibilité de la marche arrière.
4. Sur support et à faible demande, vérifier le sens physique des roues et l’arrêt. Tester le freinage du XL-5 dans le mode choisi. Avant d’augmenter l’allure, vérifier la portée et la tenue du rappel en conditions réelles.

## Contrôles mécaniques

### B2 Mini

Le [guide de montage](../hardware/vehicle/b2_mini/README.md) détaille les mesures et la pose du pont. Pour rejouer le [contrôle CAO](../hardware/vehicle/b2_mini/verifier.py) depuis la racine, installer les [dépendances mécaniques](../hardware/README.md#régénérer-et-contrôler-les-pièces) puis lancer la commande suivante.

```sh
python hardware/vehicle/b2_mini/verifier.py
```

Le 1er janvier 2027, le réimport avec CadQuery 2.7.0 a confirmé les seize STEP unitaires et les maillages STL fermés avec un écart de volume maximal de **0,0291 %** pour un seuil de 0,1 %. Les deux soustractions entre le socle 07 et le [socle de référence](../hardware/vehicle/socle/pieces/07_Socle_M2.step) ne laissent aucun volume résiduel mesurable.

| Contrôle statique | [Z41 avec deux cales de 5](../hardware/vehicle/b2_mini/Assemblages/Rustler-B2-Z41.step) | [Z36 sans cale](../hardware/vehicle/b2_mini/Assemblages/Rustler-B2-Z36.step) |
|---|---:|---:|
| Solides valides dans le STEP | 38 | 36 |
| Gabarit GM3 au plus près du renfort estimé | 0,5 mm | 0,5 mm avec coins dégagés |
| Ventilateur au plus près du pont | 1,3 mm | 1,3 mm |
| Ventilateur au plus près du gabarit GM3 | 10,7 mm | 5,7 mm |

Lors de la conception, l’essai séparé avec un gabarit rectangulaire plein à Z36 a montré **154,8 mm³ d’interférence avec les plots avant**. Le STEP Z36 suppose les coins dégagés sur 5 mm. Les essais de dépose par positions successives ont porté sur le recul du pont de 0 à 4 mm puis son levage, et sur la coque seule de 0 à 12 mm puis son levage. La [notice du kit](../hardware/vehicle/b2_mini/LIRE-MOI.txt) précise leur portée. Le vérificateur ci-dessus contrôle les positions assemblées uniquement.

#### Relevés sur la voiture

À compléter sur la voiture avant de retenir la position la plus basse. L’armature et le pare-brise sont estimés. Les attaches 6720, la flexion, les fils et les mouvements combinés de la nacelle peuvent imposer davantage de jeu.

| Relevé ou essai | Repère pour la vérification | Résultat réel |
|---|---|---|
| Largeur minimale entre longerons | Jauge 47/48 sur toute la longueur, contrôle du centrage | À mesurer |
| Hauteur P des plots et dégagement d sous les coins | Plus grand P depuis le dessus de 07, plus petit d entre les deux coins | À mesurer |
| Cales et vis du GM3 | [Calcul de la hauteur](../hardware/vehicle/b2_mini/README.md#choix-des-cales), engagement utile des quatre vis | À déterminer |
| Montage et dépose | Pont, verrouillage de coque, vis, dégagement des câbles et des trois antennes | À essayer hors tension |
| Mouvement et visibilité | Braquage, compression, angles combinés, autotest du GM3 et champ de vision | À vérifier |
| Température et portée | Température du Moonlight à l’arrêt, portée vidéo coque fermée et portée ESP avec puis sans vidéo | À vérifier |

### Ancienne tour B et socle M2

Le contrôle CAO complet s’exécute séparément de la simulation. Installer les [dépendances mécaniques](../hardware/README.md#régénérer-et-contrôler-les-pièces) puis lancer la commande suivante depuis la racine.

```sh
python hardware/vehicle/tour_b/verifier.py
```

Le contrôle du 31 décembre 2026 a donné les résultats suivants.

| Contrôle numérique | Résultat |
|---|---|
| [Socle](../hardware/vehicle/socle/generate.py) | 28 contrôles réussis avec les cotes locales. Les points châssis sont espacés de 44 mm et les quatre logements mesurent Ø 3,2 × 5,2 mm. La comparaison au maillage tiers d’origine n’a pas été refaite. |
| [Kit](../hardware/vehicle/tour_b/README.md) | 8 pièces nominales, éprouvette comprise, et 8 variantes de perçage. STEP valides, STL fermés et volumes concordants à 0,3 % près. Les deux lots contiennent 9 pièces rigides et 2 supports souples. |
| [Assemblages](../hardware/vehicle/tour_b/verifier.py) | Aucune interférence volumique détectée entre les 11 solides assemblés, les 11 en vue éclatée ou les 74 de l’implantation statique. La projection du ventilateur centré de 25 × 25 mm traverse librement le pont. |

**Avant de découper la carrosserie**, essayer l’éprouvette avec les inserts M2 de Ø extérieur 3,5 × 4 mm. Présenter le gabarit puis assembler à blanc. Vérifier la place du D1, la fixation de la 3S vidéo et les dégagements en braquage, suspension comprimée et nacelle en mouvement. Contrôler le chemin des trois coaxiaux d’antenne et du câble caméra. Mesurer la température à l’arrêt et comparer la portée avec et sans vidéo. Ces essais physiques restent à faire.
