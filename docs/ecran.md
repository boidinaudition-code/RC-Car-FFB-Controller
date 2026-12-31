# Écran CYD et réglages du G29

[Retour au guide du Rustler](../README.md)

La station S3 lit les boutons du G29 et conserve les trois profils. Le CYD affiche les données et confirme à la station que le rendu fonctionne. La mise à jour par `G29.cmd` concerne les cartes de conduite. Pour changer le sens de l’affichage, mets à jour [l’application du CYD seul](#compiler-et-tester).

Le [pilote ST7789](../station/components/cyd_panel/src/st7789_panel.cpp) applique un demi-tour de **180°** à toute la dalle en paysage. Le texte d’attente, les menus et les jauges gardent les mêmes coordonnées logiques en 320 × 240. Les commandes du G29 et le sens des jauges restent identiques. Le bandeau réserve désormais 62 pixels au titre pour afficher intégralement `FFB avance` et `Telemetrie` sans empiéter sur le statut FFB.

## Branchement sur la station

La cible du dépôt est un **ESP32-2432S028** avec ESP32 classique, flash de 4 Mio et écran **ST7789** en paysage, 320 × 240 pixels. Vérifie le contrôleur de la dalle et les marquages GPIO si la révision diffère. L’interface de commande utilise le volant, sans tactile.

| Station ESP32-S3 | CYD | Signal |
|---|---|---|
| GPIO17, TX | GPIO22, RX | Données à afficher |
| GPIO18, RX | GPIO27, TX | Identification et retour de rendu |
| GND | GND | Masse commune |

Utilise l’UART à 115 200 bauds, 8 bits, sans parité, 1 bit d’arrêt, logique 3,3 V. Alimente chaque carte en 5 V par sa propre prise USB, côté USB-UART pour la S3. Garde son port USB natif pour le volant. Seuls les trois fils du tableau relient les cartes. Laisse les broches 3V3 séparées et n’applique jamais 5 V sur les GPIO.

## Navigation

Une fois les liaisons USB et radio établies, relâche les boutons. Depuis **Conduite**, appuie à droite pour ouvrir **Rapides**, puis à droite une deuxième fois pour ouvrir **FFB avancé** lorsque la voiture est désarmée.

| Action | Commande du G29 |
|---|---|
| Changer de page | Gauche ou droite sur la croix directionnelle |
| Choisir une ligne | Haut ou bas |
| Ouvrir un réglage puis le confirmer | Croix ou clic central de la molette |
| Modifier une valeur | Molette, boutons + et − ou croix directionnelle |
| Abandonner la modification | Rond |
| Revenir à Conduite et annuler une saisie en cours | Triangle |

| Conduite | Rapides |
|---|---|
| ![Conduite avec le profil P2 réglé à 60 %](visuels/conduite.png) | ![Choix du profil actif P1](visuels/rapides.png) |
| **FFB avancé** | **Télémétrie** |
| ![Modification du lacet de P1 à 10 % avant confirmation](visuels/ffb.png) | ![Accélération latérale et vitesse de lacet simulées](visuels/telemetrie.png) |

Ces aperçus proviennent du moteur de rendu de l’écran avec des **données simulées**. Les valeurs illustrent différents réglages et états de conduite.

### Ce que tu peux régler

- **Rapides** permet de choisir P1, P2 ou P3 une fois désarmé. Le gain global reste accessible en conduite, avec une variation maximale de 5 points par validation. Luminosité, expo, progressivité et plage sont affichées mais non modifiables sur cette station.
- **FFB avancé** donne accès au recentrage, à l’amortissement, à l’effort latéral, au lacet, aux bosses et au gain global. Chaque réglage va de 0 à 100 % par pas de 5 points. La station saute cette page quand la voiture est armée.
- **Conduite** est la page à retrouver pour les gestes R3 et OPTIONS. La station propose quatre pages au total. Le cinquième repère du dessin correspond à la page Système que la V8 n’ouvre pas. Le D1 étalonne l’IMU automatiquement au démarrage.

Une confirmation applique la valeur en mémoire vive. Pour la conserver après extinction, désarme avec SHARE ou PS, relâche le bouton et laisse la liaison se rétablir. La S3 enregistre les valeurs après au moins 400 ms sans nouvelle validation, une fois les deux cartes désarmées et le retour de force coupé. Vérifie dans **Rapides**, hors édition, que `Non sauvegarde` a disparu. Le diagnostic série de la S3 indique `nvs=OK`, `PENDING` ou `ERROR`. Une coupure avant enregistrement perd les dernières modifications.

### Lire les indications

| Indication | Interprétation |
|---|---|
| `FFB PRET` | La station a retenu la demande R3 pour la session. |
| `FFB ON` | L’effet est autorisé. La consigne peut rester nulle au centre ou s’arrondir à zéro aux premiers crans. |
| Pédales | Le pourcentage affiché est tronqué. La commande est arrondie au point le plus proche, avec un écart possible d’un point. [Exemple de calcul](technique.md#commandes-de-conduite). |
| Consigne FFB | Pourcentage signé de commande numérique, sans mesure du couple mécanique. |
| Direction | Échelle interne du D1 et de la S3, +1 000 à gauche et −1 000 à droite. |
| Limite | Ce champ du CYD ne représente pas la course moteur disponible. La sélection AV ou AR se lit sur la LED du D1. |
| Télémétrie | Accélération latérale, vitesse de lacet, état IMU et signal radio s’il est disponible. La V8 ne fournit ni tension LiPo ni mesure de RTT. |

## Diagnostic de liaison

Si `Attente liaison UART v5...` persiste, vérifie d’abord la masse et le croisement TX/RX. Si les valeurs bougent mais que la navigation ne répond pas, vérifie le retour GPIO27 vers GPIO18, la liaison avec le D1 et la présence du G29. Une saisie non validée est annulée quand l’affichage devient indisponible. La commande de la voiture reste indépendante du CYD.

La [station](../station/firmware/station-s3/main/main.cpp) utilise le protocole UART v5 et envoie un état toutes les 50 ms environ. Le [firmware CYD](../station/firmware/dashboard-cyd/main/uart_link.hpp) s’identifie en 1.6.0. Il renvoie le numéro de l’état rendu et un compteur environ toutes les 200 ms. À 500 ms sans données fraîches, l’écran repasse en attente. La station suspend les menus après 500 ms sans confirmation de rendu valide.

## Compiler et tester

Depuis la racine du dépôt, dans un terminal ESP-IDF 5.4.2, utilise un répertoire distinct de celui de la S3.

```sh
idf.py -C station/firmware/dashboard-cyd -D IDF_TARGET=esp32 build
```

Hors tension, débranche le faisceau UART. Branche uniquement le CYD au PC, ferme tout moniteur série et remplace `COMx` par son port USB réel.

**CYD déjà programmé pour le Rustler.** La partition `factory` commence à `0x10000`. Cette commande met à jour l’application seule et conserve le chargeur, la table de partitions et la NVS.

```sh
idf.py -C station/firmware/dashboard-cyd -p COMx app-flash
```

Sans la station, le message `Attente liaison UART v5...` doit être lisible à l’endroit. Coupe l’alimentation avant de rebrancher l’UART, puis vérifie que les jauges bougent dans le sens habituel.

**Écran neuf de la même révision.** Installe aussi le chargeur et la table de partitions.

```sh
idf.py -C station/firmware/dashboard-cyd -p COMx flash monitor
```

Le test suivant utilise g++ avec C++17 sous Linux. Il vérifie l’encodage par la station, la réception par le CYD, les quatre pages, le rendu complet de chaque titre au pixel près, le rendu partiel, la réponse UART et le délai de perte de liaison. Le demi-tour appliqué par le pilote de la dalle reste à vérifier sur le matériel.

```sh
sh station/firmware/dashboard-cyd/tests/ecran.sh
```

Ajoute `--apercus` pour régénérer les quatre PNG de ce guide avec la commande `convert` d’ImageMagick. Le test ne vérifie ni les signaux électriques ni la dalle physique.
