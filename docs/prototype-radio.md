# Appairer et programmer les deux S3 et le CYD

La station et la voiture communiquent directement par ESP-NOW unicast chiffré. Le CYD reste raccordé à la station par UART 3,3 V. Le PC sert à l’installation et aux observations de banc. Chaque S3 conserve dans son image une seule paire d’identités et de clés.

## Première installation sous Windows

Ouvrir **PowerShell ESP-IDF v5.4.2**, à la racine du dépôt. Fermer Miniterm, les interfaces de banc et les moniteurs série. Identifier les trois ports en branchant les cartes une par une sur leur port de programmation. Utiliser le pont UART de la station pour laisser le port USB hôte au G29.

```powershell
python -m serial.tools.list_ports -v
$carPort = Read-Host "Port COM de la voiture"
$localRC = Join-Path $HOME "RC-local"
```

Le script suppose station **COM6** et CYD **COM5**. Les options `--station-port` et `--cyd-port` les remplacent si nécessaire. Pour le premier appairage, vérifier physiquement l’attribution des rôles des deux S3 identiques. Une inversion initiale mettrait le firmware voiture sur la station et réciproquement.

**Avant toute lecture série ou programmation**, débrancher le moteur de traction, le servo et le 24 V du G29. Vérifier l’alimentation logique et l’absence de retour de courant USB selon le [câblage](wiring.md). L’option `--bench-isolated` est une attestation locale de ces conditions. La lecture par esptool redémarre la carte et peut ainsi relancer son ancien firmware.

Pour la première liaison au banc, vérifier [le raccordement et l’orientation du LSM6DSOX](prototype-imu.md). L’exemple convient à un capteur à l’adresse `0x6a` dont les axes bruts +X, +Y et +Z pointent respectivement vers l’avant du châssis, sa gauche et le haut. Adapter `--axes` et `--address` à la réalité du montage. L’autre adresse acceptée est `0x6b`. Une orientation comportant un signe moins se saisit également avec le signe égal, par exemple `--axes=-X-Y+Z`.

Choisir un identifiant unique pour ce montage, ici `rustler-01`. Utiliser 1 à 64 caractères ASCII parmi lettres, chiffres, point, tiret, deux-points et soulignement.

```powershell
python tools/rc_prototype.py --car-port $carPort --bench-isolated --setup-imu rustler-01 --axes=+X+Y+Z --address 0x6a --build --flash
```

L’assistant lit les deux adresses par le port série. Si la paire existe déjà, il vérifie les adresses. Sinon, il crée les clés. Il crée ensuite le manifeste du montage et l’en-tête du profil voiture **avec les sorties PWM inhibées**. La S3 voiture est identifiée par sa MAC. Les identifiants du servo, du variateur, de l’IMU, du montage et de sa qualification dérivent de `rustler-01`. Ils identifient le matériel déclaré. Tout remplacement ou changement de montage impose un nouvel identifiant, un nouveau profil et une nouvelle calibration. Préserver les anciens fichiers dans leur dossier privé et utiliser un nouveau dossier via `--out` pour une installation distincte.

L’assistant compile les trois projets avant de flasher le CYD, puis la station et enfin la voiture. Chaque flash est précédé d’une nouvelle lecture du port. Une erreur interrompt la suite. Les cartes déjà programmées conservent leur nouvelle image. Le script ne demande aucun effacement global et n’envoie aucune commande de mouvement. Vérifier `PWM profile=disabled` à la console voiture. Effectuer ensuite [la calibration sur le CYD](prototype-imu.md).

**Si le profil existe déjà**, notamment après un échec de compilation ou de flash, le raccourci de première installation refuse d’écraser les fichiers. Pour reprendre à matériel inchangé, enlever ensemble `--setup-imu`, `--axes` et `--address`.

```powershell
python tools/rc_prototype.py --car-port $carPort --bench-isolated --build --flash
```

Le manifeste `rc_car_manifest.json` et l’en-tête `rc_car_local.hpp` doivent correspondre. Si un seul fichier subsiste, si les deux divergent ou si la MAC voiture du raccourci est différente, l’assistant refuse le flash. Restaurer les deux fichiers cohérents d’une sauvegarde du même montage ou recréer l’installation dans un dossier vide. Pour gérer les six identifiants indépendamment, voir [le mode détaillé de configuration voiture](prototype-car.md).

## Ajouter les mesures PWM au même montage

Suivre d’abord les [contrôles électriques et les mesures de banc](prototype-car.md). Une fois les mesures validées et le banc à nouveau isolé, reprendre les variables PowerShell de cette procédure. L’option `--reuse-manifest` relit et vérifie l’identité d’origine. La commande ci-dessous conserve ainsi l’empreinte associée à la calibration IMU. Contrôler que l’empreinte imprimée correspond à celle du premier profil. Le plafond initial de 0 % impose le neutre de traction et laisse la direction disponible après armement.

```powershell
python tools/rc_car_config.py --dir $localRC --reuse-manifest --servo-us $left $centre $right --esc-us $neutral $forward --cap-pct 0 --revision $rev --qualify-pwm-50hz
if ($LASTEXITCODE -ne 0) { throw "Profil PWM refuse" }
python tools/rc_prototype.py --only car --car-port $carPort --bench-isolated --build --flash
```

