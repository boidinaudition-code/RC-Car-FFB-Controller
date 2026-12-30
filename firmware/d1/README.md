# Voiture RC • D1 Mini Pro (ESP8266EX) — essais sur table

## Profils du D1 côté voiture

Le D1 mini Pro est la cible de travail pour la [direction du Rustler](../../docs/direction-d1.md). Consultez les [captures du banc](../../docs/evidence/DEV-18-D1-2026-12-30.md) avant de choisir un profil. Chaque fichier de configuration désigne une image différente.

| Configuration | Environnement et usage |
|---|---|
| `platformio.ini` | `banc` et `radio`, acquisition IMU et échanges sans commande de mouvement |
| `platformio.uartdiag.ini` | [`uart_diag_v3_d1`](uartdiag/README.md), diagnostic passif de GPIO3 |
| `platformio.pwm.ini` | [`pwm_scope_d6`, `pwm_scope_d7`, `pwm_loop_d6`](pwm/README.md), impulsions de mesure à vide |
| `platformio.stop.ini` | [`pwm_stop_d6`](stop/README.md), arrêt pendant les impulsions de banc |
| `platformio.capture.ini` | [`servo_capture`](capture/README.md), D6 en entrée, mesure du récepteur |
| `platformio.servo.ini` | [`servo_bench`](servo/README.md), diagnostic local, sortie inhibée |
| `platformio.pilot.ini` | [`pilot_preview`](pilot/README.md), diagnostic du contact, logique de direction testée sur hôte |

**Avant tout changement d’image, retirez hors tension la résistance D6–D7 et toute connexion de signal.** Les profils Scope utilisent deux sorties. Le lien de mesure à 1 kΩ est propre aux essais LOOP et STOP. Aucune image de ce tableau ne permet de conduire le véhicule.

## Banc IMU et radio historique du fichier platformio.ini

**Deux profils de banc, même sortie série : RAW à 50 Hz et statut à 1 Hz.** `banc` (par défaut) fonctionne sans station, sans ESP-NOW. `radio` ajoute la liaison ESP-NOW, sans changer le protocole ni qualifier les mesures IMU. Les deux profils interdisent la conduite : aucun générateur d’impulsions direction ou traction, aucun pilotage de buffer, aucun armement. Ne pas brancher le servo, l’ESC, le BEC ou la batterie.

**Validation logicielle uniquement.** Aucun binaire appairé n’est fourni. Le premier secteur à préserver commence à `0x49000` : ne pas se fier au pourcentage de flash annoncé par PlatformIO. Une compilation réussie n’autorise ni programmation ni essai matériel.

## Premier essai du profil `banc` (hors périmètre logiciel, accord séparé)

1. Brancher uniquement le D1 Mini Pro nu par un câble USB de données. Identifier le nouveau port, la famille **ESP8266** et la capacité physique de la flash. Le profil cible **16 Mo**, DIO à 40 MHz ; interrompre en cas d’écart. Ni le port de la station ni celui de l’ancien S3 ne sont des ports présumés du D1.
2. Avant toute écriture, confirmer que le contenu précédent peut être remplacé ou le sauvegarder localement, contrôler le fichier et obtenir l’accord du propriétaire. Cette image combinée ESP8266 commence à `0x00000000` ; ne pas la fractionner, ne pas utiliser le plan de flash de l’ESP32-S3. Pas d’effacement global. En cas d’échec de vérification, arrêter.
3. Après programmation autorisée, observer la console à **115200 bauds, 8N1**. Sur carte nue, après le démarrage, rechercher `D1 BANC`, `PWM=OFF`, `NC=STOP` et `RF=OFF`. L’absence de l’IMU est normale. Ce sont des indications attendues, pas une capture sur matériel.
4. Débrancher l’USB avant de câbler le capteur et le contact. Rebrancher en USB seul. Contrôler que le compteur d’ouvertures progresse et que `NC=STOP` revient à chaque ouverture. L’état `NC=CLOSED` ne signifie jamais « véhicule armé ».

### Brochage spécifique au D1 Mini Pro

