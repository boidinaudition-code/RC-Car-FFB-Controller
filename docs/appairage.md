# Appairage et première installation

| État des cartes | Marche à suivre |
|---|---|
| Les deux cartes fonctionnent déjà avec le kit | Garde le fichier privé existant et lance [G29.cmd](../G29.cmd). |
| Deux cartes vierges, réservées à ce montage | Suis la procédure de première installation ci-dessous. |
| Carte remplacée, programme inconnu, fichier perdu ou appairage différent | Retrouve d’abord le fichier de la paire et identifie chaque carte. La migration automatique ne couvre pas ce cas. |

## Mise à jour d’une paire existante

Débranche la LiPo 2S, la 3S vidéo si elle est installée, les fils de traction, le 5 V externe du D1 ainsi que le 24 V et l’USB du G29. Ferme les moniteurs série. Branche le D1 en USB et la station par sa prise **USB-UART**. Laisse la prise USB native libre.

Sous Windows, lance [G29.cmd](../G29.cmd) à la racine du dossier extrait avec Python 3.10 ou plus récent et Tcl/Tk. Le premier lancement peut nécessiter Internet. L’outil retrouve le fichier privé `rc_pairing_local.hpp` dans cet ordre.

1. Chemin mémorisé sous `%LOCALAPPDATA%\Rustler-G29`.
2. Dossier désigné par `RC_PAIRING_DIR`.
3. Dossier `%USERPROFILE%\RC-local`.
4. Sélection manuelle dans une fenêtre.

**Réutilise le fichier d’origine.** Les adresses MAC ne suffisent pas à recréer les clés. Un nouveau tirage pour les mêmes cartes ne correspondrait plus aux données enregistrées. Conserve une copie privée hors du dépôt. Le fichier, son contenu et les sauvegardes des cartes restent hors de Git et des tickets publics.

Après détection, Entrée conserve le profil XL-5 existant. Si les deux ports sont déjà mémorisés, `P` relance leur détection et `M` permet de changer le profil. Le choix logiciel doit correspondre au réglage physique du XL-5. Confirme par `FLASH` quand l’outil le demande. Attends la relecture des deux cartes.

Le programme vérifie les identités, la taille des mémoires, la table de partitions de la station et les empreintes des programmes présents. Il ne remplace que les zones nécessaires. Les empreintes de migration restent dans [installation.py](../installation.py). Les sauvegardes de programmes reconnus, dans `%LOCALAPPDATA%\Rustler-G29\Sauvegardes`, excluent les secteurs privés et ne remplacent pas le fichier d’appairage.

## Passage du banc V5.2 au kit autonome

Lance `G29.cmd` sur le PC utilisé pour la V5.2, avec le fichier d’appairage d’origine. La version V5.2 mettait à jour le D1 seul. La station gardait le programme V5. Chaque démarrage nécessitait alors que le PC charge la paire par USB. **La mise à jour vers la V8 se fait directement.**

1. Vérifie que le lanceur affiche `Banc V5.2 reconnu`. Les programmes identifiés sont le D1 V5.2 et la S3 V5.
2. Choisis le profil réellement sélectionné sur le XL-5. Le choix 1 correspond à Sport avec les palettes, le choix 2 à Race sans marche arrière. Le lanceur ne modifie pas le variateur.
3. Vérifie le résumé et tape `FLASH`. Laisse les deux câbles USB branchés pendant les écritures et les relectures. Le message final `Station S3 V8 et D1 V7 vérifiés` est normal.

Les anciens bancs laissaient parfois des données à l’emplacement que la conduite autonome réserve à l’appairage. L’installateur compare tout secteur occupé sans paire reconnaissable aux sauvegardes réalisées lors des mises à jour du banc. Il exige un ancien programme identifié, le contrôle du fichier `.sha256` et une correspondance des 4 096 octets. Il conserve une copie locale du reliquat vérifié avant de le remplacer. Une paire différente ou endommagée reste bloquée.

| Message | Suite à donner |
|---|---|
| `D1-HISTORIQUE` ou `S3-HISTORIQUE` | Le lanceur n’a pas trouvé de sauvegarde correspondante. Sur le PC d’origine, vérifie les sous-dossiers de `%LOCALAPPDATA%\Rustler-G29\Sauvegardes`. Conserve ensemble le fichier `D1-0x00000.bin` ou `Station-S3-0x10000.bin` et son fichier `.sha256`. Si tu as changé de PC, recopie les sous-dossiers datés manquants au même endroit et relance. |
| `D1-PAIRE` ou `S3-PAIRE` | Un enregistrement ressemble à une paire déjà programmée. Vérifie que le PC utilise le fichier privé d’origine. N’efface pas la carte et ne régénère pas les clés. |

Ces arrêts précèdent toute écriture. Pour le diagnostic, le code affiché suffit. Ne communique ni le fichier privé ni les sauvegardes.

## Première installation sur deux cartes vierges

Cette procédure repose sur les images et la table de partitions du kit. Les vérifications logicielles ont été réalisées hors ligne. **L’installation complète sur deux cartes vierges reste à essayer sur le matériel.** Le lanceur seul ne crée ni le chargeur ni la table de partitions.

