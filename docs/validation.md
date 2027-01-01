# Validation du Rustler et reproduction des tests

[Guide du montage](../README.md) · [Fiche technique](technique.md) · [Brochage](brochage.pdf)

Le tableau distingue ce qui a été observé sur le véhicule, ce que reproduisent les tests sur ordinateur et ce qui demande encore une mesure. Une consigne PWM affichée ou un acquittement USB ne prouvent pas un mouvement mécanique.

## Observations sur le matériel du projet

| Ensemble | Résultat observé | Conséquence pour le montage |
|---|---|---|
| G29 et station S3 | Passage en mode natif, lecture de l’axe, des pédales et des boutons. Le G29 a piloté la direction du Rustler par ESP-NOW. | Conserver le port USB natif pour le volant. Le port USB-UART sert à l’alimentation et aux diagnostics. |
| CYD | Navigation au volant, affichage des pédales et de la direction, déconnexion et reconnexion UART et redémarrage indépendant des cartes essayés. | Confirmer le demi-tour à 180°, les titres et les réglages FFB de cette version sur la dalle physique. |
| Génération PWM | Test avec 1 kΩ et relecture des impulsions par une autre broche réussis. L’ouverture du STOP a coupé les impulsions sans reprise après déverrouillage. | Le faisceau de conduite utilise deux résistances de 325 Ω en série, chacune sur son propre signal. Pas de pont D6–D7. |
| Direction | Mouvement à 1 450 et 1 550 µs, avec 1 450 µs vers la gauche. Butées relevées à 1 100 et 1 900 µs. | Neutre 1 500 µs. Les deux sens et les fins de course sont propres à ce châssis. |
| XL-5 et moteur | Le contact du fil de signal a été rétabli. Neutre accepté à 1 500 µs. Vers 1 550 µs, la LED s’éteint. Vers 1 600 µs, les roues libres tournent lentement vers l’avant et s’arrêtent au relâchement. | Vérifier le connecteur avant de modifier les consignes. Un BEC à 6 V ne prouve pas que le signal arrive au variateur. Ces seuils ont été observés à vide. |
| G29, ressort seul | Le réglage à 59 % a donné un ressenti satisfaisant au banc. | P2 isole le ressort. Ses paliers 55 et 60 % encadrent ce repère. Le test ne valide ni le mélange IMU ni le couple à 100 %. |
| Premier étage | La photo du montage montre le BEC à l’avant et l’IMU à l’arrière. Les deux fixations au châssis sont transversales. | Utiliser le [socle 07](../hardware/vehicle/b2_mini/README.md#sens-du-montage) et contrôler le sens des axes du capteur après remontage. |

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
| [Menus](../tests/test_tuning_menu.cpp), [mémoire](../tests/test_tuning_store.cpp) et [écran](../station/firmware/dashboard-cyd/tests/ecran.cpp) | Boutons, crans, annulation, aller-retour UART, comparaison des pixels des quatre titres, rendu partiel, perte d’écran, écriture désarmée, erreurs et relecture NVS. |
| [Cohérence](../tests/test_coherence.py) | Contrats identiques entre les deux environnements de compilation, inventaire des images, liens relatifs et ancres des guides. |
| [B2 Mini](../tests/test_b2_mini.py) | 36 fichiers du ZIP identiques aux exports séparés, 16 paires STEP/STL, deux assemblages STEP, dix logements Ø 3,2 × 5,2, pont de 47 et sept épaisseurs de cales. |
| [Ancienne tour B](../tests/test_tour_b.py) | Intégrité du ZIP, correspondance avec les fichiers séparés, 16 couples STEP/STL et diamètre des 18 logements sur les cinq tailles de perçage. |

Le scénario `imu_menu` commence sur P1, passe sur P2, règle 55 % puis confirme 60 % pendant l’armement. Il obtient les limites numériques 1, 140 et 153 sur 255, puis lit le gain enregistré après désarmement. Les [résultats du modèle](technique.md) précisent le profil de mesure employé pour isoler les effets de l’IMU.

Le 1er janvier 2027, la suite locale a réussi les 78 tests Python, dont les trois contrôles de la B2 Mini, les deux tests CTest (station et USB), les essais du capteur, de la mémoire, des menus et du CYD ainsi que les 24 scénarios radio. Les empreintes des quatre images de distribution sont inchangées. Le test des quatre titres détecte le défaut avec l’ancien bandeau et passe avec le nouveau. Les [captures](ecran.md#navigation) sont issues du rendu simulé.

La [migration V5.2 vers V8](appairage.md#passage-du-banc-v52-au-kit-autonome) a également été rejouée avec les binaires distribués du D1 V5.2 et de la station V5. Les mémoires, les anciennes données du secteur, les ports et l’appairage étaient simulés. Le lanceur initial a reproduit le refus du secteur D1. Avec les sauvegardes correspondantes, le nouveau lanceur a terminé la mise à jour en Sport et en Race, puis une seconde exécution sans écriture. Les tests incluent aussi les sauvegardes absentes ou altérées, les paires différentes et la reprise après la première écriture. La migration sur les cartes physiques reste à confirmer.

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

### D1 mini Pro

```sh
python -m pip install platformio==6.1.18
pio run -d d1 -e g29
python controle_image.py d1/.pio/build/g29/firmware.bin
```

La cible PlatformIO fixe Espressif 8266 4.2.1, Arduino 3.1.2, flash DIO 16 Mo à 40 MHz. Le 31 décembre 2026, le binaire recompilé localement était identique à [l’image distribuée](../images/D1.bin). La distribution occupe 294 784 octets avant le secteur privé à `0x48000`. Il reste **128 octets** de marge brute. Le contrôle porte sur l’image combinée et l’arrondi aux secteurs. Si la compilation dépasse cette limite, ne flashe pas et ne déplace pas la paire sans migration coordonnée.

### Station et CYD

Dans un terminal ESP-IDF **5.4.2** avec les outils ESP32-S3 et ESP32, utilise un répertoire neuf par cible.

```sh
idf.py -C station/firmware/station-s3 -D IDF_TARGET=esp32s3 build
idf.py -C station/firmware/dashboard-cyd -D IDF_TARGET=esp32 build
```

Le chargeur, la table de partitions et l’application S3 distribués proviennent du même build. Le CYD se compile et se flashe indépendamment. Les fichiers de développement dans `build/` ne remplacent pas automatiquement ceux de [la distribution](../images/). Les métadonnées ESP-IDF peuvent changer l’empreinte à chaque compilation. Conserve le jeu d’images correspondant aux empreintes du lanceur.

La [CI](../.github/workflows/ci.yml) compile les trois cartes et exécute la suite de simulation. Elle ne flashe jamais de matériel.

## Essais à terminer sur les cartes

1. **Alimentation.** Laisser la 3S vidéo débranchée pour les essais de commande. Vérifier les 5,00 V du MP1584EN avant le D1, puis leur stabilité lorsque le servo et le moteur sollicitent la batterie. Confirmer le calibre du fusible de dérivation et la tenue mécanique des connecteurs.
2. **Banc sans traction.** Contrôler le zéro de l’IMU, l’affichage des quatre pages, les signes droite et gauche du rappel, Carré, SHARE, la coupure du 24 V et la mémorisation du profil après redémarrage.
3. **Véhicule sur support.** Confirmer les deux butées sans contrainte, la marche avant à faible demande, le retour au neutre, le comportement réel du frein et la sélection AV/AR en Sport. Vérifier la réaction du XL-5 à D5 ouvert et à la perte de liaison. Le logiciel ne mesure pas l’arrêt des roues.
4. **Roulage progressif.** Mesurer la portée, la latence et la stabilité du retour de force à faible allure avant d’augmenter le gain. Les courses complètes de commande et les différents profils ne sont pas qualifiés en charge.

Un essai utile indique le montage, le profil XL-5, le profil FFB, la consigne, l’observation physique et les conditions du test. Retire les adresses matérielles et toute donnée d’appairage des comptes rendus publics.