| D1 Mini Pro | GPIO | À raccorder, hors tension, uniquement pour le second essai |
|---|---:|---|
| 3V3 et GND | — | Alimentation 3,3 V et masse du module LSM6DSOX compatible 3,3 V |
| D2 | 4 | SDA du LSM6DSOX |
| D1 | 5 | SCL du LSM6DSOX |
| D5 | 14 | Contact sec normalement fermé entre D5 et GND ; fil coupé ou ouvert = STOP |
| D6 et D7 | 12 et 13 | Entrées réservées. **Laisser débranchées.** |

**Ne pas réutiliser le faisceau S3 tel quel : les GPIO 4/5 du D1 transportent l’I²C, pas des signaux de direction/ESC.** Aucun 5 V sur les GPIO ni sur les résistances de rappel I²C. Configurer le module en I²C (CS haut si nécessaire, adresse 0x6A ou 0x6B). Aucun pont permanent sur l’arrêt. Ne pas utiliser les GPIO 6 à 11 de la flash ni charger les broches de démarrage 0/2/15.

### Diagnostic

- L’IMU est identifiée par WHO_AM_I `0x6C`, contrôlée et configurée à 208 Hz, ±16 g et ±2 000 °/s. Les lignes `RAW` présentent `seq`, l’âge, puis les axes bruts de l’accéléromètre et du gyroscope. Bouger le capteur à la main pour vérifier leur évolution. Ce n’est ni une vitesse ni une mesure d’adhérence. Un échantillon de 50 ms ou plus ou saturé n’est pas publié comme frais. Les lignes de statut sont espacées et non destinées à mesurer les délais de sécurité.
- Sur les deux profils, à 115200 bauds 8N1, la sortie vise **50 lignes RAW/s** (20 ms minimum entre créneaux), pas les 208 Hz internes. Format inchangé, terminé par CRLF : `RAW seq=<n> age=<ms>ms A=<ax>,<ay>,<az> G=<gx>,<gy>,<gz>`. `seq` compte les acquisitions acceptées, pas les lignes : les sauts sont normaux. Pas de nouvelle séquence fraîche, pas de RAW.
- `D1 BANC` vise **1 Hz**, même sans IMU. Premier statut à partir de 1 000 ms ; intervalle minimum de 1 000 ms entre débuts de statut, par différence non signée de `millis()` (débordement compris). Les créneaux de 20 ms avancent même sans échantillon. Un nouveau statut ne démarre que de 0 à 8 ms après le début du créneau : il reste au moins 12 ms pour vider la FIFO avant le RAW suivant.
- **FIFO série :** le cœur ESP8266 annonce 128 octets à vide mais attend dès 127 occupés. Avant chaque écriture de `n` octets, il faut `Serial.availableForWrite() > n`. Le RAW part en une écriture, jamais en file. Un statut seul part aussi en une écriture.
- **Collision longue :** le RAW passe avant tout nouveau statut. Si la paire dépasse 127 octets, seul le statut peut être fractionné. Un RAW maximal de 75 octets laisse au moins 52 octets dans une FIFO initialement vide. En `radio`, le statut le plus large est borné à **93 octets** (CRLF inclus, `CLOSED`, compteur sur 10 chiffres, IMU sur 6 caractères, `RF=FAULT`, état sur 3 chiffres et masque sur 8 chiffres hexadécimaux). Le suffixe de **41 octets** au plus passe avant toute autre ligne : il tient avec le RAW suivant dans 116 octets. En `banc`, le budget inchangé est de 92 octets, dont un de réserve, avec 40 octets de suffixe (115 au total). Pas d’entrelacement sur le fil.
- **Blocage réel :** le statut commencé conserve son contenu initial jusqu’au LF, même si le contact ou le capteur change. Les créneaux RAW impossibles à servir sont abandonnés sans rattrapage. Si le suffixe a été bloqué plus de 20 ms, la période de statut repart à sa fin. Le rapporteur ne fait aucune attente active et n’alloue aucune mémoire dynamique.
- Contact D5 : détection d’ouverture par front et lecture du niveau. Fermeture prise en compte après 30 ms stables. Ne pas confondre cette entrée logicielle avec une coupure indépendante de la puissance.
- Une trame perdue, un STOP, une panne capteur ou une reconnexion ne peuvent pas lancer la traction. Aucune calibration voiture n’est importée ou écrite. Les mesures série ne sont pas déclarées valides pour le retour de force, même en cas de réception radio.

