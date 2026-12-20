# DEV-07 — G29_FFB_DRIVE_V5

Banc local ESP32-S3 et G29 natif 046D:C24F révision 6401. Le profil de conduite et la voiture restent hors périmètre. Ni radio, ni traction, ni changement du CYD. Le dossier de compilation est distinct de la V4.6.

## Ce que cette version change

La V4.4 a montré qu'en conservant le ressort par défaut, le G29 se recentrait et que le STOP le libérait. Avec la V4.6, le rapport 14 seul a été acquitté mais le volant restait à 163 points du centre et le STOP était demandé après 60 ms. À proximité du centre, un ressort peut ne produire aucun déplacement décelable. Une position plausible peut aussi rester figée quand on coupe le 24 V.

La V5 désactive toujours le ressort par défaut à la connexion. Elle programme son propre effet dans F0. La S3 envoie une commande de départ 11, attend son acquittement USB puis rafraîchit les paramètres du même effet par 1C. La cadence visée est de 20 ms entre sorties et de 10 ms entre acquisitions HID. L'opérateur maintient Espace dans le panneau Windows. Une session ne peut pas en lancer une autre.

| Bouton | Effet envoyé | Ce que le résultat permet d'observer |
|---|---|---|
| Ressort décalé +900 | Ressort haute résolution 0B, cible au centre calibré + 900 points | Une réponse éventuelle au repos. Le déplacement réel n'est pas imposé. |
| Ressort | Même type, cible au centre calibré | Au centre le couple demandé peut être nul. |
| Force + | Constante 00, code neutre 128 puis hausse progressive | Premier déplacement selon le signe protocole + |
| Force − | Constante 00, code neutre 128 puis baisse progressive | Comparaison du sens. La polarité physique reste à qualifier. |

Le sélecteur choisit l'un des six niveaux prédéfinis avant confirmation. La S3 détermine les trames. La montée dure une seconde. Pour la constante, le niveau 6 donne 128 ± 6. Pour le ressort, les deux pentes valent 8 et la saturation CLIP passe de 1 à deux fois le niveau, soit 12 au maximum. Le codage D1 = D2 sur 11 bits arrondit la cible vers le bas par pas de 32 points. Le plafond initial du dépôt reste respecté en unités de commande (6/127 ou 12/255). Le couple en N·m et la vitesse ne se déduisent pas de ces valeurs. Pas de combinaison d'effets, d'écriture arbitraire, de mode natif conservé ni de commande ponctuelle p+/p− dans ce profil.

## Installer la station sous Windows

Base solidement fixée, jante dégagée, voiture hors tension, traction déconnectée. Fermer Miniterm (Ctrl+X avec le réglage habituel), couper et débrancher le 24 V et débrancher l'USB du G29. Conserver la liaison série de la S3 sur COM6. Utiliser PowerShell ESP-IDF 5.4.2, Python avec Tk et pyserial. Les commandes suivantes partent d'une copie de travail propre. Ne pas effacer la NVS.

```powershell
Set-Location "$HOME\RC-Car-FFB-Controller"
git fetch origin
git switch dev/DEV-07-g29-ffb-drive-v5
if ($LASTEXITCODE) { throw "Vérifier la branche et les modifications locales" }
git pull --ff-only origin dev/DEV-07-g29-ffb-drive-v5
if ($LASTEXITCODE) { throw "Mise à jour interrompue" }
python -c "import tkinter, serial"
if ($LASTEXITCODE) { throw "Vérifier Tk et pyserial pour ce Python" }
Set-Location firmware\station-s3
idf.py -B build-drive-v5 -D SDKCONFIG=build-drive-v5/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_DRIVE_V5=ON build
if ($LASTEXITCODE) { throw "Compilation interrompue" }
idf.py -B build-drive-v5 -D SDKCONFIG=build-drive-v5/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_DRIVE_V5=ON -p COM6 flash
if ($LASTEXITCODE) { throw "Flash interrompu" }
python ..\..\tools\g29_drive.py --port COM6
```

Le panneau remplace Miniterm le temps de l'essai. Ne pas ouvrir les deux sur le même port. Si le module serial manque, utiliser `python -m pip install pyserial` dans le même environnement. Tk est une option de l'installateur Python Windows.

## Procédure au banc

