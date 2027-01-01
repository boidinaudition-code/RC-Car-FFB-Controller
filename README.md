# Rustler 4×4 au volant du Logitech G29

[![Tests et compilation](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/actions/workflows/ci.yml)
![Version du kit](https://img.shields.io/badge/kit-V8-007963)
![Mode autonome](https://img.shields.io/badge/conduite-sans_PC-145675)
[![Licence MIT](https://img.shields.io/badge/licence-MIT-465F71)](LICENSE)

Pilote un **Traxxas Rustler 4×4** avec le volant, les pédales et les palettes d’un **Logitech G29**. La station ESP32-S3 lit le volant en USB et communique avec le D1 mini Pro de la voiture en ESP-NOW. Le mouvement du châssis module le retour de force. Tu peux régler les effets sur le CYD avec les boutons du G29, sans ordinateur et sans reflasher.

**[Télécharger le kit complet](https://github.com/boidinaudition-code/RC-Car-FFB-Controller/archive/refs/heads/main.zip)** · [Brochage A4](docs/brochage.pdf) · [B2 Mini et socle M2](hardware/vehicle/b2_mini/README.md) · [Installation](#installation) · [Commandes](#commandes-du-g29) · [Réglages FFB](#retour-de-force-et-profils-cyd) · [Diagnostic](#diagnostic-rapide) · [Essais](docs/validation.md)

> **État du prototype**
>
> La direction au G29 et la marche avant à faible régime ont fonctionné sur la voiture. La combinaison des palettes, du freinage, de l’IMU et du réglage en direct a été testée en simulation. Les essais physiques de l’ensemble restent à terminer. Commence moteur débranché.

| Conduite | Réglage des effets | Télémétrie |
|:---:|:---:|:---:|
| ![Page Conduite du CYD](docs/visuels/conduite.png) | ![Page FFB avancé du CYD](docs/visuels/ffb.png) | ![Page Télémétrie du CYD](docs/visuels/telemetrie.png) |

*Aperçus produits par le logiciel du CYD avec des données simulées. Les réglages affichés illustrent plusieurs profils.*

## Du volant à la voiture

```mermaid
flowchart LR
  G["G29 · pédales et palettes"] -->|USB| S["Station ESP32-S3"]
  S -->|Ressort USB| G
  S <-->|UART| C["Écran CYD"]
  S -->|Commandes ESP-NOW| D["D1 mini Pro"]
  D -->|Télémétrie| S
  I["IMU LSM6DSOX"] -->|I²C| D
  D -->|D6| V["Servo de direction"]
  D -->|D7| E["XL-5 et moteur"]
  B["STOP normalement fermé"] -->|D5| D
```

| Côté | Matériel | Rôle |
|---|---|---|
| Volant | Logitech G29 avec alimentation 24 V et pédalier | Direction, accélérateur, frein, palettes et commandes du menu. L’embrayage reste libre. |
| Station | ESP32-S3-DevKitC-1 N16R8, flash 16 Mo, PSRAM 8 Mo | Hôte USB, radio chiffrée, calcul du rappel et sauvegarde des réglages. |
| Écran | ESP32-2432S028, ESP32 classique, dalle ST7789 320 × 240 | Affichage et réglages depuis le volant. La conduite reste possible sans écran. |
| Voiture | D1 mini Pro ESP8266, flash 16 Mo | Commande du servo et du variateur à 50 Hz, arrêt local et télémétrie. |
| Capteur | Adafruit LSM6DSOX 4438, adresse `0x6A` | Accélérations et rotations à 208 Hz. Le capteur agit sur le retour de force, jamais sur la direction. |
| Traction | Traxxas XL-5 3018R, servo d’origine, LiPo 2S 7,4 V | Le BEC du XL-5 alimente le servo. Un convertisseur MP1584EN séparé alimente le D1. |

## B2 Mini et vidéo FPV

[**Guide de montage et visserie**](hardware/vehicle/b2_mini/README.md) · [Kit STEP et STL](hardware/vehicle/b2_mini/Rustler-B2-Mini-STEP-STL.zip) · [Notice illustrée en cinq planches](hardware/vehicle/b2_mini/Rustler-B2-Mini.pdf) · [Socle 07](hardware/vehicle/b2_mini/STL/07_Socle_M2.stl)

[![B2 Mini, position du GM3 entre les longerons et comparaison des hauteurs](hardware/vehicle/b2_mini/Rustler-B2-Mini.png)](hardware/vehicle/b2_mini/README.md)

La **B2 Mini** recule l’axe vidéo de **20 mm**. Son pont amovible place le GM3 V2-20 entre les bras du renfort 6719. Le Moonlight, son ventilateur centré de 25 × 25 × 9 mm et les trois antennes se logent sous la coque dans le modèle. Le socle 07 reste en place sur les deux fixations transversales espacées de 44 mm, BEC 5 V à l’avant et IMU à l’arrière. Prévois dix inserts M2 de Ø extérieur 3,5 × 4 mm, dont six à poser si le socle est déjà équipé.

**Commence par les [trois outils de contrôle](hardware/vehicle/b2_mini/README.md#mesures-avant-impression).** Le jeu latéral estimé est de 0,5 mm par côté. Essaie d’abord Z41 avec deux cales de 5 mm, ou plus haut si les mesures l’imposent. À Z36 sans cale, les coins avant de la nacelle risquent de toucher le renfort. Valide les dégagements sur la voiture avant de réduire les cales ou de découper le pare-brise. Conserve le renfort intact.

Les [plans de la station](hardware/README.md) et la [notice de l’ancienne tour B](hardware/vehicle/tour_b/README.md) restent disponibles.

## Branchement

Le schéma ci-dessous couvre la **commande sur LiPo 2S**. La **LiPo 3S vidéo** alimente séparément le VTX et la nacelle en parallèle. Vérifie la tension propre au ventilateur et raccorde les deux antennes au VTX avant la mise sous tension. Débranche les deux batteries avant le câblage, le flash ou le démontage.

[![Schéma de commande sur LiPo 2S avec le convertisseur 5 V, l’IMU, le STOP, le servo et le XL-5](docs/brochage.png)](docs/brochage.pdf)

[Ouvrir en pleine résolution](docs/brochage.png) · [Imprimer en A4 paysage](docs/brochage.pdf)

### Voiture

Câble hors tension. La LiPo 2S alimente en parallèle le XL-5 et le convertisseur externe. Place le fusible de la branche électronique près du Y, avant son interrupteur. Le calibre de 1 A prévu pour cette branche reste à confirmer selon le câblage et la charge.

| D1 mini Pro | GPIO | Connexion |
|---|---:|---|
| 5V | — | OUT+ du MP1584EN réglé à **5,00 V** au multimètre avant raccordement |
| G | — | OUT−, masse IMU, COM du STOP et noir du XL-5 |
| 3V3 | — | VIN du LSM6DSOX |
| D1 | 5 | SCL de l’IMU |
| D2 | 4 | SDA de l’IMU |
| D5 | 14 | Contact normalement fermé du STOP, autre borne à G |
| D6 | 12 | Signal du servo, avec une résistance de 325 Ω en série |
| D7 | 13 | Petit fil blanc du XL-5, avec une seconde résistance de 325 Ω en série |

**Le fil rouge 6 V du XL-5 va uniquement au servo.** Relie le noir du servo directement au noir du variateur et établis la masse commune avec le D1. Ne réunis jamais les positifs 5 V et 6 V. Laisse le récepteur d’origine déconnecté et retire tout pont de test entre D6 et D7.

Fixe l’IMU rigidement, **X vers l’avant, Y vers la gauche, Z vers le haut**. Garde les fils I²C courts. À chaque démarrage, laisse le châssis à plat et immobile pendant au moins trois secondes. Le D1 refait le zéro automatiquement.

### Station

Branche le G29 sur le **port USB natif OTG** de la S3 et alimente la station en 5 V par USB-UART. Le CYD reçoit sa propre alimentation USB. Relie TX GPIO17 de la S3 à RX GPIO22 du CYD, RX GPIO18 à TX GPIO27 et les deux GND. L’UART fonctionne à 115 200 bauds en logique 3,3 V. [Branchement, menus et diagnostic du CYD](docs/ecran.md)

## Installation

Le dépôt distribue **un seul kit autonome**. Le ZIP de `main` contient directement le lanceur Windows, les images contrôlées et leurs sources. La station affiche `RC8 S3` et le D1 conserve son identifiant `RC7 D1`. Cette combinaison est celle du kit V8.

### J’ai déjà une paire fonctionnelle

1. Extrais le ZIP. Prévois Python 3.10 ou plus récent avec Tcl/Tk. Le premier lancement peut nécessiter Internet.
2. Débranche la LiPo 2S, la 3S vidéo si elle est installée, les fils du moteur, le fil **OUT+ du BEC externe vers le D1**, puis le 24 V et l’USB du G29. Ferme les moniteurs série.
3. Branche le D1 en USB et la S3 par USB-UART. Lance [G29.cmd](G29.cmd). S’il le demande, sélectionne **ton fichier privé existant** `rc_pairing_local.hpp`. Conserve-le hors du dépôt.
4. Si tu viens du [banc V5.2](docs/appairage.md#passage-du-banc-v52-au-kit-autonome), choisis le profil réel du XL-5, 1 pour Sport ou 2 pour Race. Sur une paire autonome, Entrée conserve les ports et le profil XL-5. Si les ports sont mémorisés, `P` relance leur détection et `M` change le choix Sport/Race. Vérifie le résumé et tape `FLASH` lorsque le programme le demande.
5. Attends la relecture des cartes. Le lanceur ne réécrit que les zones nécessaires. Un D1 déjà identique conserve son programme. Le CYD compatible reste en place. Pour le demi-tour à 180° et les deux titres corrigés, utiliser la [procédure propre au CYD](docs/ecran.md#compiler-et-tester).

### J’ai deux cartes neuves

Suis le [guide de première installation et d’appairage](docs/appairage.md#première-installation-sur-deux-cartes-vierges). Il faut d’abord installer le chargeur et la table de partitions de la station ainsi que les deux applications. Le lanceur refuse une image inconnue. **Ne régénère pas les clés d’une paire existante.**

## Premier démarrage sans PC

1. **Essai sans traction.** Laisse les deux batteries et le moteur débranchés. La 3S vidéo reste déconnectée pendant tous les essais de commande ci-dessous. **Avant chaque mise sous tension du D1**, libère le STOP pour fermer le contact D5–G. Si le contact est ouvert au démarrage, le D1 se verrouille. Avec le fil OUT+ externe déconnecté, alimente le D1 par USB. Fixe le G29, garde la coupure du 24 V accessible et laisse la jante libre pendant sa calibration.
2. **Liaison.** Laisse la voiture immobile trois secondes et attends la liaison. La LED du D1 donne un éclat bref par seconde au repos. Vérifie `IMU OK` sur le CYD si tu souhaites le retour de force.
3. **Armement.** Sur Conduite, centre le volant et relâche les pédales. Pour demander le retour de force, maintiens **R3** seul une seconde, relâche et attends `FFB PRET`. Attends une seconde, maintiens **OPTIONS** une seconde puis relâche. Sans R3, OPTIONS arme la conduite seule.
4. **Contrôle.** Si le FFB est actif, braque doucement dans les deux sens. Le rappel doit être dirigé vers le centre. Carré doit le couper. À cette étape, le servo reste hors tension. Désarme avec SHARE ou PS. Si la jante entraîne la main ou si l’effet persiste, coupe le 24 V.
5. **Passage à la LiPo 2S.** Hors tension, retire l’USB du D1 et reconnecte le 5 V externe. Garde les fils du moteur déconnectés et isolés. Place le châssis sur un support. Branche la 2S, mets le D1 sous tension et attends le neutre de 1 500 µs avant d’allumer le XL-5 par appui bref. Vérifie le vert fixe au neutre. Moteur toujours débranché, arme de nouveau avec OPTIONS, teste la direction puis désarme.
6. **Essai moteur.** Coupe les alimentations et débranche la 2S avant de reconnecter le moteur. Vérifie que le STOP est fermé. Remets sous tension dans le même ordre, quatre roues libres. Arme, accélère doucement jusqu’au premier mouvement, relâche puis désarme. Évite les pleins gaz à vide.

> Le D1 peut rester alimenté quand le XL-5 est éteint. Après usage, désarme et **débranche la 2S et la 3S vidéo**. Le STOP sur D5 coupe les signaux PWM. Il ne coupe aucune des batteries ni le 24 V du G29.

## Commandes du G29

| Commande | Fonction |
|---|---|
| OPTIONS maintenu 1 s puis relâché | Armer depuis Conduite, au neutre. Chaque armement repart en marche avant. |
| R3 maintenu 1 s puis relâché avant OPTIONS | Demander le FFB pour la session. |
| Carré | Couper le retour de force en gardant la direction disponible. |
| SHARE ou PS | Désarmer. Un nouvel armement volontaire est nécessaire. |
| Palette gauche / droite | Sélectionner la marche arrière / avant en Sport, véhicule arrêté et pédales relâchées. |
| Accélérateur | Doser la demande dans le sens sélectionné. |
| Frein | Prioritaire sur l’accélérateur. En marche arrière, demande le neutre. |
| Gauche / droite, haut / bas | Changer de page, puis de ligne. |
| Croix ou clic de molette | Ouvrir un réglage et le valider. |
| Molette, + ou − | Modifier la valeur par crans de 5 points. |
| Rond / Triangle | Annuler la saisie / revenir à Conduite. |

**La LED du D1** émet un éclat bref chaque seconde au repos connecté. Elle reste fixe en marche avant et clignote rapidement en marche arrière. Cette LED indique le sens demandé. Le variateur ne renvoie pas le sens réel des roues.

## Direction, pédales et XL-5

Les butées relevées sur ce châssis sont **1 100 µs à gauche, 1 500 µs au centre et 1 900 µs à droite**. Le G29 atteint les extrémités de cette plage vers ±90°. La course de la pédale détermine une largeur d’impulsion, pas une vitesse mesurée.

| Consigne après normalisation | Repos | 20 % | 50 % | 100 % |
|---|---:|---:|---:|---:|
| Accélération AV | 1 500 µs | 1 600 µs | 1 750 µs | 2 000 µs |
| Frein AV autorisé | 1 500 µs | 1 400 µs | 1 250 µs | 1 000 µs |
| Accélération AR en Sport | 1 500 µs | 1 460 µs | 1 400 µs | 1 300 µs |

À vide, la LED du XL-5 s’est éteinte vers 1 550 µs et les roues ont commencé à tourner en avant vers 1 600 µs. Le retour au repos les a arrêtées. Ces observations sont propres au véhicule testé.

### Choisir le mode de propulsion

Le mode physique du XL-5 et le choix du lanceur doivent correspondre. **La LED verte fixe au neutre confirme la protection LiPo, pas le profil sélectionné.** Le D1 ne peut ni lire ni changer le profil du variateur.

| Profil XL-5 | Fonctionnement du kit |
|---|---|
| **1 · Sport** | AV, frein et AR. Pour changer de sens, attends l’arrêt réel des roues, relâche les pédales une seconde puis tire une seule palette. La course inverse est limitée à 40 %. Le premier appui peut encore freiner. |
| **2 · Race** | AV et frein proportionnel répétable. Les palettes sont ignorées et la marche arrière est désactivée sur le variateur. |

Pour choisir le profil **moteur débranché**, alimente le D1 et attends le neutre. Depuis le XL-5 éteint, maintiens EZ-Set pendant le vert, le rouge et l’extinction. Relâche au premier éclat rouge pour Sport ou au groupe de deux éclats pour Race. Un relâchement dès le rouge fixe lance la calibration. Avec la LiPo 2S, vérifie le retour au vert fixe avant l’essai. [Notice Traxxas XL-5 3018R](https://wetronic.nl/files/traxxas-xl-5-esc-manual-trx3018.pdf#page=3)

En Sport, deux freinages successifs peuvent faire reculer le XL-5. Le D1 autorise une seule séquence continue de freinage après trois impulsions AV d’au moins 1 600 µs, dans une fenêtre de cinq secondes. Sous 20 % de frein ou au relâchement, il revient au neutre. Un nouvel appui exige une nouvelle séquence AV suffisante. Ce mécanisme ne détecte pas un redémarrage du variateur. [Détails du freinage et des transitions](docs/technique.md#sélection-de-sens-et-freinage)

## Retour de force et profils CYD

Le G29 génère un ressort de rappel centré. La station combine l’angle, le mouvement du volant, l’accélération latérale, le lacet et les variations verticales de l’IMU. Les bosses modulent le rappel pendant le mouvement. Une secousse verticale seule à l’arrêt ne déclenche pas l’effet.

| Réglage de départ | P1 · Premier essai | P2 · Ressort seul | P3 · Libre |
|---|---:|---:|---:|
| Gain global | 5 % | 5 % | 5 % |
| Recentrage | 5 % | 100 % | 5 % |
| Amortissement | 5 % | 0 % | 5 % |
| Effort latéral | 5 % | 0 % | 5 % |
| Lacet | 5 % | 0 % | 5 % |
| Bosses | 5 % | 0 % | 5 % |

- **Rapides** se trouve une page à droite de Conduite. Le gain varie de 0 à 100 %. Une fois armé, chaque validation le déplace d’un seul cran de 5 points. À zéro, le FFB se coupe et exige une nouvelle session pour repartir.
- **FFB avancé** se trouve deux pages à droite, voiture désarmée. Règle un seul effet à la fois. Le gain multiplie les effets. Avec 5 % de gain et 5 % de recentrage, la contribution théorique du recentrage atteint 0,25 % hors centre après la montée en charge, avant arrondi. Au centre, la consigne est nulle.
- **Pour comparer au ressort testé à 59 %**, sélectionne P2 et monte progressivement à 55 puis 60 %. Les deux paliers ont une pente différente. L’IMU reste nécessaire, même sur P2.
- **Pour sauvegarder**, désarme, relâche SHARE ou PS et attends le retour de la liaison. Sur Rapides, vérifie que `Non sauvegarde` a disparu avant de couper la station. Le profil actif et les réglages sont conservés. L’armement et la demande de FFB restent manuels.

[Les quatre écrans du CYD](docs/ecran.md) · [Calcul du ressort et télémétrie](docs/technique.md#force-envoyée-au-volant)

## Diagnostic rapide

| Symptôme | Premier point à vérifier |
|---|---|
| XL-5 vert clignotant malgré les 6 V du BEC | Vérifie la masse et la continuité du petit fil blanc sur D7, puis la présence du neutre avant l’allumage. Un faux contact a déjà causé ce symptôme sur le Rustler. |
| LED rouge fixe au neutre avec une LiPo | Ne roule pas. Vérifie la détection basse tension avec la notice du XL-5. |
| Direction disponible mais aucun rappel | Vérifie le 24 V, `IMU OK`, le gain, puis la séquence R3 et OPTIONS. Le centre reste silencieux et la force cesse d’augmenter après 250 ms sans mouvement du volant. |
| Image CYD visible, menu immobile | Vérifie le retour TX27 vers RX18, les masses et la liaison du D1. |
| STOP libéré, commandes toujours bloquées | Le D1 conserve l’arrêt en mémoire jusqu’au redémarrage. Vérifie le contact fermé, coupe puis rétablis l’alimentation et réarme au neutre. |
| Perte de radio | La voiture abandonne la conduite après 120 ms sans commande valide. Le retour de la liaison n’arme pas la voiture. Vérifie son état réel avant de reprendre. |

Les journaux série à 115 200 bauds indiquent notamment `imu=CAL/OK/OFF` côté voiture et `ffb=OFF/READY/ON`, `gain`, `cmd_pct` et `nvs` côté station. Pour lire le D1 par USB, débranche les batteries et déconnecte le 5 V externe.

## Sources et développement

| Dossier | Contenu |
|---|---|
| [station/firmware/station-s3](station/firmware/station-s3/) | Hôte G29, radio, profil actif, réglages, retour de force |
| [station/firmware/dashboard-cyd](station/firmware/dashboard-cyd/) | Tableau de bord et tests de rendu |
| [station/components](station/components/) | Transport USB, modèle FFB, codecs et composants communs |
| [d1](d1/) | D1 mini Pro, lecture IMU, STOP et commandes PWM |
| [images](images/) | Images vérifiées de la distribution et [empreintes SHA-256](images/SHA256SUMS) |
| [tests](tests/) | Simulations et contrôle de cohérence |
| [hardware](hardware/README.md) | CAO, gabarits et pièces imprimables |

**Pour compiler ou contribuer**, suis le [guide de validation](docs/validation.md). La station et le CYD utilisent ESP-IDF 5.4.2. Le D1 utilise PlatformIO et Arduino ESP8266. Les [instructions de contribution](AGENTS.md) précisent les contrôles à effectuer avant publication.

[Brochage WEMOS](https://www.wemos.cc/en/latest/d1/d1_mini_pro.html) · [Capteur Adafruit](https://learn.adafruit.com/lsm6dsox-and-ism330dhc-6-dof-imu/pinouts) · [Convertisseur MP1584](https://www.monolithicpower.com/en/products/power-management/switching-converters-controllers/step-down-buck/converters/mp1584.html) · [Licence MIT](LICENSE)
