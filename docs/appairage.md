# Installation et appairage de la V11

| Matériel de départ | Parcours |
|---|---|
| Station V10 ou V10.1, CYD 1.7.0-cyd180 et D1 opérationnel | [Mettre à jour l’écran puis la station](#mettre-à-jour-lécran-puis-la-station). Laisse le D1 en place. |
| Kit V8 du dépôt, ou paire déjà en V11 à vérifier | [Utiliser G29.cmd](#utiliser-g29cmd) pour le D1 et la station. Prépare le [CYD](ecran.md#écran-neuf-ou-issu-de-la-v8) séparément. |
| Ancien banc V5.2 | [Migrer la paire existante](#passage-du-banc-v52-au-kit-autonome) avec les sauvegardes privées. |
| Deux cartes vierges réservées au Rustler | [Installer les deux cartes](#première-installation-sur-deux-cartes-vierges) puis suivre le [guide du CYD](ecran.md#écran-neuf-ou-issu-de-la-v8). |
| Carte remplacée, programme inconnu ou fichier d’appairage perdu | Identifie les cartes et retrouve la paire d’origine avant toute écriture. |

**Avant de brancher l’USB**, ferme les moniteurs série. Débranche la LiPo 2S, la 3S vidéo éventuelle, les deux fils du moteur, le 5 V externe du D1 ainsi que le 24 V et l’USB du volant. Déconnecte le faisceau du CYD hors tension. Extrais le dossier complet sur le PC du dernier flash.

## Mettre à jour l’écran puis la station

1. Branche le CYD seul en USB. Lance [Installer-CYD.cmd](../Installer-CYD.cmd), choisis son port, puis valide par Entrée et confirme par `FLASH`. Attends la relecture de `1.8.0-cyd180`. Débranche l’écran.
2. Branche la S3 seule par **USB-UART**, prise USB native libre. Lance [Installer-V11.cmd](../Installer-V11.cmd), choisis le port, valide par Entrée et indique le fichier d’appairage si demandé. Tape `FLASH`. Attends `V11 vérifiée sur la S3`.
3. Débranche l’USB. Reconnecte le faisceau du CYD hors tension. Pour le [premier essai](../README.md), laisse le moteur débranché, fixe le G29 et dégage la jante avant l’allumage. Le centrage est automatique.

Les deux lanceurs reconnaissent les images de départ par leur empreinte. Si tu as déjà installé la V11 depuis l’archive, garde cette installation. La station reconnaît aussi cette image sans la réécrire. Ils sauvegardent le programme d’origine et relisent les données après écriture. Ils conservent les paramètres et l’appairage. En cas d’interruption, relance le même outil sur le même PC. Si la carte ou l’image reste inconnue, conserve le message et n’efface rien.

Pour revenir aux programmes précédents après cette migration, isole les cartes de la même façon. Dans chacun des deux lanceurs, saisis `RETOUR`, puis confirme à nouveau par `RETOUR`. Restaure les deux programmes avant de reconnecter le faisceau. En cas de retour à la V10, laisse le FFB désactivé. Cette version précède le correctif du ressort en grand braquage.

## Utiliser G29.cmd

[G29.cmd](../G29.cmd) gère **la station et le D1**. Le [CYD](ecran.md) a son propre installateur. Sur le PC Windows équipé de Python 3.10 ou plus récent avec Tcl/Tk, branche le D1 en USB et la S3 par USB-UART. Lance le fichier à la racine du dossier extrait. Le premier lancement peut nécessiter Internet. L’outil retrouve le fichier privé `rc_pairing_local.hpp` dans cet ordre.

1. Chemin mémorisé sous `%LOCALAPPDATA%\Rustler-G29`.
2. Dossier désigné par `RC_PAIRING_DIR`.
3. Dossier `%USERPROFILE%\RC-local`.
4. Sélection manuelle dans une fenêtre.

**Réutilise le fichier d’origine.** Les adresses MAC ne suffisent pas à recréer les clés. Conserve une copie privée hors du dépôt. Garde le fichier, les sauvegardes et les journaux sur ton PC.

Une fois les ports mémorisés, Entrée conserve le profil XL-5 existant, `P` relance leur détection et `M` permet de changer de profil. Le choix logiciel doit correspondre au réglage physique du XL-5. Confirme par `FLASH` quand l’outil le demande. Attends la relecture des deux cartes.

Le programme vérifie les identités, la taille des mémoires, la table de partitions de la station et les empreintes des programmes présents. Il ne remplace que les zones nécessaires. Après migration de la station vers la V11, le D1 compatible des kits V10 et V10.1 reste en place, y compris lors d’un changement Sport/Race. Les empreintes reconnues figurent dans [installation.py](../installation.py). Les sauvegardes dans `%LOCALAPPDATA%\Rustler-G29\Sauvegardes` excluent les secteurs d’appairage. Conserve également le fichier privé.

## Passage du banc V5.2 au kit autonome

Lance `G29.cmd` sur le PC utilisé pour la V5.2, avec le fichier d’appairage d’origine. La version V5.2 mettait à jour le D1 seul. La station gardait le programme V5. Chaque démarrage nécessitait alors que le PC charge la paire par USB. **La mise à jour vers la V11 se fait directement.**

1. Vérifie que le lanceur affiche `Banc V5.2 reconnu`. Les programmes identifiés sont le D1 V5.2 et la S3 V5.
2. Choisis le profil réellement sélectionné sur le XL-5. Le choix 1 correspond à Sport avec les palettes, le choix 2 à Race sans marche arrière. Le lanceur ne modifie pas le variateur.
3. Vérifie le résumé et tape `FLASH`. Laisse les deux câbles USB branchés pendant les écritures et les relectures. Le message final `Station S3 V11 et D1 vérifiés` est normal.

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

Indique les deux ports du Gestionnaire de périphériques. Vérifie que chaque commande `flash-id` indique **16MB**. Relève les deux adresses MAC, en conservant l’ordre station puis voiture.

```powershell
$s3 = Read-Host 'Port USB-UART de la station'
$d1 = Read-Host 'Port USB du D1'
if ($s3 -eq $d1) { throw 'Les ports doivent être distincts' }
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

Les images contiennent leurs paramètres de flash, DIO à 80 MHz pour la station et DIO à 40 MHz pour le D1. L’image `S3-init.bin` regroupe le chargeur à `0x0` et la table à `0x8000`. Elle sert uniquement sur une station vierge. L’application de la station commence à `0x10000`. L’image D1 inclut son propre chargeur.

```powershell
& $py -m esptool --chip esp32s3 --port $s3 write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 .\images\S3-init.bin 0x10000 .\images\S3.bin
```

Attends la confirmation de cette première écriture avant de poursuivre.

```powershell
& $py -m esptool --chip esp8266 --port $d1 write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 .\images\D1.bin
```

Les images ne contiennent aucune clé personnelle. Tant que la paire manque, les cartes peuvent indiquer `ERROR PAIR/RADIO`.

### 4. Enregistrer la paire

Lance `.\G29.cmd` depuis la racine et suis les indications de détection. Les programmes sont désormais reconnus. Le lanceur demande le profil du variateur, **1 pour Sport** ou **2 pour Race**, puis la confirmation `FLASH`. Il vérifie et écrit l’appairage sur les deux cartes.

Les deux exemplaires du même enregistrement `RC6PAIR1` sont conservés en clair en flash. Le D1 utilise le secteur à `0x48000`. La S3 utilise les 4 derniers Kio de sa partition `factory`, à `0x186000` avec la table fournie. Ces emplacements sont gérés par le lanceur.

Au redémarrage, les journaux peuvent afficher `RC8 S3 PAIRED` et `RC7 D1 PAIRED`. Ces préfixes historiques sont normaux. La validation de la liaison radio et de la conduite se fait ensuite sur le [banc sans traction](../README.md). Tu peux consulter les commandes [esptool pour ESP32-S3](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html) et [pour ESP8266](https://docs.espressif.com/projects/esptool/en/latest/esp8266/esptool/basic-commands.html).