L’appel de `rc_car_config.py` avec `--reuse-manifest` seul retire les paramètres PWM du prochain firmware. Pour simplement consulter l’empreinte sans modifier le profil, utiliser `(Get-FileHash (Join-Path $localRC "rc_car_manifest.json") -Algorithm SHA256).Hash`.

## Recompiler et mettre à jour une carte

| Opération | Commande depuis la racine |
|---|---|
| Compiler à partir de la paire existante, cartes débranchées | `python tools/rc_prototype.py --build` |
| Après modification des paramètres voiture | `python tools/rc_prototype.py --only car --car-port $carPort --bench-isolated --build --flash` |
| Mettre à jour uniquement l’écran | `python tools/rc_prototype.py --only cyd --bench-isolated --build --flash` |
| Revenir à la station sans qualifications actives | `python tools/rc_prototype.py --only station --bench-isolated --build --flash` |
| Vérifier les compilations sans clés ni matériel | `python tools/rc_prototype.py --unpaired --build` |

La station permet d’observer les boutons avant qualification et de passer par l’assistant IMU. Vérifier l’étalonnage de la direction et des pédales ainsi que les indices de boutons G29 imprimés sur sa console en lecture seule. La touche PS doit donner 24, Share 8, Options 9 et Carré 1. Si ces contrôles physiques sont concluants, isoler à nouveau le banc et utiliser la commande suivante pour enregistrer cette attestation dans l’image de la station.

```powershell
python tools/rc_prototype.py --only station --bench-isolated --controls-qualified --build --flash
```

Le drapeau indépendant `--ffb-qualified` est réservé à une qualification physique du FFB effectivement acquise. Les deux options de qualification de la station valent OFF à chaque nouvelle compilation où elles sont omises. Pour conserver les deux attestations après qualification, les spécifier toutes les deux. Ni l’appairage ni ces attestations ne demandent l’armement.

## Conservation des clés et diagnostic

- Le dossier privé par défaut est `$HOME\RC-local`. Choisir un dossier local hors dépôt, non synchronisé et réservé au compte utilisateur. Utiliser le même `--out` à chaque appel si ce chemin change. Sur Windows, vérifier les droits du dossier.
- **Ne partager ni le dossier, ni les images S3, ni leurs fichiers de compilation.** `rc_pairing_local.hpp` contient les identités STA et deux clés de 16 octets générées par `secrets`. Les images appairées contiennent ces clés en clair. Cette solution de banc suppose le contrôle physique des cartes et du PC. Masquer les adresses dans les journaux avant tout partage.
- Le canal fixe proposé est 6. Le valider dans l’environnement réel. Pour un autre canal, choisir `--channel N` de 1 à 11 lors de la création de la paire. Pour remplacer une carte, changer de canal ou renouveler les clés, choisir un **nouveau dossier vide**, rétablir les paramètres matériels valides et reprogrammer les deux S3. Une paire existante n’est jamais remplacée automatiquement.
- Le message `RC radio: encrypted peer configured` atteste une configuration **locale**. Vérifier ensuite une session active et la progression des commandes, de la télémétrie et des acquittements sur les deux cartes. Une adresse incorrecte, une erreur Wi-Fi ou l’absence de pair chiffré empêche l’établissement de la session. Si les deux configurations locales sont bonnes mais qu’aucune session ne progresse, contrôler le canal, la paire utilisée pour les deux compilations et les versions du protocole.
- En compilation sans paire, la console locale indique la MAC STA et la radio reste inactive. Pour provisionner sans accès série avec deux identités déjà relevées, l’outil bas niveau est `python tools/rc_pair.py --station-mac $stationMac --car-mac $carMac --channel 6 --out $localRC --bench-isolated`. Préférer l’assistant pour vérifier à nouveau les cartes au flash.

## Intégration et essais

`tools/rc_prototype.py` vérifie la version de l’environnement puis appelle `idf.py` avec des répertoires de compilation et fichiers `SDKCONFIG` distincts sous le dossier privé. Il sélectionne `IDF_TARGET=esp32` pour le CYD. Les deux S3 utilisent `IDF_TARGET=esp32s3`, `RC_PROTOTYPE=ON` et le chemin absolu `RC_PAIRING_DIR`. Les deux qualifications de la station correspondent à `RC_CONTROLS_QUALIFIED` et `RC_FFB_QUALIFIED`. Sans dossier d’appairage, aucune clé de secours n’est compilée.

Au démarrage, après initialisation NVS par l’application, `start_prototype` vérifie l’adresse du rôle, démarre le Wi-Fi STA en RAM sur le canal choisi, vérifie l’adresse effective et installe le pair chiffré. La création des nonces intervient avec Wi-Fi actif. Le [composant radio](../components/radio/README.md) traite les sessions et les échéances. Le traitement conserve le temps de réception du callback et actualise l’horloge après extraction de la file. Une trame arrivée pendant le traitement ne doit être ni rejetée comme future, ni rajeunie.

Le test `python -B tests/native/prototype/pair_test.py` utilise Python 3 et un compilateur hôte C++17. Il contrôle la génération, le refus de remplacement, les séquences de compilation et de flash simulées et le démarrage C++ avec une interface SDK simulée. La liaison RF, les délais réels et les arrêts matériels restent à vérifier au banc.

La documentation Espressif pour ESP-IDF v5.4.2 sur S3 décrit [ESP-NOW](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/network/esp_now.html), la [source d’entropie](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/system/random.html) et les [adresses MAC](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/system/misc_system_api.html).
