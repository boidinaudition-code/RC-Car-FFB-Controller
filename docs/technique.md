# Rustler V11 · Référence technique

[Accueil](../README.md) · [Brochage](brochage.pdf) · [Appairage](appairage.md) · [Guide du CYD](ecran.md) · [Essais](validation.md)

La **station ESP32-S3** lit le G29, gère les profils et calcule les effets. Le **D1 mini Pro** reçoit les commandes par ESP-NOW, génère les impulsions du servo et du XL-5 et renvoie les mesures du châssis. Le **CYD** confirme le rendu des vues. Une fois les cartes installées, la conduite fonctionne sans ordinateur.

## Cadences et liaisons

| Trajet ou fonction | Cadence nominale | Rôle |
|---|---:|---|
| LSM6DSOX → D1 | 208 Hz | Paires accéléromètre et gyroscope, bus I²C à 400 kHz |
| Boucle de la S3 | 5 ms | Rapports USB disponibles, radio, menus et calcul du ressort |
| S3 → D1 | 10 ms en conduite, 20 ms avant | Commandes de direction et de traction |
| D1 → S3 | 10 ms | Télémétrie et acquittement de commande |
| D1 → servo et XL-5 | Environ 20 ms par voie | Impulsions décalées, une seule sortie haute à la fois |
| S3 → CYD | 50 ms au minimum entre vues courantes | Vue complète, 32 octets de données utiles sur UART v6 |
| CYD → S3 | Environ 200 ms en fonctionnement | Numéro de vue rendu, compteur et état du rendu |

Ces périodes ne s’additionnent pas pour donner le délai ressenti. Les boucles sont asynchrones. Le [banc logiciel](validation.md) distingue la disponibilité d’un rapport USB, le début de l’impulsion et la première consigne FFB. La réaction mécanique exige une mesure sur matériel.

## Commandes de conduite

La [station](../station/firmware/station-s3/main/steering.hpp) attend le G29 natif `046D:C24F`, révision `0x6401`, interface 0, entrées `0x81` et sorties `0x01`. Le volant conserve sa plage USB native. La plage de conduite est de **270°**, soit ±135° autour du milieu. Le [calcul de la course](../station/components/usb_transport/include/wheel_range.hpp) utilise les mesures propres à ce G29 puis prolonge chaque demi-course linéairement.

| Position de jante | Valeur HID brute | Origine |
|---|---:|---|
| −135° | 23 221 | Limite calculée, D6 à 1 100 µs |
| −90° | 26 483 | Relevé à gauche |
| 0° | 33 007 | Centre de référence, D6 à 1 500 µs |
| +90° | 39 899 | Relevé à droite |
| +135° | 43 345 | Limite calculée, D6 à 1 900 µs |

La zone morte centrale vaut environ ±1,5°. La consigne radio va de +1 000 à gauche à −1 000 à droite. Au-delà des limites, la consigne D6 reste bornée. Les impulsions de **1 100 et 1 900 µs** correspondent aux butées relevées sur ce châssis.

### Pédales et sortie D7

| Pédale normalisée | Repos | 20 % | 50 % | 100 % |
|---|---:|---:|---:|---:|
| Accélérateur en AV | 1 500 µs | 1 600 µs | 1 750 µs | 2 000 µs |
| Frein en AV, si autorisé | 1 500 µs | 1 400 µs | 1 250 µs | 1 000 µs |
| Accélérateur en AR, Sport | 1 500 µs | 1 460 µs | 1 400 µs | 1 300 µs |

Les octets 6 et 7 du rapport G29, indexés à partir de zéro, donnent l’accélérateur et le frein. Les valeurs 247 à 255 correspondent au repos. La S3 arrondit la course restante au millième puis au pour cent. L’octet 147 donne ainsi 405 ‰, puis 41 % et 1 705 µs en avant. Un point vaut 5 µs en AV et en freinage. En AR, la S3 arrondit 40 % de la demande au point le plus proche. Cette échelle décrit la consigne électrique. Ni la vitesse ni la puissance ne sont mesurées.

Le frein est prioritaire. La S3 conserve le pic de freinage AV d’un lot USB assez longtemps pour couvrir une période du variateur. Si l’accélérateur reste enfoncé, le pilote doit le relâcher avant de reprendre les gaz. L’embrayage ne pilote aucune sortie.