1. Vérifier la coupure physique indépendante et la garder à portée immédiate. Garder les mains et les objets hors de la trajectoire de la jante dès le branchement. Rebrancher le G29 en session neuve, attendre la fin de l'autocalibration puis le STOP initial. CYD sur Conduite, paramètres sauvegardés, pédales et boutons relâchés.
2. Cliquer sur **Lire USB** puis **État**. Attendre Santé 1 et STOP USB 1. Acquitter uniquement un défaut identifié de démarrage ou de reconnexion. Relire l'état et vérifier Défaut none. Cliquer sur **Activer direction**, puis **Position**. Une valeur seule ne qualifie pas le capteur.
3. **Tester le clavier sans force**. Attendre l'invite puis maintenir Espace 1,5 s et relâcher. Vérifier la validation. Le test seul n'émet aucune trame d'effet. Il faut le refaire après changement de session USB. Une perte de focus ou Échap annule le test.
4. Volant centré, lancer **Vérifier gauche / droite / centre**. Suivre les indications pendant les trois fenêtres de 5 s. Atteindre au moins −900 puis +900 et revenir dans ±200 pendant 500 ms. Lâcher la jante. La préparation expire après 30 s. Le niveau et l'effet se choisissent au repos.
5. Pour observer une réponse depuis le centre, sélectionner **Ressort décalé +900**. Ne plus toucher la jante. Au message du panneau, maintenir Espace environ deux secondes puis relâcher. La montée est automatique pendant le maintien. Surveiller la jante et le résultat. Échap demande aussi le STOP. Pour un nouvel essai attendre le résultat, vérifier le STOP et refaire le contrôle dynamique.
6. Si le volant part dans une direction inattendue, oscille, reste en force, si le programme se bloque, si le lien tombe ou si le STOP reste incertain, couper immédiatement le 24 V. Débrancher l'USB du volant avant de rétablir l'alimentation. Un défaut d'essai persistant exige une nouvelle session de la station et la vérification de la cause. Aucun redémarrage ne relance un effet.

## Interpréter le résultat

Le panneau donne le pic brut de la commande acquittée, le nombre de rafraîchissements acquittés, les écarts extrêmes du capteur par rapport au début de l'essai, le motif et le STOP. Les temps stop_request_ms et stop_ack_ms sont comptés depuis PLAY. Leur différence correspond au délai logiciel observé pour la paire STOP. Un ACK USB atteste le transfert. La présence ou la disparition du couple reste à vérifier physiquement. En l'absence de réponse malgré les rafraîchissements, comparer une capture USB d'un effet PC connu au flux OUT de la S3 avant de relever le plafond. Ne pas conclure à une panne moteur sur un déplacement nul.

## Arrêts et limites

- La console locale émet un jeton éphémère à la préparation. L'appui neuf confirme puis envoie un maintien séquencé. Après confirmation, un silence de 250 ms, un numéro inattendu, un changement de session ou un délai de 5 s depuis le premier maintien révoquent l'autorisation. Le jeton expire au plus tard 10 s après sélection. Le panneau s'arrête un peu avant les limites. Il exige le premier plan, un appui physique, des réponses ordonnées en moins de 180 ms et un intervalle local inférieur à 80 ms. Aucun maintien par minuterie autonome en tâche de fond.
- La S3 vérifie la calibration, le CYD, la fraîcheur des données, le STOP de la session, les boutons, les pédales, la progression des tâches et le stockage. La phase avant PLAY dure environ 100 ms. Pendant l'effet, un trou HID de 30 ms, un saut supérieur à 300 points entre observations, une excursion supérieure à 180 points depuis l'origine en constante ou 1 800 points depuis le centre en ressort demandent l'arrêt. Ces seuils ne constituent pas des butées physiques.
- Le chemin USB émet 13 puis F5, avec un seul transfert OUT en vol. Après acquittement, la S3 observe encore environ 200 ms. Un transfert expiré ou un STOP incertain verrouille le banc. Les watchdogs S3 restent en place. En cas de panne du bus ou du microcontrôleur, le G29 peut conserver le dernier effet. Aucun délai d'arrêt du couple n'est garanti. Le 24 V n'est pas mesuré par la S3.

## Vérification et provenance

Les tests natifs couvrent les trames des quatre effets aux six niveaux, les temporisations avec débordement d'horloge, les pertes de liaison, les annulations, le protocole de la console et le panneau. Le job station-drive-v5 compile le profil dédié et vérifie la présence de sa macro. Les essais sur doubles ne constituent aucune validation du couple ni une autorisation de roulage.

Références de conception consultées pour l'encodage, sans import de code du pilote Linux.

- [Logitech Force Feedback Protocol V1.6](https://manuals.plus/m/f7fd33210f25909cf998d3dadb8942c7a689936fefb80a50d7fc41a62c5599ca.pdf), §3.1.11 et §3.2.12, notamment tableau 48.
- [new-lg4ff, gestion des emplacements et des types de force](https://github.com/berarma/new-lg4ff/blob/master/hid-lg4ff.c#L532-L591).
- [V4.6 et essai de l'activation seule](g29-ffb-supervised-v4-6.md).