## Sources et compilation sans matériel

Port autonome tiré de `RC-Car-FFB-Controller` à `d31929bd77ff7c816baf6f651c691ae7fb787c5d`. Le codec, la session, les contrats et la logique de sécurité du projet sont repris de la référence ; les adaptateurs D1 sont dans `include/d1_*.hpp` et `src/main.cpp`. Aucun changement requis dans le dépôt S3 pour le profil banc.

Outils de construction utilisés : PlatformIO Core 6.1.18 dans un environnement séparé, `espressif8266@4.2.1`, Arduino ESP8266 3.1.2, C++17, carte `d1_mini_pro`, CPU 80 MHz. Ne pas installer ces outils dans l’environnement ESP-IDF de la station. Depuis la racine extraite, avec Python 3, PlatformIO et g++ hôte avec UBSan :

```sh
timeout 115 python tests/run.py
timeout 150 python tests/run.py --sanitize
timeout 180 pio run -e banc -j 2
python tools/controle_image.py .pio/build/banc/firmware.bin
sha256sum .pio/build/banc/firmware.bin
```

Aucune de ces commandes ne programme une carte. Les commandes ci-dessus supposent un environnement Linux avec `pio` dans le `PATH` et, si nécessaire, `PLATFORMIO_CORE_DIR` configuré.

### Profil `radio` — sources uniquement, pas de clés dans l’archive

Pour reproduire la compilation sans matériel, travailler dans une **copie jetable privée** (`umask 077`). Y créer `private/` avec `tools/rc_pair.py` du dépôt de référence en mode explicite : deux adresses factices unicast locales distinctes, canal 1–11, paire synthétique éphémère. Ne pas utiliser les options de port, l’appairage existant ni de véritables identités. Exécuter `timeout 180 pio run -e radio -j 2`, puis `python tools/controle_image.py .pio/build/radio/firmware.bin`. Détruire la copie entière, y compris `.pio/` (ELF et objets compris) et `private/`.

`private/rc_pairing_local.hpp` doit être un fichier ordinaire : initialiseur C++ seul, sans point-virgule, dans l’ordre MAC STA station (6 octets), MAC STA D1 (6), canal fixe 1–11, PMK (16), LMK (16), confirmation de banc isolé. MAC unicast distinctes ; clés aléatoires non nulles et différentes. Aucun secret en ligne de commande ou dans les journaux. Sans fichier local, la compilation radio échoue volontairement et retire un éventuel ancien `firmware.bin` radio.

Le profil demande au SDK NONOS un pair ESP-NOW unicast chiffré, contrôle son identité, son canal et sa configuration, sans repli en clair. Le callback ESP8266 ne fournit pas toutes les métadonnées de protection et de destination ; cette configuration n’est pas une preuve de chiffrement des échanges réels. Contrôler l’interopérabilité bidirectionnelle au banc avant toute autre étape. Le protocole du projet gère session, acquittements, refus des doublons et expiration des commandes dès 120 ms. Cette borne logicielle n’est pas une latence radio mesurée. Un défaut de transport verrouillé nécessite de corriger la cause et de redémarrer. Même ce profil ne pilote aucun actionneur.

`RF=WAIT` : pas de session ; `SYNC` : session établie, commande ou progression des acquittements non qualifiée ; `ACK` : commandes et acquittements frais ; `FAULT` : transport indisponible ou défaut verrouillé. `RF=OFF` désigne le profil hors ligne. **`ACK` ne vaut pas armement** : `state=3` (`Failsafe`) et les défauts de configuration, d’IMU et de PWM restent visibles. Les axes RAW de diagnostic ne deviennent pas des mesures radio valides.

### Limite d’image

`tools/garde_image.py` contrôle les deux profils après `elf2bin` avec le même vérificateur que la commande manuelle. L’image combinée contient eboot à `0` et l’application à `0x1000`, DIO 16 Mo / 40 MHz. Arrondie au secteur de 4 096 octets, sa fin exclusive doit être **≤ `0x49000` (299 008 octets)**. Les secteurs suivants ne sont pas vides. Si le contrôle échoue, la construction échoue et retire le `.bin` refusé ; la commande de contrôle seule reste en lecture seule. Pas de découpe, de compression ou de changement du plan de flash.