## Sélection de sens et freinage

Le **mode logiciel** Sport ou Race des deux cartes doit correspondre au **profil du XL-5**. Les deux cartes comparent leur mode. Le XL-5 ne le communique pas. Les profils P1, P2 et P3 du volant règlent uniquement les effets FFB.

| Mode | Comportement du [D1](../d1/include/follow.hpp) |
|---|---|
| Sport · XL-5 profil 1 | La palette gauche sélectionne AR et la droite AV. En AR, une pression sur le frein impose le neutre. |
| Race · XL-5 profil 2 | Marche avant et freinages répétés. La marche arrière est indisponible. |

**Changement de sens.** La S3 exige les deux pédales libres et D7 au neutre pendant 500 ms. Le D1 exige de son côté au moins 300 ms au neutre. La S3 répète le choix sans accélérer et affiche une attente au bout de 75 ms. L’encart de 1,2 s démarre à la réception d’une télémétrie armée valide, D7 au neutre, avec acquittement d’une commande envoyée pour ce changement. Un refus exige un nouvel appui. L’acquittement décrit la sélection logicielle. Vérifie l’arrêt des roues avant de changer de sens.

**Freinage Sport.** Le D1 autorise un seul freinage continu après trois impulsions AV consécutives d’au moins 1 600 µs. Le freinage doit débuter dans les 5 s suivant la dernière impulsion qualifiante. En dessous de 20 % de frein, D7 revient au neutre et le freinage prend fin. Un nouvel appui reste sans effet tant qu’une nouvelle série AV ne l’autorise pas. Cette règle vise à éviter qu’un deuxième freinage déclenche une marche arrière. Un redémarrage indépendant du XL-5 ou un faux contact peut désynchroniser le variateur et le D1.

Lors des essais sur le véhicule, le neutre a été observé à 1 500 µs, l’extinction du voyant vers 1 550 µs et les premières rotations à vide vers 1 600 µs en AV. Ces relevés ne caractérisent pas la zone morte du frein ni la vitesse du véhicule.

### Sélection du profil du XL-5

