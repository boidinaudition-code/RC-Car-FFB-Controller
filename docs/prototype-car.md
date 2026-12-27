# Voiture ESP32-S3 du prototype

Le premier objectif est de voir remonter la télémétrie sur le CYD, puis de calibrer le LSM6DSOX, **moteur et servo débranchés**. Une image appairée sans profil PWM accepte cette procédure. La direction et la traction restent inhibées jusqu’à la vérification des mesures locales et à un armement explicite depuis la station. Le projet voiture ordinaire, compilé sans `RC_PROTOTYPE`, conserve son démarrage inerte.

## Câblage du banc

Vérifier le [schéma complet](wiring.md), le [profil de carte](../hardware/BOARD_PROFILE.md) et les alimentations hors charge. La logique de la S3 est en 3,3 V. Ne pas injecter le BEC dans la carte ni alimenter le servo par la S3. Conserver une masse commune et une coupure indépendante de la traction accessible. Le contact NC est lu par logiciel.

| GPIO voiture | Connexion | Vérification |
|---|---|---|
| 6 | Contact normalement fermé vers GND, rappel 10 kΩ vers 3V3 | Fermé avant démarrage. Ouverture ou fil rompu interdit la conduite. |
| 8 et 9 | SDA et SCL du LSM6DSOX | Alimentation logique 3,3 V. Vérifier l’adresse et les axes sur le montage réel. |
| 4 | Signal de direction | Série 220 Ω et rappel à la masse 10 kΩ. |
| 5 | Signal du variateur | Même réseau. Aucune marche arrière ni impulsion de frein actif. |
| 7 | LED externe avec 330 Ω vers GND | Allumée pendant l’émission des impulsions, y compris au neutre. |
| 10 | Commande du buffer optionnel par transistor NPN | Le niveau haut autorise la sortie via le montage inverseur du schéma. L’entrée /OE du buffer reste désactivée au repos. |

Fermer le NC **avant** d’allumer la voiture. Un NC ouvert génère `StopNc`. Tant qu’il manque une calibration IMU ou PWM, un arrêt NC, un STOP distant ou un défaut de watchdog mémorisé empêche l’assistant de démarrer, même si le contact est refermé. Après correction de la cause, redémarrer la voiture isolée avec le NC fermé. Ne jamais ponter le contact pour rouler.

## Identifier le montage pour l’IMU

Depuis la racine du dépôt dans PowerShell ESP-IDF 5.4.2, suivre [l’appairage des S3](prototype-radio.md). Les variables `$carPort` et `$localRC` désignent le port de la voiture et le dossier privé contenant `rc_pairing_local.hpp`. **Si la première installation utilise déjà `--setup-imu`, sauter la génération manuelle ci-dessous.** L’assistant a enregistré les identifiants de ce montage. Passer directement à la [calibration IMU](prototype-imu.md), puis conserver le même dossier privé pour la qualification des sorties.

Pour une installation manuelle, utiliser des identifiants locaux stables et uniques sur l’ensemble réellement installé. Les caractères admis sont les lettres ASCII, les chiffres, le point, le tiret, le deux-points et le soulignement.

Les trois axes signés sont les axes bruts donnant X vers l’avant, Y vers la gauche et Z vers le haut. Par exemple, `+X+Y+Z` suppose que le capteur est déjà aligné ainsi. N’utiliser cette hypothèse qu’après vérification du montage. Une permutation indirecte ou des axes dupliqués sont refusés.

```powershell
$localRC = Join-Path $HOME "RC-local"
$carPort = Read-Host "Port COM de la voiture"
$board = Read-Host "ID de la S3 voiture"
$servo = Read-Host "ID du servo"
$esc = Read-Host "ID du variateur"
$imu = Read-Host "ID du module IMU"
$mount = Read-Host "ID du montage"
$qual = Read-Host "Reference du dossier de mesures"
$axes = Read-Host "Axes signes du montage"
$address = Read-Host "Adresse I2C 0x6a ou 0x6b"
$montage = @("--dir", $localRC, "--board", $board, "--servo", $servo,
             "--esc", $esc, "--imu", $imu, "--mounting", $mount,
             "--qualification", $qual, "--axes=$axes", "--address", $address)
python tools/rc_car_config.py @montage
if ($LASTEXITCODE -ne 0) { throw "Configuration refusee" }
python tools/rc_prototype.py --only car --car-port $carPort --bench-isolated --build --flash
```

Le script produit `rc_car_manifest.json` et `rc_car_local.hpp` dans le dossier privé. L’empreinte SHA-256 du manifeste canonique lie les calibrations IMU et véhicule au matériel déclaré, axes et adresse compris. Elle ne détecte pas automatiquement un remplacement. Réviser les identifiants en cas de changement, puis recalibrer. Conserver le même dossier de mesures pour les deux étapes sur un montage donné.

Après redémarrage, attendre le message `PWM profile=disabled` et vérifier la liaison radio. Une télémétrie `FAILSAFE` avec `ConfigInvalid` et/ou `ImuInvalid` est attendue à ce stade. L’assistant de [calibration IMU](prototype-imu.md) du prototype accepte ces seuls défauts en position neutre, contact fermé et sorties isolées. Les pédales et le volant doivent rester au neutre pendant 500 ms avant le début et durant toute la procédure. L’assistant bloque ARM/RUN et exige une nouvelle session avant conduite. Un défaut distinct interdit l’opération.

