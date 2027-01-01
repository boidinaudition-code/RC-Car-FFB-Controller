# Rustler G29 autonome V8 avec réglages du FFB

Le G29 en USB natif pilote la station ESP32-S3 N16R8. Celle-ci communique avec le D1 mini Pro 16 Mo par ESP-NOW unicast chiffré. Après installation, aucun ordre, fichier ou maintien USB du PC n’est requis. Le D1 commande la direction sur D6 et le XL-5 sur D7 à environ 50 Hz. Le CYD est nécessaire pour modifier les réglages. La conduite reste autonome sans écran. Le retour de force est facultatif et démarre désactivé.

[Guide de démarrage](../README.md) · [Schéma de câblage](brochage.pdf) · [Appairage](appairage.md) · [Menus CYD](ecran.md)

Le logiciel ne mesure ni le régime, ni le profil du variateur, ni la tension des batteries. La 3S vidéo de la [B2 Mini](../hardware/vehicle/b2_mini/README.md) reste indépendante de la 2S de traction. La LED du D1 indique la sélection du logiciel. La LED du XL-5 indique son propre état.

## Du châssis au volant

Le D1 lit le LSM6DSOX à l’adresse 0x6A. Les entrées SDA et SCL sont D2/GPIO4 et D1/GPIO5. Les axes du capteur sont X vers l’avant, Y vers la gauche et Z vers le haut. Dans la [CAO de la B2 Mini](../hardware/vehicle/b2_mini/README.md#sens-du-montage), ces trois directions correspondent à −Y, +X et +Z. Les mesures d’accélération et de rotation sont stockées par paires dans la FIFO à 208 Hz. Les échelles sont ±16 g et ±2 000 °/s. Les lectures à 400 kHz se font en dehors des impulsions de direction et de traction. La vérification d’identité, des tags et du compteur FIFO permet de rejeter les lectures incohérentes.

Au démarrage, 416 échantillons stables à plat et désarmé fixent le biais du gyroscope et la verticale. Le filtre se stabilise sur 42 échantillons supplémentaires. Ce zéro est refait à chaque démarrage en RAM. Il ne remplace pas un étalonnage six faces. La verticale est suivie avec les vitesses de rotation et corrigée lentement près du repos. La gravité estimée est soustraite puis les six composantes sont filtrées à 12 Hz avant transmission.

La télémétrie ESP-NOW à 50 Hz utilise les bits de validité 0 et 5. Les accélérations sont exprimées en cm/s², les rotations en dixièmes de degré par seconde. L’âge fourni par le D1 est estimé à partir du rythme de lecture et du nombre de paires en attente. Il exclut le retard du filtre et le temps de transmission. À 15 ms ou plus les mesures perdent leur validité. En cas de capteur absent, de saturation, d’erreur I²C ou de rupture du flux, la conduite reste possible et le capteur reste indisponible jusqu’au redémarrage du D1.

La station convertit les mesures en m/s² et rad/s. Toutes les 10 ms, elle calcule le rappel au centre et l’amortissement d’après la position et le mouvement du volant. En virage, l’accélération latérale et le lacet modulent le rappel. Les variations verticales ajoutent du relief pendant le mouvement. Les composantes dynamiques apparaissent après 60 ms au-dessus de 0,65 m/s² dans le plan horizontal ou 0,22 rad/s en lacet. Un choc vertical seul au repos n’active pas ces composantes.

## Profils de départ et réglages par le G29

| Profil | Gain | Recentrage | Amortissement | Effort latéral | Lacet | Bosses |
|---|---:|---:|---:|---:|---:|---:|
| P1 | 5 % | 5 % | 5 % | 5 % | 5 % | 5 % |
| P2 | 5 % | 100 % | 0 % | 0 % | 0 % | 0 % |
| P3 | 5 % | 5 % | 5 % | 5 % | 5 % | 5 % |

P1 est sélectionné au premier lancement. La S3 lit les boutons du G29 et envoie les valeurs et la sélection au CYD par UART v5. La navigation exige un affichage acquitté depuis moins de 500 ms et une liaison avec le D1. La perte d’affichage annule la saisie en cours. Les pages sont Conduite, Rapides, FFB avancé et Télémétrie. La page Système du logiciel d’origine est hors parcours.

La page Rapides propose le gain et, une fois désarmé, le profil. FFB avancé propose les cinq effets et le gain. Seul le gain est éditable pendant une session armée, par pas de 5 points et un cran par confirmation. Le changement de profil s’effectue à force coupée. Les commandes validées prennent effet en RAM. La station écrit les trois profils et l’index actif au format de 20 octets dans la NVS, espace `rustler_ffb`, clé `profiles`. Elle attend 400 ms après la dernière modification et le désarmement des deux cartes avec liaison établie. Elle relit chaque sauvegarde. Une erreur laisse l’indication en attente et le diagnostic série `nvs=ERROR`. Le code ne reformate jamais la NVS.

## Force envoyée au volant

Le gain multiplie la somme des effets. Le G29 fournit lui-même la dépendance à l’angle. Les poids maximaux relatifs sont 1 pour le recentrage, 0,5 pour l’amortissement, 0,6 pour l’effort latéral, 0,3 pour le lacet et 0,15 pour les bosses. La contribution IMU totale est bornée à ±0,6 et le mélange à ±1. Un profil de recentrage pur reste comparable au banc. Un recentrage déjà à 100 % peut masquer les effets qui renforcent le rappel.

La commande interne va de 0 à 1 000 millièmes en valeur absolue. La plage disponible augmente avec le mouvement du volant à raison de 19,6 points de pourcentage par seconde au maximum, jusqu’au gain choisi. Le modèle limite aussi les hausses de consigne. Il annule une composante qui aiderait le braquage. Cette version ne transmet qu’un ressort symétrique haute résolution centré, type 0x0B. Aucun couple constant ni cible décalée. Au centre ou à gain nul, le logiciel demande l’arrêt de l’effet.

Pour une commande non nulle, CLIP vaut la partie entière de 255 fois la commande normalisée, avec un minimum de 1. La pente K vaut la partie entière de 15 × CLIP / 255. En P2 après montée du gain, 55 % donne CLIP 140 et K 8. Le réglage essayé au banc à 59 % correspond à 150 et 8. À 60 %, les valeurs passent à 153 et 9. La différence de pente peut être perceptible. Il s’agit d’une commande numérique, sans capteur de couple dans le volant ou le train avant.

Le format UART historique limite les champs de la jauge. La V8 transmet la consigne signée en pour cent arrondi dans `ffb_permille` lorsque le FFB est actif. Le champ `ffb_cap_permille` fixe l’échelle de la jauge à 100 si le FFB est disponible, à 0 sinon. Les noms historiques sont conservés dans le codec v5. Le gain et les cinq effets sont en pour cent. Dès le premier pas P1, le code 1/255 peut encore s’afficher 0.

## Commandes du retour de force

R3 seul, bit 10, maintenu 1 seconde puis relâché au repos, demande le FFB pour la session. OPTIONS reste l’armement du véhicule. Si R3 est ignoré ou si l’IMU manque, OPTIONS peut toujours armer sans FFB. La demande commence seulement après l’accord du D1 et de la station. Le volant doit bouger après l’armement. Après 250 ms sans variation suffisante, la consigne peut diminuer mais ne monte plus. Sur le CYD compatible, la station transmet la préférence, la consigne, l’accélération latérale, le lacet et l’âge local de la mesure. Les quatre vues ont été testées par rendu simulé.

Carré, bit 1, annule le FFB. Le logiciel le surveille aussi dans la tâche USB. Perte de mesure, télémétrie absente pendant 60 ms, changement de session, désarmement, commande de STOP ou perte USB annulent la préférence. La tâche USB demande l’arrêt de l’effet si sa consigne ou la position date de 40 ms. Une erreur de transfert peut bloquer la conduite. Un acquittement USB ne garantit pas l’arrêt mécanique. Le G29 peut conserver un effet si l’hôte se bloque. La coupure physique indépendante du 24 V reste le moyen de couper la puissance du volant.

## Simulation du retour de force

Les tests simulent les boutons du G29, le bus I²C, la mémoire NVS, les GPIO, l’USB et la radio. Le scénario de bout en bout démarre en P1 et observe CLIP 1. Il choisit P2 avec le G29, vérifie CLIP 140 à 55 %, monte à 60 % pendant l’armement, vérifie CLIP 153 et confirme la sauvegarde après désarmement. Le banc USB séparé contrôle les octets transmis, les passages au centre et les arrêts. Le balayage du modèle couvre chaque gain de 0 à 100 % par pas de 5.

Avec le profil de test distinct des valeurs de départ (50, 25, 10, 75, 60, 65 % dans l’ordre du tableau), à environ 40° de braquage gauche, la simulation passe de CLIP 31 à 44 en lacet seul et à 82 lors d’un essai séparé avec accélération latérale et lacet. Les essais incluent la bosse en virage, les pertes de liaison et le STOP. Les vérifications de migration utilisent des mémoires simulées. L’image du D1 finit 128 octets avant le secteur d’appairage. Les efforts, la latence réelle et le fonctionnement sur le véhicule restent à vérifier.

## Commandes de conduite

| Pédale normalisée | Repos | 20 % | 50 % | 100 % |
|---|---:|---:|---:|---:|
| Accélérateur en AV | 1 500 | 1 600 | 1 750 | 2 000 |
| Frein AV autorisé | 1 500 | 1 400 | 1 250 | 1 000 |
| Accélérateur en AR, Sport | 1 500 | 1 460 | 1 400 | 1 300 |

Valeurs en µs, après compensation du repos du pédalier. Le G29 natif 046D:C24F, bcd 6401, fournit l’accélérateur à l’octet 6 et le frein à l’octet 7. De 255 à 247 inclus, la pédale est au repos. De 247 à 0, la [station](../station/firmware/station-s3/main/steering.hpp) arrondit d’abord la position au millième puis au pour cent. Par exemple, l’octet 147 donne 405 ‰ puis 41 %, soit 1 705 µs en avant. Le CYD tronque les millièmes pour afficher les pédales. L’octet 198 donne ainsi 19 % à l’écran pour 20 % commandés, soit 1 600 µs en avant. Chaque point vaut 5 µs en AV et en freinage. En AR, on arrondit d’abord les 40 % de la demande au point le plus proche. Ce pourcentage porte sur la course du signal, sans mesure de la vitesse ou de la puissance. L’embrayage reste inactif.

Le G29 atteint ici les deux butées de direction vers ±90°. Les valeurs brutes 26 483, 33 007 et 39 899 correspondent à 1 100, 1 500 et 1 900 µs. La bande centrale est de ±400 unités brutes. Le D1 conserve ces butées à chaque démarrage.

Lors des essais sur le véhicule, le XL-5 revient au neutre à 1 500 µs, la LED s’éteint vers 1 550 µs et les roues libres commencent à tourner en AV vers 1 600 µs. Les nouvelles courses, les palettes et le freinage attendent un essai sur le véhicule. Ne déduis pas la course mécanique de la seule largeur d’impulsion.

## Sélection de sens et freinage

Le bit 5 du masque de boutons G29 correspond à la palette gauche et le bit 4 à la droite. Un appui sélectionne le sens jusqu’au prochain choix ou désarmement. La station exige 500 ms avec les deux pédales au repos et confirmation de la consigne au neutre. Un appui simultané ou trop tôt est ignoré jusqu’au relâchement. Le volant peut être braqué. Un changement est transmis sans couple jusqu’à l’acquittement d’une trame de transition par le D1. Le D1 exige également un neutre préalable de 300 ms. Ces temporisations ne mesurent pas l’arrêt des roues.

En **Sport**, le XL-5 interprète la première commande négative après l’avant comme un freinage et peut interpréter la suivante comme une marche arrière. Le D1 n’autorise donc le début d’un freinage qu’après trois impulsions AV consécutives d’au moins 1 600 µs et pendant 5 s après la dernière impulsion qualifiante. Un freinage commencé dans cette fenêtre peut se prolonger. La demande sous 20 % revient au neutre et termine un freinage en cours. Les appuis suivants sont neutralisés jusqu’à une nouvelle séquence AV suffisante. Ce sont des choix pour le banc. La zone neutre réelle du côté frein reste à relever. Le D1 ignore les pertes de contact sur le câble du variateur et les redémarrages du XL-5 seul. Ils peuvent désynchroniser les deux appareils. En AR, le frein demande le neutre. Aucun automatisme ne simule un second appui.

En **Race**, le frein reste linéaire et répétable. Le profil 2 du XL-5 désactive la marche arrière. Régler impérativement le même profil sur les deux cartes et sur le XL-5. Un XL-5 laissé en Sport avec le firmware configuré en Race peut reculer sur un deuxième freinage.

[Notice Traxxas XL-5, référence 3018R, pages 2 à 4](https://wetronic.nl/files/traxxas-xl-5-esc-manual-trx3018.pdf#page=3). Voir « XL-5 Operation » et « Profile Selection ». Le maintien jusqu’à extinction suivi du choix par éclats rouges est distinct de la calibration du neutre et des fins de course. La LiPo 2S exige la protection basse tension active, avec voyant vert fixe au neutre.

## Armement et perte de liaison

- Sur la page Conduite, après 500 ms au repos, volant proche du centre et session prête, un appui neuf sur OPTIONS (bit 9) maintenu 1 s puis relâché déclenche ARM. Le D1 confirme et reçoit une première commande RUN au neutre. Chaque armement repart en AV.
- SHARE (bit 8) ou PS (bit 24) demande STOP. Un défaut USB, des rapports HID périmés à 100 ms ou une perte de session annulent l’autorisation. L’envoi nominal est toutes les 20 ms. Le D1 abandonne la conduite en l’absence de commande valide pendant 120 ms. Le délai de télémétrie de la station est de 150 ms. Sans STOP physique, le D1 appairé revient à la direction centrée et à D7 au neutre. La reprise de liaison impose un nouvel armement.
- D5 ouvert interrompt D6 et bloque toute nouvelle impulsion sur D7. Le créneau D7 commencé se termine normalement pour éviter une impulsion raccourcie dans la plage inverse. Une ouverture de D5 ou une erreur du générateur d’impulsions impose de redémarrer le D1. La réaction du XL-5 à l’absence de signal reste à vérifier. La coupure électrique est distincte.
- Le champ de limite du CYD ne reflète pas la pleine course AV ni le sens engagé. Les diagnostics série facultatifs à 115 200 bauds indiquent la sélection sur la S3 et les durées sur le D1. Les durées retournées en télémétrie sont les consignes calculées.

## Contrat interne des deux cartes

Les trames gardent la structure v5. Le kit V8 associe les identifiants `RC8 S3` et `RC7 D1`. Le champ de version du D1 distingue Race (0x70000) et Sport (0x70001). Un désaccord avec la S3 empêche l’armement. Cette vérification exclut le XL-5, qui ne communique aucun profil.

- AV utilise le champ accelerator de 0 à 100. Le frein AV utilise brake par pas de dix, de 0 à 1 000. La valeur 1 impose le neutre après freinage si l’accélérateur reste enfoncé.
- AR utilise accelerator nul et brake égal à 2 + 10 × le pourcentage inverse limité à 40. La valeur 2 sélectionne l’AR au neutre et 3 maintient la coupure due au frein. Ces valeurs sont exclues en Race. Ce codage sépare le choix de sens et la largeur finalement envoyée sur D7.

## Installation et confidentialité

G29.cmd utilise Python 3.10 ou plus récent avec Tk, esptool 5.1.0 et pyserial 3.5. Le premier lancement peut nécessiter Internet. Les seules images distribuées sont celles du [kit courant](../images/). Les empreintes des programmes reconnus pour une mise à jour sont conservées dans [installation.py](../installation.py). Il vérifie les deux cartes avant écriture. Un firmware inconnu ou un secteur réservé occupé par des données étrangères entraîne un refus.

Les chemins et ports sont relus dans `%LOCALAPPDATA%\Rustler-G29\ports-v5.json`. Les anciens programmes reconnus et la table de partitions de la station sont sauvegardés dans `%LOCALAPPDATA%\Rustler-G29\Sauvegardes` avant remplacement. Les nouvelles sauvegardes de programmes excluent le secteur d’appairage. Pour le [passage depuis la V5.2](appairage.md#passage-du-banc-v52-au-kit-autonome), un résidu identifié dans une sauvegarde antérieure au mode autonome est copié séparément dans `Avant-V8-D1.bin` ou `Avant-V8-S3.bin`. Ces copies précèdent l’écriture de la paire. La table de partitions, le chargeur de démarrage de la S3 et sa NVS sont conservés. Une bascule Sport/Race seule réécrit uniquement les deux secteurs réservés.

Le fichier privé rc_pairing_local.hpp reste sur le PC. Les binaires fournis n’embarquent aucune clé personnelle. Les deux cartes stockent néanmoins les clés en clair dans leur flash pour pouvoir redémarrer seules. Le D1 utilise le secteur 0x48000. La station réserve les derniers 4 Kio de la partition d’application factory commençant à 0x10000. Un enregistrement de 64 octets contient la signature RC6PAIR1, les MAC station et voiture, le canal, les clés PMK et LMK, le mode à l’octet 53 (0 Race, 1 Sport), six octets nuls et le CRC32 sur les 60 premiers octets. Le CRC détecte les erreurs de copie. Il n’assure pas le secret. Les deux fichiers .bin seuls ne provisionnent pas les cartes.

## Compiler et vérifier

Les commandes de compilation, les tests hors ligne et les résultats des essais sur le Rustler figurent dans [le guide de validation](validation.md).

## Références techniques

- [Brochage du D1 mini Pro](https://www.wemos.cc/en/latest/d1/d1_mini_pro.html) et [module Adafruit](https://learn.adafruit.com/lsm6dsox-and-ism330dhc-6-dof-imu/pinouts).
- [Fiche technique ST DS12814](https://www.st.com/resource/en/datasheet/lsm6dsox.pdf) et [note d’application AN5272 sur la FIFO](https://www.st.com/resource/en/application_note/an5272-lsm6dsox-alwayson-3axis-accelerometer-and-3axis-gyroscope-stmicroelectronics.pdf).
- [Logitech Force Feedback Protocol v1.6, ressort haute résolution, §3.2.12](https://manuals.plus/m/f7fd33210f25909cf998d3dadb8942c7a689936fefb80a50d7fc41a62c5599ca.pdf#page=22).
