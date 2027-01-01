# Contrôler une voiture RC avec un volant à retour de force

[![Rustler V11 · Commandes du G29 vers la voiture, mesures de l’IMU vers le volant](docs/rustler.svg)](docs/technique.md)

**Pilote le Rustler sans PC.** Tourne le G29, dose les pédales et choisis le sens de marche aux palettes. La voiture renvoie ses mouvements à la station, qui traduit le roulis, le lacet et les bosses en efforts dans le volant. Le petit écran CYD te guide du centrage jusqu’au départ.

[**Télécharger la V11**](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/archive/refs/heads/main.zip) · [Installation](#installation) · [Commandes](#commandes-du-g29) · [Brochage A4](docs/brochage.pdf) · [B2 Mini](#b2-mini-et-vidéo-fpv) · [Diagnostic](#diagnostic-rapide)

| En conduite | Retour du châssis | Réglage du profil |
|:---:|:---:|:---:|
| [![Marche avant, profil P3, gain de 30 %](docs/cyd/01-avant.png)](docs/ecran.md#lire-les-jauges-et-changer-de-sens) | [![Diagnostic du roulis, du lacet et des deux sorties PWM](docs/cyd/22-diagnostic.png)](docs/ecran.md#diagnostic) | [![Réglages FFB avec la ligne Latéral et roulis sélectionnée](docs/cyd/18-reglages.png)](docs/ecran.md#régler-et-mémoriser-les-profils) |

*Captures du moteur de rendu de la V11 avec des données simulées. [Parcourir les 47 vues](docs/galerie.md) · [Lire le guide du CYD](docs/ecran.md)*

## Installation

**Déjà en V11 depuis le ZIP ?** Garde tes programmes. La version GitHub retire les chemins de compilation des images ESP32. Elle reconnaît celles du ZIP sans imposer de nouveau flash.

| Ton matériel actuel | Procédure |
|---|---|
| Station V10 ou V10.1 et écran 1.7.0-cyd180 | [Mettre à jour le CYD puis la station](docs/appairage.md#mettre-à-jour-lécran-puis-la-station). **Le D1 reste tel quel.** |
| Kit V8 du dépôt | [Mettre à jour la paire avec G29.cmd](docs/appairage.md#utiliser-g29cmd), puis [installer l’écran depuis la V8](docs/ecran.md#écran-neuf-ou-issu-de-la-v8). |
| Banc V5.2 | [Réutiliser la paire et les sauvegardes](docs/appairage.md#passage-du-banc-v52-au-kit-autonome). |
| Nouvelles cartes | [Câbler le montage](#branchement), puis [préparer le D1 et la S3](docs/appairage.md#première-installation-sur-deux-cartes-vierges) et [installer le CYD](docs/ecran.md#écran-neuf-ou-issu-de-la-v8). |

### Mise à jour depuis la V10 ou la V10.1

Sur le PC Windows du dernier flash, extrais le ZIP en entier et ferme les moniteurs série. Garde **`rc_pairing_local.hpp`** et les sauvegardes sur ce PC. Débranche les batteries, les fils du moteur, le 5 V externe du D1 ainsi que le 24 V et l’USB du G29. Déconnecte le faisceau S3–CYD hors tension.

1. **Écran seul en USB** → lance [Installer-CYD.cmd](Installer-CYD.cmd). Choisis son port et valide par `FLASH` à la demande. Attends la relecture de `1.8.0-cyd180`. Débranche l’écran.
2. **Station seule sur USB-UART** → lance [Installer-V11.cmd](Installer-V11.cmd). Confirme la carte et le fichier d’appairage, puis `FLASH`. Attends la vérification de la S3.
3. **Hors tension** → reconnecte le faisceau du CYD. Les deux programmes utilisent le même protocole d’affichage. Laisse le moteur débranché pour l’essai.

Si le transfert s’interrompt, relance le même outil depuis le même dossier. [Reprise et retour à la sauvegarde](docs/appairage.md#mettre-à-jour-lécran-puis-la-station)

## Premier départ

> [!IMPORTANT]
> Fixe le G29 et garde la jante dégagée. Le volant peut se recentrer seul, même voiture désarmée. Le STOP sur D5 coupe les signaux de la voiture. Le 24 V du G29 reste indépendant. Pour le premier essai, garde les deux fils du moteur débranchés.

| 1 · Prêt au départ | 2 · Préparer les effets | 3 · Armer |
|:---:|:---:|:---:|
| ![Choix du pilote à l’arrêt](docs/cyd/29-pret.png) | ![Barre de progression de R3](docs/cyd/30-r3.png) | ![Appui sur le bouton menu à 100 %](docs/cyd/34-menu-ok.png) |

1. Relâche le STOP, vérifie le contact fermé entre D5 et GND et laisse le Rustler immobile, à plat. Branche le G29 sur le port USB natif de la S3. Attends la fin du balayage, du centrage et du calage de l’IMU.
2. Volant centré, pédales libres, maintiens **R3** et relâche à **100 %**. Attends **Prêt à armer**. Pour conduire sans effets, saute cette étape.
3. Maintiens **☰** pendant une seconde et relâche à **100 %**. Vérifie **ARMÉ** et, si demandé, **FFB ON**. Chaque armement repart en marche avant.
4. Tourne légèrement la jante, puis incline doucement le châssis vers la droite. Avec l’effet de roulis actif, la composante de retour doit pousser vers la gauche. Essaie **Carré**, puis **PS**. Coupe les alimentations avant de reconnecter le moteur.

**État des essais** — La direction, l’accélération à faible régime et le retour au neutre ont été observés sur ce Rustler. La nouvelle interface, ses confirmations et les parcours d’installation ont été testés sur ordinateur. [Ce qui reste à vérifier sur la voiture](docs/validation.md#essais-à-terminer-sur-les-cartes)

## Commandes du G29

| Commande | Effet |
|---|---|
| **PS** | Désarme la voiture et interrompt le rappel de veille. |
| **Carré** | Coupe les effets de conduite. La voiture reste armée. |
| **R3**, puis **☰** | Prépare le retour de force, puis arme. Maintiens chaque bouton séparément et relâche à 100 %. |
| **Palette gauche** · **palette droite** | Sélectionnent respectivement la marche AR et la marche AV en Sport. |
| **L3** | Passe de P1 à P2, P3 puis P1, même armé si les deux pédales sont libres. |
| **+** et **−** | Ajustent le gain du profil actif par pas de 5 points depuis Conduite. |
| **← →** puis **↑ ↓** | Ouvrent les réglages une fois désarmé et sélectionnent une ligne. |
| **Croix**, molette, **Croix** | Ouvre, ajuste puis valide une valeur. Rond annule. |
| **Triangle** | Revient à Conduite. Depuis Conduite, maintiens 1 s une fois désarmé pour le diagnostic. |

### Changer de sens

En **Sport**, immobilise la voiture et laisse les pédales libres au moins **0,5 s**. Tire une seule palette. La station attend l’acquittement du D1 au neutre avant d’afficher le sens pendant **1,2 s**. Le nouvel état reste ensuite visible en haut de l’écran. En cas de refus, corrige la cause et redonne un coup de palette.

| Palette gauche | Palette droite | Exemple de refus |
|:---:|:---:|:---:|
| ![Marche arrière](docs/cyd/06-confirmation-ar.png) | ![Marche avant](docs/cyd/07-confirmation-av.png) | ![Changement refusé, pédales enfoncées](docs/cyd/09-refus-pedales.png) |

L’encart confirme **le choix reçu par le D1**. Le Rustler ne mesure pas la rotation des roues. Le profil logiciel doit correspondre au profil physique du XL-5. **Sport n° 1** permet la marche arrière et limite les freinages successifs. **Race n° 2** garde la marche avant et le freinage répété. [Comprendre le freinage et le mode du variateur](docs/technique.md#sélection-de-sens-et-freinage)

### Direction et pédales

La plage utile du G29 est de **270°**. Les butées virtuelles se font sentir à partir de ±127° et atteignent leur maximum à ±135° lorsque le FFB est actif. Les fins de course D6 mesurées sur ce châssis sont de **1 100 µs à gauche, 1 500 µs au centre et 1 900 µs à droite**.

| Demande sur D7 | Repos | 50 % | 100 % |
|---|---:|---:|---:|
| Accélérateur en AV | 1 500 µs | 1 750 µs | 2 000 µs |
| Frein en AV, si autorisé | 1 500 µs | 1 250 µs | 1 000 µs |
| Accélérateur en AR, Sport | 1 500 µs | 1 400 µs | 1 300 µs |

Le frein est prioritaire. En marche arrière, il commande le neutre. Ces durées sont des consignes électriques. Sur les roues levées, la rotation avant a commencé vers 1 600 µs.

## Retour de force et profils CYD

Les trois profils ont les mêmes six réglages. Le **gain global** agit sur le mélange du **recentrage**, de l’**amortissement**, du **latéral avec roulis**, du **lacet** et des **bosses**. Tu peux modifier le roulis sans augmenter le recentrage.

- **P1 et P3** démarrent à 5 % sur chaque ligne. Règle-les indépendamment.
- **P2** démarre avec un gain de 5 %, le recentrage à 100 % et les autres effets à zéro. Utilise-le pour isoler le rappel.
- Un changement par **L3** en conduite se fait progressivement en **0,5 s**. Les valeurs existantes sont conservées. Les réglages effectués en roulant sont enregistrés après désarmement, effets arrêtés.

La jauge **Cons. FFB** indique ce que la station demande au G29. Elle ne mesure pas le couple dans tes mains. [Régler les six paramètres](docs/ecran.md#régler-et-mémoriser-les-profils) · [Voir le calcul des effets](docs/technique.md#force-envoyée-au-volant)

## Branchement

[![Commande du Rustler sur LiPo 2S, convertisseur 5 V, IMU, STOP, servo et XL-5](docs/brochage.png)](docs/brochage.pdf)

[Ouvrir en pleine résolution](docs/brochage.png) · [Imprimer en A4 paysage](docs/brochage.pdf)

### Voiture

Le **D1 mini Pro ESP8266 de 16 Mo** commande le servo et le XL-5 3018R. La LiPo 2S alimente en parallèle le variateur et le convertisseur externe. Règle le MP1584EN à **5,00 V au multimètre** avant de brancher le D1. Le **6 V du BEC d’origine** alimente uniquement le servo. Les masses sont communes et les deux positifs restent séparés.

| D1 mini Pro | Connexion |
|---|---|
| **5V · G** | Sortie du convertisseur 5 V et retour de masse. Débranche le +5 V externe avant de passer sur USB. |
| **3V3 · G** | VIN et GND du module Adafruit LSM6DSOX, adresse `0x6A`. |
| **D1 · D2** | SCL sur GPIO5 et SDA sur GPIO4. Place X vers l’avant, Y vers la gauche et Z vers le haut. |
| **D5** · GPIO14 | Contact normalement fermé du STOP vers GND. |
| **D6** · GPIO12 | Signal du servo à travers 325 Ω en série. |
| **D7** · GPIO13 | Signal du XL-5 à travers une seconde résistance de 325 Ω en série. |

### Station

La **S3 DevKitC-1 N16R8** reçoit le G29 sur l’USB natif et son alimentation par USB-UART. Le **CYD ESP32-2432S028** utilise sa propre alimentation USB. Le rendu cible la dalle **ST7789 de 320 × 240 pixels**, en paysage retourné de 180°.

| S3 | CYD |
|---|---|
| TX · GPIO17 | RX · GPIO22 |
| RX · GPIO18 | TX · GPIO27 |
| GND | GND |

[Contrôler la liaison série](docs/ecran.md#branchement-sur-la-station) · [Boîtier, façade et support du volant](hardware/README.md#station-au-volant)

## B2 Mini et vidéo FPV

[![B2 Mini avec la nacelle GM3 entre les longerons et le Moonlight au-dessus du D1](hardware/vehicle/b2_mini/Rustler-B2-Mini.png)](hardware/vehicle/b2_mini/README.md)

La **B2 Mini** recule l’axe vidéo de **20 mm**. Le socle 07 porte le convertisseur à l’avant et l’IMU à l’arrière. Le pont amovible place la nacelle GM3 entre les bras du renfort 6719. La LiPo 3S vidéo reste indépendante de la 2S de propulsion.

Commence par [mesurer le passage entre les longerons](hardware/vehicle/b2_mini/README.md#mesures-avant-impression). Essaie la hauteur Z41 avec deux cales de 5 mm avant de descendre. Les coins de la nacelle peuvent toucher le renfort en Z36. Vérifie les dégagements sur le châssis avant toute découpe.

[Guide et visserie](hardware/vehicle/b2_mini/README.md) · [Notice illustrée](hardware/vehicle/b2_mini/Rustler-B2-Mini.pdf) · [Kit STEP et STL](hardware/vehicle/b2_mini/Rustler-B2-Mini-STEP-STL.zip) · [Toutes les pièces](hardware/README.md)

## Diagnostic rapide

| Ce que tu vois | Premier contrôle |
|---|---|
| **Station hors ligne** | Vérifie la paire de versions S3 et CYD, la masse commune et les deux fils TX/RX croisés. |
| **STOP** au démarrage | Vérifie le contact fermé D5–GND. Une fois la cause corrigée, redémarre le D1. |
| **IMU** en préparation | Laisse le châssis immobile et à plat. Si le calage ne finit pas, vérifie l’alimentation et le sens des fils SDA et SCL. |
| **FFB ON** mais aucun effet en inclinant la voiture | Vérifie le gain et la ligne Latéral + roulis. Tourne légèrement la jante puis incline la voiture aussitôt. Les effets dynamiques s’estompent après 4,7 s sans mouvement du volant. |
| **FFB interrompu** | Désarme avec PS, puis maintiens Triangle 1 s pour lire la dernière coupure. Après correction, refais R3 puis ☰. |

Pour conserver jusqu’à cinq minutes de relevés, branche la S3 en USB-UART sur le PC du flash et lance [FFB-5min.cmd](FFB-5min.cmd). Le préfixe `V10.1` du journal reste normal en V11. [Lire les champs du diagnostic](docs/ecran.md#diagnostic)

## Développement

[Sources station et écran](station/) · [Sources voiture](d1/) · [Contrats et cadences](docs/technique.md) · [Tests et latences simulées](docs/validation.md) · [Contribuer](AGENTS.md) · [Licence MIT](LICENSE)

La commande `sh tests/verify.sh` lance les contrôles hors matériel. Les [instructions de compilation](docs/validation.md#compiler-les-trois-cartes) précisent les outils pour chaque carte. Les [vérifications GitHub](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/actions/workflows/ci.yml) n’ouvrent aucun port série et ne flashent rien.