**Après la sauvegarde IMU**, consulter sa révision relue sur le CYD puis laisser la voiture à plat et immobile environ 4 s. Sans profil PWM, le défaut actif `ConfigInvalid` empêche la sortie de `FAILSAFE`. Le masque conserve alors aussi `ImuInvalid` s’il a été détecté au démarrage ou pendant la chauffe, même quand les mesures sont redevenues valides. Une relecture confirmée et le bit 0 de validité télémétrie permettent de distinguer la calibration enregistrée et la présence de mesures actuelles. Ne pas répéter les six faces uniquement à cause du masque mémorisé. Avec les deux profils valides, une nouvelle session saine et 500 ms de commandes neutres permettent le retour à l’état désarmé.

## Qualifier la sortie sur le banc

1. Relever à l’oscilloscope ou à l’analyseur logique les impulsions du récepteur d’origine, roues libres et moteur déconnecté. Identifier le côté gauche physique, le centre et la droite sans forcer les butées. Relever le neutre stable et la limite avant du variateur. Vérifier la période de 20 ms, les niveaux électriques, le comportement au neutre et la perte du signal. Ne jamais supposer que la largeur augmente en marche avant.
2. Vérifier au banc le retour au neutre sur rupture de signal et la sécurité à la disparition du 5 V logique. Si le variateur maintient la traction en l’absence de signal, laisser le moteur débranché jusqu’à mise en place d’une protection indépendante.
3. Débrancher aussi le servo et le signal du variateur pour le flash et les premières mesures de GPIO. Utiliser les mesures relevées. Commencer par un plafond local de **0 %**, qui impose le neutre au variateur, même avec la commande accélérateur. Le profil de la station doit aussi permettre l’armement pour obtenir les signaux.
4. Vérifier les impulsions sur les GPIO et, si installé, après le buffer. Tester la perte de radio, l’ouverture du NC, STOP, le redémarrage et la chute d’alimentation. Ne reconnecter le servo qu’après vérification électrique, véhicule immobilisé et moteur de traction déconnecté. Vérifier le sens, les butées et le retour. Le gyroscope ne pilote jamais la direction.
5. Pour changer le plafond après qualification, incrémenter la révision et recompiler la voiture. Le plafond de 0 à 20 % porte sur le débattement de commande avant mesuré. Le pourcentage ne mesure ni vitesse, ni puissance mécanique.

```powershell
$localRC = Join-Path $HOME "RC-local"
$carPort = Read-Host "Port COM de la voiture"
$left = Read-Host "Direction gauche en microsecondes"
$centre = Read-Host "Centre en microsecondes"
$right = Read-Host "Direction droite en microsecondes"
$neutral = Read-Host "Neutre ESC en microsecondes"
$forward = Read-Host "Limite avant ESC mesuree en microsecondes"
$rev = Read-Host "Revision croissante, 1 pour la premiere"
$cap = 0
python tools/rc_car_config.py --dir $localRC --reuse-manifest --servo-us $left $centre $right --esc-us $neutral $forward --cap-pct $cap --revision $rev --qualify-pwm-50hz
if ($LASTEXITCODE -ne 0) { throw "Profil PWM refuse" }
python tools/rc_prototype.py --only car --car-port $carPort --bench-isolated --build --flash
```

`--reuse-manifest` vérifie la forme canonique du manifeste, son empreinte et la cohérence de l’en-tête avant de le remplacer. Il conserve les axes, l’adresse et les six identifiants. Le combiner avec une modification du montage est refusé. Ce contrôle suppose le dossier privé de confiance et ne protège pas contre la modification coordonnée des deux fichiers.

`--qualify-pwm-50hz` atteste les mesures du montage. Le générateur vérifie les bornes numériques de 400 à 3 000 µs, la position du centre et la distinction entre neutre et marche avant. Cette enveloppe numérique ne fixe aucune valeur utilisable sur un servo particulier. Une fois la radio initialisée, la voiture encode le profil dans son journal NVS A/B et relit le résultat avant autorisation. Des données différentes à révision identique, une révision obsolète, une lecture incertaine ou un marqueur d’invalidation bloquent les sorties. Pour revenir au profil passif, exécuter `python tools/rc_car_config.py --dir $localRC --reuse-manifest` sans les mesures, puis recompiler et reflasher la voiture. Les anciennes données NVS seules ne peuvent pas activer les sorties.

## Ce qui doit être observé

- Au démarrage, le message `PWM profile=loaded` indique un profil vérifié en mémoire. Aucun signal n’est émis tant qu’ARM n’a pas été accepté. L’attente du premier RUN commande uniquement le centre et le neutre.
- En RUN, la commande radio positive tourne à gauche, la négative à droite. Les deux côtés sont interpolés séparément. Le frein est prioritaire et commande le neutre. La voiture applique son propre plafond en plus des limites de la station.
- Un contact ouvert, STOP, la perte de session, une mesure IMU périmée ou la disparition du flux de commandes révoque la conduite. La tâche de sortie indépendante vérifie le NC, la fraîcheur de sa consigne (15 ms) et celle de la dernière commande radio (120 ms). Quand les sorties restent fiables, la tâche répète le neutre du variateur sur au moins trois trames et la direction revient progressivement au centre sur au plus 25 trames. Les impulsions cessent ensuite. Un nouvel armement est requis.
- Le périphérique RMT génère chaque impulsion une seule fois. Si les deux cœurs se bloquent, aucune consigne périodique n’est rejouée. Le watchdog des tâches est un secours. L’arrêt réel du variateur lors d’une perte du train PWM reste à prouver sur le matériel. L’objectif au banc est une décision avant 120 ms et un retour de la commande de traction au neutre au plus tard à 140 ms depuis la dernière commande valide.
- Les largeurs transmises sur la télémétrie sont celles soumises au périphérique. Elles ne mesurent ni la tension électrique, ni l’angle physique du servo. La batterie et le RSSI restent indisponibles en l’absence de mesure. Le véhicule ne produit aucune estimation de vitesse.