Matériel visé | Port à utiliser | Mémoire flash
---|---|---
Station ESP32-S3 N16R8 avec PSRAM octale 8 Mo | USB-UART | 16 Mo
Voiture D1 mini Pro ESP8266 | USB | 16 Mo

Travaille sur les cartes seules, sans alimentation externe, actionneur ni volant. Si le STOP sur D5 est absent, le D1 reste verrouillé. Rebranche ce contact hors tension avant le premier essai et redémarre avec le bouton libéré. La station doit être vierge, sans Secure Boot ni chiffrement de la flash. En cas de doute sur l’état d’une carte, arrête avant l’écriture. Le CYD reste à part.

### 1. Préparer les outils et vérifier les quatre images

Ouvre PowerShell à la racine du projet. Les commandes suivantes utilisent le même environnement Python local que le lanceur. Exécute les étapes une par une et arrête-toi si une commande échoue.

```powershell
$envDir = Join-Path $env:LOCALAPPDATA 'Rustler-UARTDiag\py510'
$py = Join-Path $envDir 'Scripts\python.exe'
if (!(Test-Path $py)) { py -3 -m venv $envDir }
& $py -I -m pip install esptool==5.1.0 pyserial==3.5
Get-Content .\images\SHA256SUMS | ForEach-Object {
    $expected, $file = $_ -split '\s+', 2
    $actual = (Get-FileHash (Join-Path '.\images' $file) -Algorithm SHA256 -ErrorAction Stop).Hash
    if ($actual -ne $expected) { throw "Image incorrecte $file" }
    Write-Output "OK $file"
}
```

Vérifie les quatre lignes `OK`. Utilise les fichiers distribués ensemble. Un binaire recompilé peut avoir une empreinte différente et être refusé par le lanceur.

### 2. Lire les identités et créer la paire privée

Remplace les deux ports d’exemple par ceux du Gestionnaire de périphériques. Vérifie que chaque commande `flash-id` indique **16MB**. Relève les deux adresses MAC, en conservant l’ordre station puis voiture.

```powershell
$s3 = 'COM6'
$d1 = 'COM7'
& $py -m esptool --chip esp32s3 --port $s3 flash-id
& $py -m esptool --chip esp8266 --port $d1 flash-id
& $py -m esptool --chip esp32s3 --port $s3 read-mac
& $py -m esptool --chip esp8266 --port $d1 read-mac
```

Saisis chaque MAC au format `XX:XX:XX:XX:XX:XX`. Le canal 6 est un exemple de canal commun parmi les valeurs 1 à 11. Le générateur utilise seulement la bibliothèque standard de Python. Il ne communique pas avec les cartes.

```powershell
$station = Read-Host 'MAC de la station ESP32-S3'
$voiture = Read-Host 'MAC du D1 mini Pro'
& $py .\tools\rc_pair.py --station-mac $station --car-mac $voiture --channel 6 --bench-isolated
```

Le [générateur](../tools/rc_pair.py) écrit deux clés aléatoires distinctes dans `%USERPROFILE%\RC-local\rc_pairing_local.hpp`, sans les afficher. Il refuse d’écraser un fichier existant. Avec les mêmes identités et le même canal, il relit le fichier qu’il a créé. Si ce PC gère déjà une autre paire, utilise un autre profil Windows pour garder les fichiers et les préférences séparés.

### 3. Installer les programmes, uniquement sur les deux cartes vierges

La station utilise DIO à 80 MHz et le D1 DIO à 40 MHz. Les adresses de la station viennent du fichier `flash_args` du build ESP-IDF. L’image D1 inclut son chargeur.

```powershell
& $py -m esptool --chip esp32s3 --port $s3 write-flash --flash-mode dio --flash-freq 80m --flash-size 16MB 0x0 .\images\bootloader.bin 0x8000 .\images\partition-table.bin 0x10000 .\images\S3.bin
```

Attends la confirmation de cette première écriture avant de poursuivre.

```powershell
& $py -m esptool --chip esp8266 --port $d1 write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 .\images\D1.bin
```

Les deux images ne contiennent aucune clé personnelle. Tant que la paire manque, la station peut indiquer `ERROR PAIR/RADIO` et redémarrer, et le D1 peut indiquer `PAIR_ERROR`.

### 4. Enregistrer la paire

Lance `.\G29.cmd` depuis la racine et suis les indications de détection. Les programmes sont désormais reconnus. Le lanceur demande le profil du variateur, **1 pour Sport** ou **2 pour Race**, puis la confirmation `FLASH`. Il vérifie et écrit l’appairage sur les deux cartes.

Les deux exemplaires du même enregistrement `RC6PAIR1` sont conservés en clair en flash. Le D1 utilise le secteur à `0x48000`. La S3 utilise les 4 derniers Kio de sa partition `factory`, à `0x186000` avec la table fournie. Ces emplacements sont gérés par le lanceur.

Au redémarrage, la station doit indiquer `PAIRED` et le D1 doit sortir de `PAIR_ERROR`. La validation de la liaison radio et de la conduite se fait ensuite sur le [banc sans traction](../README.md). Tu peux consulter les commandes [esptool pour ESP32-S3](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html) et [pour ESP8266](https://docs.espressif.com/projects/esptool/en/latest/esp8266/esptool/basic-commands.html).
