# Premier montage du prototype RC avec G29

Le premier jalon est visible sur le CYD. La liaison avec la voiture doit apparaître, la calibration doit se terminer par une révision relue et la page Télémétrie doit réagir aux mouvements du châssis. **Le premier flash interdit l’armement, le retour de force commandé par la station et les sorties PWM.** Le second permet de vérifier électriquement puis mécaniquement la direction. La traction se règle en dernier.

Le PC sert à programmer les cartes. En fonctionnement, la station lit le G29 par USB hôte et pilote le CYD par UART. Les deux S3 échangent les commandes et la télémétrie en ESP-NOW unicast chiffré sur un canal fixe. La vidéo reste indépendante. Le programme de banc V5.3 et son interface PC restent disponibles séparément.

## 1. Raccordements hors tension

Débrancher l’accu, le moteur de traction, le servo, les signaux du variateur et le 24 V du G29. Pendant la programmation, alimenter les cartes par leurs ports de programmation, sans retour d’alimentation par le BEC ou un autre 5 V. Vérifier [le câblage complet](wiring.md) avant de raccorder une puissance.

| Module | Connexion |
|---|---|
| Station S3 | Port série de programmation COM6. USB hôte réservé au G29. |
| CYD | COM5. GPIO17 TX station vers GPIO22 RX écran, GPIO18 RX station depuis GPIO27 TX écran, masse commune, UART 3,3 V à 115200. |
| S3 voiture | Identifier son propre port COM. Contact d’arrêt normalement fermé entre GPIO6 et GND avec rappel 10 kΩ vers 3V3. Le fermer avant le démarrage. Ce contact logiciel ne coupe pas l’énergie. |
| LSM6DSOX Adafruit 4438 | VIN au 3V3 de la voiture, GND à GND, SDA au GPIO8, SCL au GPIO9. Vérifier les tirages, l’adresse et les axes. |
| Servo et ESC | GPIO4 et GPIO5 respectivement. Les laisser isolés jusqu’aux [mesures de sortie](prototype-car.md#qualifier-la-sortie-sur-le-banc). |

## 2. Installation en une commande

Fermer Miniterm, le banc FFB et tout moniteur série. Dans PowerShell ESP-IDF 5.4.2, créer une copie de travail séparée pour garder le banc intact. Cette partie ne se fait qu’une fois.

```powershell
Set-Location "$HOME\RC-Car-FFB-Controller"
git fetch origin dev/DEV-18-prototype-rc-g29
if ($LASTEXITCODE -ne 0) { throw "Recuperation impossible" }
git worktree add --detach ..\RC-prototype FETCH_HEAD
if ($LASTEXITCODE -ne 0) { throw "Verifier le dossier RC-prototype" }
Set-Location ..\RC-prototype
python -m serial.tools.list_ports -v
$carPort = Read-Host "Port COM de la voiture"
```

Repérer les ports en connectant les cartes une par une. Les deux S3 sont identiques. Vérifier leurs rôles avant le premier appairage. L’exemple suppose un capteur à **0x6a** dont +X pointe vers le nez, +Y vers la gauche et +Z vers le haut. Corriger les deux options selon [le montage réel](prototype-imu.md). Par exemple, avec +Y vers le nez et +X vers la droite, utiliser `--axes=+Y-X+Z`.

```powershell
python tools/rc_prototype.py --car-port $carPort --bench-isolated --setup-imu rustler-01 --axes=+X+Y+Z --address 0x6a --build --flash --check
```

Le script vérifie les cartes, crée la paire radio et le profil IMU dans `$HOME\RC-local`, compile les trois images puis programme le CYD, la station et la voiture. La station remplace alors le firmware de banc. Conserver ce dossier privé, y compris les clés et le manifeste. Ne pas effacer la NVS. Si le profil existe déjà et correspond au montage, reprendre **sans** les trois options de création.

```powershell
python tools/rc_prototype.py --car-port $carPort --bench-isolated --build --flash
```

[Autres ports, mises à jour d’une seule carte et diagnostic de la paire](prototype-radio.md)

### Contrôle automatique des liaisons

Laisser les deux S3 sur leurs ports de programmation, le CYD alimenté et le G29 connecté à l’hôte USB, **24 V coupé**. Le contrôle dure au maximum 30 s. Le PC n’envoie aucune commande série. Il lit deux bilans successifs de chaque S3. Chaque bilan couvre une seconde de fonctionnement. Les journaux du PC ne contiennent ni clés ni adresses radio. La S3 station réalise son STOP USB de démarrage habituel.

Si la programmation est terminée et que le contrôle échoue, corriger la liaison puis relancer seulement la lecture. Elle ne modifie aucun fichier d’appairage et ne fait appel ni à esptool ni au compilateur. L’ouverture des ports peut redémarrer les cartes selon le pont série. Garder les sorties isolées.

```powershell
python tools/rc_prototype.py --car-port $carPort --bench-isolated --check
```

| Information manquante | Premier point à examiner |
|---|---|
| Station ou voiture muette | Vérifier les ports et les versions. Seules les images de première installation émettent les bilans `RCCHK1` sur leurs ports respectifs. |
| Radio station ou voiture | Vérifier la paire et le canal des deux S3. Le contrôle exige des commandes neutres et de la télémétrie avec progression des acquittements. |
| Rendu CYD | Vérifier la masse et le croisement TX/RX. La station attend de nouveaux numéros de trames effectivement rendues. |
| USB G29 + STOP | Vérifier le port hôte, le câble et l’énumération native. L’angle peut rester figé hors 24 V, même avec un résultat USB correct. |
| NC fermé et PWM inhibé | Vérifier le contact et le faisceau. Après un défaut NC, redémarrer la voiture isolée avec le contact fermé. |
| Acquisition IMU | Vérifier 3V3, masse, SDA, SCL, tirages et adresse. Des échantillons horodatés récents sont requis, même avant la première calibration. |

Les deux résultats supplémentaires sur le dossier G29 et les mesures IMU calibrées peuvent rester à vérifier au premier lancement. Le contrôle ne mesure ni la tension moteur ni le couple, et n’autorise aucun mouvement. Après installation des profils de conduite, utiliser le CYD. Le contrôle USB ne remplace pas les essais physiques.

## 3. Premier démarrage et calibration

1. Vérifier `PWM profile=disabled` et `NC=closed` sur la voiture si un terminal est ouvert. Sur le CYD, contrôler la présence de la voiture et l’actualisation de la télémétrie. Un défaut de configuration ou d’IMU est attendu sur un montage vierge. Un défaut d’arrêt, de liaison ou d’alimentation doit être résolu avant la calibration.
2. Dégager le volant, garder sa coupure accessible et rétablir le 24 V du G29 pour le cycle automatique. Contrôler les trois jauges sur le CYD. Sans le 24 V, l’angle USB peut rester figé. Vérifier le centre et les deux sens même si une calibration existante a été relue. Si nécessaire, refaire les [deux assistants G29](prototype-cyd.md) sur la même connexion.
3. Volant centré, pédales relâchées, attendre au moins 500 ms. Depuis Conduite, utiliser **gauche → bas → bas → Croix** pour ouvrir **Système → Calibration IMU**. Confirmer l’isolement, suivre les six faces puis la mesure du gyroscope. Ne déplacer le châssis qu’entre les prises.
4. Pour le lacet, démarrer à plat, attendre 50 % sur la barre, tourner le nez à gauche d’environ 45° en 1 à 2 s et maintenir la position 3 s. Valider l’enregistrement à l’étape 10. Vérifier la révision relue puis quitter. Laisser le châssis immobile à plat environ 4 s. Vérifier la réaction du lacet en tournant le châssis. [Guide détaillé des dix étapes](prototype-imu.md)
5. Vérifier la persistance après redémarrage. Dans la première étape de l’assistant, **haut** consulte le dossier enregistré sans lancer de capture. Sans profil PWM, le défaut de configuration reste attendu. Le masque peut conserver l’ancien défaut IMU jusqu’au rétablissement de toutes les conditions. Consulter séparément la révision et la validité des mesures.

## 4. De la direction à la traction

**Moteur déconnecté et roues dégagées**, relever les impulsions réelles du récepteur d’origine et vérifier les niveaux, le neutre et la perte de signal. Le [guide voiture](prototype-car.md#qualifier-la-sortie-sur-le-banc) donne les commandes pour entrer ces mesures avec `--reuse-manifest` et reprogrammer uniquement la voiture. Commencer à **0 %**. Le variateur reçoit alors le neutre calibré en armement. Le moteur doit rester physiquement débranché.

Sur la station désarmée, contrôler le mappage en lisant les lignes `G29 buttons` à 115200 bauds. Vérifier les boutons un par un et leur retour à zéro. Un STOP pendant la première installation peut imposer un redémarrage de la voiture isolée avec le contact fermé.

| Bouton | Masque attendu | Fonction |
|---|---|---|
| PS | 0x1000000 | STOP |
| Share | 0x0000100 | Désarmement |
| Options | 0x0000200 | Armement volontaire |
| Carré | 0x0000002 | Couper le FFB |
| R3 | 0x0000400 | Demander le FFB si qualifié |

Après ces vérifications et celles des calibrations, reprogrammer la station, sorties et 24 V débranchés. Le drapeau atteste la vérification physique.

```powershell
python tools/rc_prototype.py --only station --bench-isolated --controls-qualified --build --flash
```

Pour chaque essai, rétablir l’alimentation du G29 en laissant le volant dégagé. Attendre la fin du cycle, les deux états désarmés et les données fraîches. Sur Conduite, tourner le volant d’environ 15° d’un côté, le ramener droit et garder les pédales relâchées 500 ms. La station exige une sortie de la zone neutre puis au moins 400 unités brutes de variation jusqu’au retour au neutre. Un angle figé ne renouvelle pas cette preuve. Pendant les 30 s suivantes, dès l’invite du CYD, maintenir **Options seul 1 s**. Vérifier la confirmation sur les deux cartes. Une reconnexion n’autorise aucune reprise automatique.

Contrôler d’abord les signaux à vide, puis le servo seul. Vérifier gauche, centre, droite, retour, STOP, contact NC, perte radio, coupure USB et perte du CYD. Vérifier au banc le comportement du variateur en cas de perte du signal. Le délai de 120 ms concerne l’expiration de la commande radio. Le délai d’arrêt physique dépend aussi de l’émission PWM et du variateur.

Après validation, augmenter le plafond voiture par petite étape avec une révision supérieure. Dans **Système → Accél. station / voiture**, régler le plafond station de 0 à 20 % à la molette. La limite appliquée est la plus petite des deux, en pourcentage de la course avant mesurée. **Le frein supprime la traction et demande le neutre. Il n’y a ni frein actif ni marche arrière.** Prévoir la roue libre et une coupure indépendante de la traction.

## 5. Retour de force et limites

Le rappel est optionnel. [La procédure FFB](prototype-ffb.md) décrit le build dédié et la demande par R3 avant Options. Le modèle utilise les mesures du châssis pour moduler le ressort. Le plafond de conduite est fixé à 50 ‰ de la commande numérique, même si le gain affiché est de 100 %. La résistance peut être sous le seuil perceptible du G29. La plage utile de 270° est une conversion logicielle des demi-courses. Elle ne pose aucune butée physique.

Le banc de tests logiciels vérifie les sessions, l’armement, l’arrêt, le rendu des états, les deux variantes du retour de force et la calibration avec des échantillons synthétiques. La compilation ESP-IDF et ces essais ne qualifient ni les tensions, ni l’angle réel, ni la portée radio, ni la coupure effective des moteurs. Les mesures absentes, notamment la batterie, restent indisponibles sur le CYD.
