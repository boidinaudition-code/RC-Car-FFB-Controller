# DEV-07 — G29_FFB_DRIVE_V5_1

Ce profil de banc isolé permet de chercher le premier mouvement du G29 en force constante. La demande opérateur de monter progressivement à 30 % concerne exclusivement cette variante activée à la compilation. Les plafonds du profil de conduite et de la [V5](g29-ffb-drive-v5.md) restent inchangés. Aucun ARM, aucune commande de la voiture, aucune modification du CYD. Le G29 natif visé porte les identifiants 046D:C24F et la révision 6401.

## Récupérer le dernier essai avant le flash

1. Relâcher Espace et sauvegarder une capture de la fenêtre complète avec le résultat et le graphique. Si le STOP est incertain, couper immédiatement le 24 V. Ne pas relancer une préparation.
2. Fermer le panneau et Miniterm. Laisser la S3 sur COM6. Depuis PowerShell ESP-IDF 5.4.2, récupérer la branche puis lire la station.

```powershell
Set-Location "$HOME\RC-Car-FFB-Controller"
git fetch origin
if ($LASTEXITCODE) { throw "Échec de la récupération" }
git switch dev/DEV-07-g29-ffb-drive-v5-1
if ($LASTEXITCODE) { throw "Vérifier la branche et les modifications locales" }
git pull --ff-only origin dev/DEV-07-g29-ffb-drive-v5-1
if ($LASTEXITCODE) { throw "Mise à jour interrompue" }
python tools/g29_last.py --port COM6
```

Partager la ligne JSON. Le script ne demande que `sv_status`. Le résultat en mémoire peut avoir disparu si la carte a redémarré, y compris à l'ouverture du port. La capture reste alors utile. L'ancien panneau V5 n'écrivait aucun fichier.

## Compiler et flasher la S3

Base fixée, voiture hors tension, traction déconnectée. Débrancher le 24 V et l'USB du volant avant de flasher. Garder la S3 sur COM6. Utiliser un dossier de compilation dédié. Le flash normal conserve la NVS.

```powershell
Set-Location "$HOME\RC-Car-FFB-Controller\firmware\station-s3"
idf.py -B build-drive-v51 -D SDKCONFIG=build-drive-v51/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_DRIVE_V5_1=ON -p COM6 build flash
if ($LASTEXITCODE) { throw "Compilation ou flash interrompu" }
python ..\..\tools\g29_drive.py --port COM6
```

Le panneau Windows requiert Tk et pyserial. Laisser Miniterm fermé. Le panneau reconnaît aussi le profil V5, qui garde les niveaux bruts 1 à 6. Vérifier la mention **V5.1** et les boutons en pourcentage avant de poursuivre.

## Chercher le seuil de démarrage

1. Jante libre et interrupteur physique du 24 V accessible, reconnecter le G29 et attendre la fin de l'autocalibration. CYD sur Conduite, pédales et boutons relâchés, paramètres enregistrés. Cliquer sur **Lire USB** puis **État**. Attendre Santé 1 et STOP USB 1. Acquitter uniquement un défaut identifié de démarrage ou de reconnexion. Relire l'état et vérifier Défaut none. Cliquer sur **Activer direction** et **Position**.
2. Cliquer sur **Tester le clavier sans force**. À l'invite, maintenir Espace 1,5 s puis relâcher. Une nouvelle session USB impose de refaire cette étape.
3. Choisir **7,5 %** pour dépasser le niveau 6 de la V5. Cliquer sur **Vérifier gauche / droite / centre**. Suivre les trois indications, chacune pendant 5 s au maximum. Une fois revenu au centre, dégager la jante et attendre Prêt. La fenêtre dure 30 s.
4. Cliquer sur **Force +**. À l'invite, maintenir Espace dans la fenêtre active pendant environ 2,5 s si la jante reste immobile. Relâcher dès le premier mouvement. La montée prend 2 s après le début de l'effet. Ne pas retenir la jante. Une excursion supérieure à 180 points bruts depuis l'origine en force constante déclenche une demande de STOP.
5. Attendre le bilan et vérifier le STOP. Utiliser **Copier le bilan** et indiquer si un mouvement ou un bruit est apparu. Le fichier de la session se trouve dans `ffb-logs` sous le répertoire de lancement, avec une ligne JSON par essai. Les jetons et le flux série brut sont exclus.
6. Si le volant est resté immobile et que le bilan est normal, sélectionner manuellement le palier suivant du même effet et refaire les étapes 3 à 5. S'arrêter au premier mouvement. En cas de force persistante, oscillation, comportement inattendu, perte du panneau ou STOP incertain, couper immédiatement le 24 V. Débrancher ensuite l'USB du G29. Identifier la cause avant de repartir sur une session neuve.