Pour choisir le profil **moteur débranché**, alimente le D1 et attends le neutre. Depuis le XL-5 éteint, maintiens EZ-Set pendant le vert, le rouge et l’extinction. Relâche au premier éclat rouge pour Sport ou au groupe de deux éclats pour Race. Un relâchement dès le rouge fixe lance la calibration. Avec la LiPo 2S, vérifie le retour au vert fixe avant l’essai. [Notice Traxxas XL-5 3018R](https://wetronic.nl/files/traxxas-xl-5-esc-manual-trx3018.pdf#page=3)

La couleur du voyant au neutre renseigne sur la protection basse tension. Elle ne permet pas de distinguer Sport de Race. Le choix du mode dans [G29.cmd](appairage.md#utiliser-g29cmd) doit correspondre au profil physique.

## Armement et perte de liaison

- **Armement.** Sur Conduite, attends au moins 500 ms au neutre, volant proche du milieu. Maintiens **☰** pendant 1 s puis relâche. La S3 vérifie la confirmation de l’armement du D1 pour cette session et émet la première commande de conduite au neutre. Chaque armement repart en AV.
- **Désarmement.** PS demande l’arrêt et invalide la session. Une perte USB, un rapport G29 vieux de 100 ms ou une perte de session font aussi abandonner la conduite. Le D1 surveille la réception des commandes à 120 ms. La S3 surveille la télémétrie et la progression des acquittements à 150 ms. Un D1 appairé sans défaut local revient à 1 500 µs sur D6 et D7. Le retour de liaison impose un nouvel armement.
- **Arrêt physique D5.** L’ouverture du contact normalement fermé vers GND coupe D6 et bloque toute nouvelle impulsion D7. Le [générateur PWM](../d1/src/main.cpp) termine l’impulsion D7 déjà commencée pour éviter un créneau raccourci dans la plage inverse. Après ouverture de D5 ou défaut de minuterie, corrige la cause et redémarre le D1. La coupure des signaux ne coupe pas l’énergie du variateur, du servo ou du G29.

## Du châssis au volant

Le [pilote du LSM6DSOX](../d1/include/imu.hpp) utilise l’adresse `0x6A`, SDA sur D2/GPIO4 et SCL sur D1/GPIO5. Oriente **X vers l’avant, Y vers la gauche, Z vers le haut**. Dans la [CAO B2 Mini](../hardware/vehicle/b2_mini/README.md#sens-du-montage), ce repère correspond à −Y, +X et +Z.

1. **Calage à l’arrêt.** Désarmé et à plat, le D1 relève 416 paires stables pour estimer la verticale et le biais du gyroscope, puis attend 42 paires de stabilisation. La trace passe de `CAL` à `OK` avec `n=458`. Le zéro reste en mémoire vive.
2. **Traitement.** Le D1 lit la FIFO entre les impulsions, suit la verticale et soustrait la gravité. Un filtre Butterworth d’ordre 4 à 24 Hz traite les six composantes. Le roulis est calculé séparément à partir de la verticale estimée. Un roulis vers la droite est positif.
3. **Transmission.** Les accélérations sont en cm/s², les rotations en dixièmes de degré par seconde et le roulis en dixièmes de degré. Le D1 n’annonce la mesure valide que si son âge estimé reste inférieur à 15 ms. Cet âge exclut le retard du filtre et la traversée radio.
4. **Récupération.** Une rupture du flux invalide les mesures. Le pilote attend une seconde avant de réessayer et ne réinitialise le capteur qu’une fois désarmé. Laisse la voiture immobile pendant le nouveau calage. Le retour de l’IMU ne réactive pas les effets à lui seul.

## Force envoyée au volant

Le G29 reçoit un ressort natif dont la station règle la cible, la pente et l’intensité maximale. La consigne signée du CYD est positive vers la gauche. Elle décrit la demande de la station avant le dernier contrôle de la tâche USB. Aucun capteur ne mesure le couple appliqué.

| Situation | Comportement |
|---|---|
| [Démarrage](../station/firmware/station-s3/main/auto_center.hpp) | La station attend la fin du balayage USB et une position stable. Le ressort de centrage peut agir sur la course native, hors plage de conduite. Une entrée du pilote peut interrompre cette phase. |
| [Veille](../station/firmware/station-s3/main/idle_center.hpp) | Après centrage réussi, un rappel peut maintenir la jante au milieu avant l’armement. Il fonctionne sans effet IMU ni butées. PS l’interrompt. SHARE reste une commande secondaire de désarmement qui peut relancer cette veille après 650 ms de neutre stable. |
| [Conduite](../station/firmware/station-s3/main/feedback.hpp) | R3 maintenu 1 s puis relâché prépare le FFB pour cette session. Il faut une IMU valide, un gain non nul et l’accord des deux cartes. Une fois armé, bouge légèrement la jante au-delà de sa zone morte pour engager les effets IMU. |
| [Butées virtuelles](../station/components/usb_transport/include/wheel_range.hpp) | Avec FFB actif, le ressort se renforce après 127° de chaque côté et atteint sa limite numérique à 135°. Au retour, il se libère progressivement jusqu’à 124°. Cet effet est indépendant du gain des profils et ne bloque pas mécaniquement le volant. |

Le [modèle](../station/components/ffb_model/model.cpp) additionne recentrage, amortissement et effets du châssis. Le réglage **Latéral + roulis** commande aussi l’effort opposé à l’inclinaison. Un roulis à droite sollicite ainsi le volant vers la gauche. Le lacet et l’effort latéral utilisent un seuil de mouvement. Le roulis et les bosses disposent de voies indépendantes de ce seuil. Le mélange IMU est multiplié par cinq avant saturation, sans multiplier le rappel de base.

En [grand braquage](../station/firmware/station-s3/main/proto_ffb.hpp), une poussée vers l’extérieur s’appuie sur une position de référence bornée. La cible d’une même poussée ne se recale pas sur chaque déplacement de la jante. La contribution dynamique s’atténue entre 4,7 et 5 s sans mouvement détecté du volant. Une jante immobile peut donc afficher **FFB ON** avec une consigne nulle.

En conduite avec effets actifs, un silence radio de 60 à moins de 100 ms peut suspendre la force à zéro si la dernière mesure était valide. Il faut ensuite bouger la jante pour retrouver l’effet. À 100 ms de silence, ou dès qu’une mesure est invalide, la préférence FFB est annulée. La tâche USB surveille séparément la fraîcheur de sa consigne et du rapport HID à 40 ms. **Carré** coupe les effets de conduite. Après une coupure, désarme et refais R3 puis ☰.

## Profils de départ et réglages par le G29

| Profil initial | Gain | Recentrage | Amortissement | Latéral + roulis | Lacet | Bosses |
|---|---:|---:|---:|---:|---:|---:|
| P1 | 5 % | 5 % | 5 % | 5 % | 5 % | 5 % |
| P2 | 5 % | 100 % | 0 % | 0 % | 0 % | 0 % |
| P3 | 5 % | 5 % | 5 % | 5 % | 5 % | 5 % |

Au premier lancement sans valeurs enregistrées, P1 est actif. Les trois profils utilisent le même modèle. [L3](ecran.md#navigation) change de profil avec les pédales relâchées. Armé, le passage dure 500 ms, par pas de 5 points. Un deuxième appui repart des valeurs intermédiaires. Le gain affiché correspond à la cible.

La S3 applique les réglages validés en mémoire vive. Après au moins 400 ms sans modification, les deux cartes désarmées et les effets arrêtés, elle [enregistre et relit](../station/firmware/station-s3/main/tuning_store.hpp) un bloc de 20 octets dans la NVS, espace `rustler_ffb`, clé `profiles`. Le bloc contient la version du format, le profil actif et les 18 valeurs. Une erreur laisse la modification en attente. L’armement et la demande de FFB ne sont jamais restaurés à la mise sous tension.

## Contrat interne des deux cartes

L’[ESP-NOW](../station/components/radio/session.cpp) chiffré unicast et l’[UART de l’écran](../station/components/wire/codec.cpp) utilisent chacun leur propre version de trame, toutes deux à 6. Le D1 annonce `0x90000` en Race ou `0x90001` en Sport. La version d’application S3 est `11.0.0-g29`, celle du CYD `1.8.0-cyd180`. Les préfixes série `RC7 D1`, `RC8 S3` et `V10.1` ont été conservés pour les outils de diagnostic.

| Commande radio | Encodage |
|---|---|
| Traction AV | `accelerator` de 0 à 100 et `brake` à 0 |
| Frein AV | `accelerator` à 0 et `brake` de 0 à 1 000 par pas de 10. La valeur réservée 1 impose le neutre après freinage. |
| Traction AR en Sport | `accelerator` à 0 et `brake = 2 + 10 × pourcentage inverse` limité à 402. La valeur 2 sélectionne AR au neutre et 3 maintient la coupure due au frein. |

## Installation et confidentialité

L’[appairage local](appairage.md) occupe le secteur `0x48000` du D1 et les derniers 4 Kio de la partition `factory` de la S3 qui démarre à `0x10000`. L’enregistrement `RC6PAIR1` de 64 octets contient les identifiants des deux cartes, le canal, les clés, le mode et un CRC32. Les images génériques ne contiennent aucune clé personnelle. Les cartes conservent leurs données d’appairage en clair pour redémarrer seules. Garde le fichier local, les sauvegardes et les journaux privés hors du dépôt.

[Compiler et vérifier les cibles](validation.md) · [Installer sur le banc](../README.md#installation)

## Références techniques

- [Brochage du D1 mini Pro](https://www.wemos.cc/en/latest/d1/d1_mini_pro.html) et [module Adafruit](https://learn.adafruit.com/lsm6dsox-and-ism330dhc-6-dof-imu/pinouts).
- [Fiche technique ST DS12814](https://www.st.com/resource/en/datasheet/lsm6dsox.pdf) et [note d’application AN5272 sur la FIFO](https://www.st.com/resource/en/application_note/an5272-lsm6dsox-alwayson-3axis-accelerometer-and-3axis-gyroscope-stmicroelectronics.pdf).
- [Logitech Force Feedback Protocol v1.6, ressort haute résolution, §3.2.12](https://manuals.plus/m/f7fd33210f25909cf998d3dadb8942c7a689936fefb80a50d7fc41a62c5599ca.pdf#page=22).
