# DEV-07 — G29 FFB Drive V5.2

Banc isolé G29 046D:C24F 6401, station ESP32-S3 et panneau Windows. Traction déconnectée. Les réglages de conduite et le CYD restent inchangés.

## Installation

Fermer le panneau et Miniterm, débrancher le 24 V et l’USB du volant, conserver COM6. PowerShell ESP-IDF 5.4.2 avec Tk et pyserial.

```powershell
Set-Location "$HOME\RC-Car-FFB-Controller"
git fetch origin
git switch dev/DEV-07-g29-ffb-drive-v5-2
if ($LASTEXITCODE) { throw "Vérifier la branche" }
git pull --ff-only
if ($LASTEXITCODE) { throw "Vérifier la mise à jour" }
Set-Location firmware\station-s3
idf.py -B build-drive-v52 -D SDKCONFIG=build-drive-v52/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_DRIVE_V5_2=ON -p COM6 build flash
if ($LASTEXITCODE) { throw "Vérifier la compilation et le flash" }
python ..\..\tools\g29_drive.py --port COM6
```

## Essai à vide

1. Base fixée, jante dégagée, coupure indépendante du 24 V à portée. Rebrancher le volant, attendre la calibration et le STOP. Suivre la [préparation V5.1](g29-ffb-drive-v5-1.md) jusqu’au contrôle clavier inclus. Vérifier V5.2, santé 1, STOP USB 1, défaut none après acquittement du démarrage, CYD en conduite.
2. Choisir les réglages au repos. Faire le contrôle gauche, droite, centre puis lâcher la jante. La préparation dure 30 s. Ne pas toucher la jante pendant l’effet.
3. **Rappel S3** vise le centre calibré. L’absence de mouvement au centre est normale. **Décalage puis retour** vise le centre +900 points puis ramène la cible au centre de 2 à 2,6 s. La position réelle dépend des frottements. Pour le premier essai à vide, choisir le second mode avec plafond 15 %, rappel 6, amortissement 3, frottements 0. Maintenir Espace au maximum 3,5 s. Relâcher immédiatement si le comportement est inattendu. Couper le 24 V si oscillation, perte de contrôle, force persistante ou STOP incertain.
4. Attendre le STOP et copier le bilan. Vérifier le sens et l’absence d’oscillation avant de changer un réglage. Refaire le contrôle de direction à chaque essai. Ne pas augmenter le plafond pour corriger un mauvais sens ou une oscillation.

## Boucle et limites

La S3 émet une constante neutre puis actualise la consigne environ toutes les 20 ms. Une erreur positive commande vers la gauche. Le rappel est proportionnel après une zone neutre de ±48 points. L’amortissement oppose la vitesse filtrée. L’aide au démarrage diminue avec la vitesse et près de la cible. Elle est nulle si le rappel est à zéro. Les trois curseurs vont de 0 à 9, sont figés pour l’essai et reviennent aux valeurs par défaut au prochain lancement.

Les deux modes dynamiques permettent de sélectionner directement 2,5 à 30 % de l’échelle numérique. La limite monte sur 2 s. Les hausses de consigne sont bornées à un code par mise à jour, les inversions passent par le neutre. Les forces fixes conservent leurs paliers V5.1. Les bilans du panneau utilisent spring pour le rappel, offset pour le retour et k, damping, friction pour les réglages. Le pourcentage ne mesure ni les watts ni le couple.

Les seuils dynamiques comprennent 1 800 points autour du centre, 300 points de variation par rapport, un intervalle HID inférieur à 30 ms et un maintien limité à 5 s. Le STOP USB et les watchdogs ne garantissent pas la disparition du couple après une panne. Le capteur peut se figer sans 24 V. Tests logiciels sur doubles uniquement. Aucune qualification physique ou de roulage.