## Ce que signifient les pourcentages

Le réglage est un plafond de commande numérique. Il ne donne ni la puissance électrique, ni le couple à la jante. En force constante, le code neutre est 128. L'écart au neutre est arrondi vers le bas pour respecter le plafond choisi. Le signe correspond au protocole. Le sens mécanique se vérifie sur le volant.

| Sélection | Écart maximal sur 127 en Force + ou − | Limite CLIP sur 255 en ressort |
|---|---:|---:|
| 2,5 % | 3 | 6 |
| 5 % | 6 | 12 |
| 7,5 % | 9 | 19 |
| 10 % | 12 | 25 |
| 12,5 % | 15 | 31 |
| 15 % | 19 | 38 |
| 17,5 % | 22 | 44 |
| 20 % | 25 | 51 |
| 22,5 % | 28 | 57 |
| 25 % | 31 | 63 |
| 27,5 % | 34 | 70 |
| 30 % | 38 | 76 |

Le ressort dépend de l'écart à sa cible. Même à 30 %, un ressort centré peut ne produire aucune force au centre. La V5.1 ajuste également sa pente K de 8 à 15 selon le plafond et l’avancement de la rampe. Au-delà de 20 %, la pente maximale reste à 15 et seule la limite CLIP augmente. Utiliser Force + pour comparer les paliers.

## Contrôles et limites

- La sélection initiale est de 5 %. Les trois premiers paliers sont accessibles. Un essai complet au plafond actuellement disponible autorise un seul palier supplémentaire pour cet effet et ce signe. La sélection ne monte jamais toute seule. Redémarrage, nouvelle session USB ou changement du centre de référence réinitialisent la progression.
- La S3 contrôle le plafond à la console, à la demande puis à l'envoi USB. Le panneau confirme le relâchement volontaire par un événement clavier et l'état physique de la touche. L'autorisation suivante exige notamment le pic acquitté, un STOP 13 puis F5 acquitté dans les 40 ms de sa demande et l'observation des rapports pendant 200 ms. Échap, le bouton STOP, un abandon ou une perte du maintien ne valident aucun palier.
- Les limites de la V5 sur la durée de maintien (5 s), le silence de la console (250 ms), le contrôle du capteur et les watchdogs restent en place. Le 24 V n'est pas mesuré. Une position plausible peut rester figée après une coupure. Un accusé USB atteste un transfert. Aucun délai d'arrêt du couple n'est garanti si la S3 ou le bus se bloque.
- Le bilan contient le plafond demandé en millièmes (`requested_permille`), le pic numérique acquitté (`peak`, `peak_permille`), le nombre d'actualisations, les écarts bruts et les délais de STOP depuis PLAY. `limits` donne les plafonds en millièmes dans l'ordre ressort, ressort décalé, Force +, Force −. Si aucun mouvement n'apparaît avec des valeurs cohérentes, comparer les transferts OUT à ceux d'un effet PC connu avant toute autre modification du plafond.
- Les tests du transport, de la console et du panneau utilisent des doubles. La compilation et ces tests ne qualifient ni le couple ni l'arrêt physique.
