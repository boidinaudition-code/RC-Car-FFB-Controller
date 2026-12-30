# Direction du Rustler avec le D1 mini Pro

Le 30 décembre 2026, le propriétaire a retenu le D1 mini Pro côté voiture. La station ESP32-S3 conserve le volant G29 et le CYD. Le prototype historique à deux S3 reste disponible. Les numéros de broches et les programmes du véhicule S3 ne se transposent pas au D1.

## Ce qui fonctionne

Les [relevés de démarrage et le bilan opérateur](evidence/DEV-18-D1-2026-12-30.md) couvrent le diagnostic de GPIO3, les deux états de D5 et les essais locaux. Le propriétaire a observé des échanges ESP-NOW entre les cartes. Le [profil radio de banc](station-d1-radio-banc.md) filtre toute commande de direction non nulle.

Le [pilote station](../firmware/station-pilot/README.md) et le [pilote D1](../firmware/d1/pilot/README.md) s’exécutent ensemble sur hôte. Le scénario nominal demande successivement le centre, la gauche, le centre et la droite à un servo simulé. Les images embarquées de diagnostic ne reproduisent pas encore cette chaîne sur les cartes physiques.

## Relever la commande d’origine

Le profil [servo_capture](../firmware/d1/capture/README.md) mesure les largeurs et périodes. Le D1 ne commande aucun mouvement. D5/GPIO14 surveille le contact normalement fermé, D6/GPIO12 reçoit le signal de mesure et D7/GPIO13 reste libre. Retirer hors tension la résistance de boucle avant changement de profil. Conserver moteur de traction, ESC et servo déconnectés.

Les [entrées du D1 mini Pro](https://www.wemos.cc/en/latest/d1/d1_mini_pro.html) fonctionnent en 3,3 V. Un niveau de 3,3 à 5 V annoncé pour la famille de récepteurs ne caractérise pas cette sortie. Vérifier la tension et les transitoires avec un instrument adapté et utiliser une interface adaptée au 3,3 V avant toute liaison. Ne jamais injecter le positif du BEC sur une entrée ni relier une sortie inconnue à D6.

1. Identifier le récepteur, la voie de direction, le servo et les réglages radio. Noter le trim et les réglages de course.
2. Relever sur la radio d’origine quatre positions stables pendant deux secondes chacune, dans l’ordre centre, gauche, droite et retour au centre. Conserver les fenêtres brutes et les anomalies.
3. Vérifier période, stabilité, sens et retour au centre. Les références indicatives 50 Hz et 1 000 / 1 500 / 2 000 µs ne définissent aucune butée mécanique. Le sens dépend du montage.
4. Utiliser les mesures comme aperçu avant de déterminer séparément les limites sans contrainte. Pour une direction normalisée positive à gauche, interpoler du centre vers la gauche sur [0, 1000] et vers la droite sur [0, −1000], avec troncature vers zéro. Voir [calibration](calibration.md).

Le chemin actif demandera encore une qualification électrique et mécanique de la direction, des entrées G29 et des arrêts. Le banc radio reste inchangé. Aucun armement automatique, aucune commande de gaz et aucun raccordement de traction dans ce lot.

## Tests reproductibles sans matériel

Depuis la racine du dépôt sous Linux, avec Python 3, GCC C++17 et UBSan, exécuter la suite complète ou uniquement l’intégration.

```sh
python3 -B tests/integration/station_pwm_host/check_profiles.py
python3 -B tests/integration/station_pwm_host/run.py --out "$(mktemp -d)" --jobs 2
```

Le second programme combine les deux variantes de station et les deux variantes de véhicule. Chaque paire passe six scénarios couvrant le démarrage, la direction nominale, le débordement, un défaut en diagnostic, le refus de la sortie et STOP pendant la confirmation de session. Les données de calibration de ces scénarios sont synthétiques.

La construction de capture depuis `firmware/d1` utilise `pio run -c platformio.capture.ini -e servo_capture`. La vérification hors ligne utilise `python3 tools/controle_image.py .pio/build/servo_capture/firmware.bin`. La version de mesure préservant GPIO3, compilée avec Arduino ESP8266 3.1.2, donne 266 672 octets et le SHA-256 `dc90f1a40ba4c4006a1a28a096509aecef76e1b0c3d266ec13868deb1d77ecda`.

## Analyser les relevés

Le [client de mesure](../tools/d1_direction/mesures.py) attend un port série 115200 8N1 déjà ouvert. Il vérifie l’identité `D1 SERVO_CAPTURE PASSIVE V1`, la santé de D5 et l’absence d’erreur série. Il exige une seule session pour les quatre réponses. Il ne modifie aucun enregistrement de calibration. Le fichier JSONL contient les réponses brutes dans l’ordre des positions. Pour recalculer l’aperçu à partir de ce fichier sur un poste équipé de Python 3.10 ou plus récent, lancer depuis la racine du dépôt la commande suivante.

```sh
python3 -B tools/d1_direction/direction.py DIRECTION_exemple.jsonl --ids 10 20 30 40 --rapport apercu.json
```

Le filtre de l’outil retient une période de 20 000 ± 300 µs, une dispersion maximale de 25 µs de part et d’autre de la moyenne et un retour au centre à 25 µs près. Ces seuils servent uniquement au calcul de l’aperçu. Si le signal présente une autre cadence, le client conserve les quatre observations cohérentes dans le JSONL et refuse l’aperçu. En cas de défaut de communication, de données incohérentes ou de front sur D5, la séance s’interrompt dès la détection. Si des fenêtres ont déjà été reçues, elles sont conservées dans un fichier `.interrompu.txt` distinct. La proposition garde `actionnement_autorise=false`. Les valeurs de gauche et de droite restent des observations du récepteur. Les butées utilisables demandent une vérification mécanique séparée.

Pour rejouer les contrôles du client et de l’interpolation, exécuter `python3 -B -m unittest discover -s tools/d1_direction`.