Seul `radio` sélectionne `PIO_FRAMEWORK_ARDUINO_LWIP2_LOW_MEMORY_LOW_FLASH` (`lwip2-536`, sans les fonctions IP étendues telles que routage et fragmentation). ESP-NOW n’utilise pas ces fonctions. Les options `-Os`, l’édition de liens, le watchdog et les contrôles du pair restent ceux du cœur et du port d’origine.

## Contrôles effectués hors matériel

Sept suites C++ natives sous Linux avec et sans UBSan, plus trois contrôles Python de l’image. La vraie `loop()` est compilée dans les deux profils. Les doublures Arduino et NONOS de `tests/host/` et l’en-tête éphémère des tests ne sont pas inclus dans les builds Xtensa. Le test série mesure quatre secondes après 500 ms de stabilisation, avec 128 places annoncées, 127 utilisables et une vidange prudente de 11 octets/ms. Résultats en **RAW / statuts**, identiques en `OFF` et `WAIT` :

| Pas de `loop()` | IMU, lignes courtes | Sans IMU | IMU, lignes longues (paire > 127 octets) |
|---:|---:|---:|---:|
| 1 ms | 200 / 4 | 0 / 4 | 200 / 4 |
| 11 ms | 182 / 4 | 0 / 4 | 182 / 4 |
| 20 ms | 200 / 4 | 0 / 4 | 200 / 4 |

Au pas de 11 ms, deux tours (22 ms) sont nécessaires pour respecter les 20 ms minimum entre RAW. Le cas à 20 ms avec deux collisions successives (six axes à −32112 uniquement à 1 000 et 1 020 ms, zéro sinon, `edges=0`) donne aussi **200 / 4**. Le simulateur reconstitue les lignes depuis les octets écrits et vérifie leur contenu, leur ordre et la place disponible à chaque écriture. Les tests couvrent aussi un déphasage de 1 ms, les seuils `n` refusé / `n+1` accepté, les paires de 127 et 128 octets, le suffixe radio de 41 octets accepté et 42 refusé en `FAULT`, le débordement de `millis()` pendant un statut, un front STOP sous congestion prolongée, la reprise sans rafale, les doublons et la perte d’IMU.

- Avec session station simulée et commandes neutres toutes les 20 ms, la vraie boucle `radio` passe de **4 / 4 à 200 / 4** sur quatre secondes. En `ACK` sans IMU : **0 / 4**. Les tests suivent les callbacks RX/TX, l’expiration à 120 ms malgré un doublon, l’ouverture D5 pendant un statut fractionné, le verrouillage après perte du pair chiffré et la conservation des défauts en `Failsafe`.
- Compilation Xtensa `banc` : **297 296 octets**, marge brute **1 712** ; RAM statique estimée **38 772 / 81 920 octets**. SHA-256 inchangé : `8f84164e007a9c67899d9f6a1d9223660e3e87a41fa88486ad848bf93bebc64c`.
- Compilation Xtensa `radio` sur paire synthétique : **296 784 octets**, marge brute **2 224** ; RAM statique estimée **40 164 / 81 920 octets**. Sans l’option lwIP allégée, les mêmes sources produisent **306 944 octets** : fin `0x4b000`, rejet et suppression du `.bin` vérifiés. Aucune marge en secteurs entiers dans les deux profils ; recontrôler chaque construction.
- Vérification hors ligne du format Arduino 3.1.2 : longueur, CRC32 global, segments et sommes XOR d’eboot et de l’application. `elf2bin.py` insère la taille et la CRC à `0x1010` et `0x1014` **après** les sommes de segments. Un contrôle générique de la seule application extraite à `0x1000` peut donc indiquer une somme invalide. L’outil fourni reproduit l’ordre de fabrication en mémoire, sans modifier le fichier. Cela ne remplace ni une signature ni le contrôle après écriture.

**Hors périmètre validé :** démarrage physique, délais réels sous activité radio, essais électriques, qualification G29/FFB et conduite. Avant tout roulage, il reste notamment à réaliser le pilote d’impulsions adapté au monocœur, l’inhibition matérielle des sorties, la calibration et les mesures à l’oscilloscope au démarrage, sur perte de lien et sur défaut. Ne pas déduire une autorisation de traction de ces tests.
