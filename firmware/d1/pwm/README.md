# Rustler · D1 Mini Pro — mesure du PWM RC à vide

**Banc de mesure uniquement.** Les images de test produisent de vraies impulsions sur les GPIO. Elles ne pilotent pas la voiture. Aucun armement, étalonnage, mode de conduite, service actionnant, ESP-NOW, G29 ou acquisition IMU. Le firmware DEV-18 installé reste inchangé tant que tu ne programmes rien. Les profils historiques `banc` et `radio` du fichier `platformio.ini` gardent D6 et D7 en entrée ; le `README.md` à la racine les décrit.

## Préparation du banc

Hors tension, isoler le D1 du faisceau de puissance. **Débrancher la batterie, le MP1584EN et toute alimentation 5 V externe, le servo et le XL-5 (signaux et BEC compris).** Ne pas les raccorder pour ces essais. D1 alimenté par USB seul. Conserver le vrai contact sec normalement fermé entre D5/GPIO14 et GND, sans pont. Pour les profils `pwm_scope_*`, ne relier à D6/GPIO12 et D7/GPIO13 que les entrées haute impédance d'un instrument compatible 3,3 V, référencé au GND du D1. Ne jamais injecter de tension dans les GPIO.

## Compilation et tests, sans écriture sur la carte

Décompresser dans un répertoire neuf en dehors de DEV18. Depuis la racine du projet D1, utiliser Python 3, g++ avec C++17 et UBSan pour les tests Linux, PlatformIO Core 6.1.18 dans un environnement isolé d'ESP-IDF pour les images. Aucun fichier d'appairage nécessaire.

```sh
python3 pwm/tests/run.py
pio run -c platformio.pwm.ini -e pwm_scope_d6 -e pwm_scope_d7 -e pwm_loop_d6
python3 tools/controle_image.py .pio/build/pwm_loop_d6/firmware.bin
python3 tools/controle_image.py .pio/build/pwm_scope_d6/firmware.bin
python3 tools/controle_image.py .pio/build/pwm_scope_d7/firmware.bin
```

La compilation cible `d1_mini_pro`, Arduino ESP8266, CPU 80 MHz, flash 16 Mo DIO 40 MHz. Le contrôle porte sur l'image combinée et la fin arrondie par secteurs : ne jamais empiéter sur le premier secteur réservé `0x49000`. Ces commandes n'installent rien sur la carte. Toute programmation éventuelle nécessite un accord distinct, l'identification du D1, une sauvegarde vérifiée et un contrôle de relecture ; pas d'effacement global.

## Autotest numérique `pwm_loop_d6` uniquement

**Aucune liaison D6–D7 sur les images `pwm_scope_*` : ce sont deux sorties.** Programmer broches libres, D5 en place, contact fermé, alimentation USB seule. Vérifier la relecture et observer à 115200 8N1 une nouvelle ligne `PWM LOOP RXFIX D6 OUT D7 IN READY`. Ce profil contrôle le registre d’activation des sorties : D6 sortie basse au repos, D7 entrée avec rappel interne haut (donc haute sans résistance). Aucune impulsion automatique. Ni `PWM LOCK` ni un ancien `READY` ne donnent le feu vert.

Après cette vérification seulement, débrancher l’USB et relier **D6 — 1 kΩ en série — D7** sur la même carte. Aucun autre raccord sur cette liaison, aucun pont direct. Rebrancher l’USB seul. Attendre la confirmation du montage et une nouvelle bannière LOOP avant chaque test. Retirer la résistance hors tension avant tout changement de firmware.

Mêmes règles UART que ci-dessous pour D6 : un seul `SCOPE REF`, `SCOPE LOW` ou `SCOPE TOP` par démarrage (LF ou CRLF, sans retransmission). D7 doit être basse au départ. Pendant la rafale, dix fronts alternés sont attendus sur D7, avec contrôle du niveau, de l’ordre et des temps. Une anomalie détectée, un STOP ou un retour manquant verrouille le banc. Après le dernier front, garder une fenêtre de contrôle jusqu’à 1 ms après la fin nominale de l’impulsion. En cas de succès, `PWM LOOP W=… P=…` donne les cinq largeurs et quatre périodes observées en µs arrondies, puis `PWM DONE`. Fenêtres de cohérence avant arrondi : consigne ±25 µs et 20 000 ±300 µs. Fréquence en Hz = 1 000 000 / période en µs.

Les horodatages proviennent des interruptions D7, avec la même horloge que le générateur. Les latences et les fronts trop courts ou fusionnés peuvent fausser ou limiter cette mesure relative. Elle ne qualifie ni l’amplitude, ni les transitoires au démarrage, ni les actionneurs et ne remplace pas un instrument indépendant.

En cas de défaut, relever la ligne complète `PWM LOCK <CAUSE>`. D6 est inhibée avant l’écriture et seule la boucle imprime la première cause enregistrée, même si le tampon TX est plein au moment du défaut. `D5_STOP` signale le contact ; `D7_*` le retour (dont `D7_GPIO_MODE`, incohérence de direction D6/D7) ; `TIMING_*` la génération ; `UART_*` la liaison ou la commande.

Sur `pwm_loop_d6` uniquement, si un octet arrive entre la fin du drain et `rxEmpty()`, il reste en file jusqu’à la passe suivante, sans impulsion ni remise à zéro de la fraîcheur. Cela ne vaut qu’après la bannière, tant qu’un premier octet ou la suite d’une ligne avant LF est attendu et que le budget de lecture n’est pas épuisé. Un octet encore en file après épuisement du budget, ou arrivé dans cet intervalle après LF, verrouille toujours avec `UART_RX_AFTER_DRAIN`, même à l’échéance du silence. Le délai de 10 ms commence à la lecture du LF ; la limite stricte de 250 ms reste comptée depuis la dernière observation vide avant le premier octet. Le test hôte injecte le LF à +1,4 ms et vérifie les cinq impulsions suivies de `PWM DONE` ; il ne valide pas le correctif sur carte.

Une fois les 10 ms écoulées, LOOP recontrôle RX avant de consommer le permis. Avant chacun des cinq fronts montants, `rise` (contexte boucle, jamais ISR) masque les interruptions ordinaires et contrôle le tampon et les indicateurs d’erreur Arduino, le compteur FIFO `U0S` et les drapeaux bruts `U0IR` (débordement, trame, parité, break, timeout RX). L’ISR UART peut transférer des octets et effacer des drapeaux avant cette section : les indicateurs Arduino couvrent ce qu’elle a mémorisé, les registres couvrent ce qui reste visible si l’ISR est retardée. Le contrôle ne lit aucun octet et ne rafraîchit pas l’ordre. Juste avant la montée, LOOP revérifie D5 (niveau et front en attente), la direction D6/D7 et le retour D7 (niveau bas, aucun front en attente, captures précédentes complètes).

Le contrat UART d’origine (`042cb6d`, `firmware/d1/pwm/README.md`, ligne 39) exige la réception complète et les 10 ms de silence strictement avant 250 ms, depuis la dernière observation vide avant le premier octet. Il ne garantit pas l’instant du front physique si le CPU s’arrête de façon asynchrone.

En plus de ce contrat, au premier front seulement, LOOP conserve l’échantillon après les contrôles RX et le refus dès 249 750 µs : les 250 µs de réserve reprennent la marge de retard du front (`riseSlack`), pas une latence maximale mesurée. Après les autres gardes, une nouvelle lecture indépendante de l’horloge, juste avant `GPOS`, rejette à partir de 250 000 µs sans front ni armement Timer1. Une autre lecture, juste après `GPOS` et avant l’armement Timer1, force immédiatement D6 à l’état bas si elle constate l’expiration et mémorise `UART_TIMEOUT` : aucun armement, aucun nouveau front et aucun `PWM DONE`. La réserve et la fenêtre ne sont pas décalées ; les fronts suivants ne renouvellent pas le permis de fraîcheur.

Chaque registre n’est valable qu’à son propre instant de lecture : un octet en cours de réception, un drapeau RX ou un changement D5/D7 visible après la dernière lecture correspondante peut échapper à la décision du front imminent. D5 est revérifié après la montée sur le chemin armé. Si le CPU reprend après une pause entre le dernier échantillon avant `GPOS` et l’écriture, un front brut peut déjà avoir eu lieu : la garde suivante l’inhibe si elle constate l’expiration, mais ne peut pas l’effacer. Une NMI peut retarder la coupure et un CPU figé ne peut pas l’exécuter ; ni `GPOS`, ni la décision de fraîcheur, ni l’armement Timer1 ne sont atomiques ensemble. Ces protections logicielles ne valent que pour ce banc alimenté par USB, sans aucun actionneur ; elles ne constituent pas un interverrouillage matériel.

Les régressions hôtes vérifient l’absence du front visé et d’armement Timer1, le diagnostic et l’absence de reprise : octet ou indicateur logiciel tardif, FIFO, drapeaux bruts sans livraison ISR et anomalies D5/D7 aux fronts 2 à 5. Au premier front elles vérifient l’acceptation à 249 749 µs, le refus à 249 750 µs et le passage de 249 999 à 250 000 µs après l’échantillon. Une pause de 251 µs injectée à 249 749 µs après `CCOUNT` ne donne aucun front ; la même pause injectée après la dernière lecture avant `GPOS` donne un front brut suivi de la coupure, sans armement, autre front ni `PWM DONE`. Le temps de coupure du modèle n’est pas une mesure physique. Les profils scope gardent leur comportement.

## Mesure externe sur `pwm_scope_d6` ou `pwm_scope_d7` uniquement

1. Capturer les deux voies dès la mise sous tension et au reset. Après initialisation, les deux sorties doivent rester basses sans ordre. Au démarrage, contact ouvert ou fil coupé : attendre `PWM LOCK` et aucune impulsion commandée, même après refermeture.
2. Pour un essai sans défaut, démarrer contact fermé. Console USB 115200 bauds, 8N1. Attendre **une nouvelle** ligne `PWM SCOPE D6 READY` ou `PWM SCOPE D7 READY` après au moins 30 ms de fermeture observée. Sans cette ligne, ne rien envoyer. Désactiver toute retransmission automatique du terminal.
3. Envoyer **une seule ligne complète**, en une fois, terminée par LF ou CRLF, sans espace supplémentaire. Le firmware attend 10 ms de silence après la fin de ligne ; l'ensemble doit prendre moins de 250 ms depuis le premier octet. Par prudence, le délai est compté depuis la dernière observation du tampon vide avant ce premier octet, pas depuis sa lecture. Ne pas saisir caractère par caractère.

| Image choisie à la compilation | Ordre exact | Durée haute nominale | Autre sortie |
|---|---|---:|---|
| `pwm_scope_d6` | `SCOPE LOW` | 1 450 µs | D7 basse |
| `pwm_scope_d6` | `SCOPE REF` | 1 500 µs | D7 basse |
| `pwm_scope_d6` | `SCOPE TOP` | 1 550 µs | D7 basse |
| `pwm_scope_d7` | `SCOPE REF` uniquement | 1 500 µs | D6 basse |

4. Vérifier **cinq impulsions** espacées nominalement de 20 ms entre fronts montants (50 Hz), puis retour au niveau bas, `PWM DONE` et aucune répétition. Noter largeurs, périodes, niveaux, dispersion et tout front parasite. Un analyseur logique vérifie les temps ; un oscilloscope permet aussi de vérifier les tensions. La valeur de 1 500 µs est une référence de mesure, **pas** une preuve de centrage du servo ou de neutre du XL-5.
5. Lors d'un essai distinct, ouvrir D5 pendant la rafale. Vérifier la chute des sorties et l'absence de nouvelle impulsion après refermeture. Relever le délai effectif. Un STOP peut tronquer une impulsion. Refaire une capture au reset pendant la rafale : aucun ordre ne doit être rejoué par le firmware. Tout écart impose d'arrêter la qualification.

Une seule rafale par démarrage. Défaut du contact, erreur série détectée, ordre invalide, octet supplémentaire ou défaut temporel détecté : inhibition mémorisée (`PWM LOCK`). Corriger le défaut avant tout nouvel essai. Après `DONE` ou `LOCK`, un nouveau démarrage, une nouvelle qualification du contact et un nouvel ordre explicite sont nécessaires.

## Architecture et limites

`pwm/src/pulses.cpp` cadence les fronts montants depuis la boucle, sans rattrapage ; Timer1 en mode monocoup ne peut que terminer une impulsion. Le contact D5 est surveillé par interruption et par lecture directe. La logique de réception est dans `pwm/include/permit.hpp`. Le pilote accepte deux voies décalées en test natif ; `pwm/src/main.cpp` n'en autorise qu'une par image. Ne pas partager Timer1 avec Servo, tone ou analogWrite.

Les tests hôtes simulent horloge, GPIO, UART et interruptions en exécutant le code de production. Ils ne mesurent ni la gigue réelle, ni les transitoires avant `setup()`, ni les effets d'une interruption retardée ou bloquée sur le matériel. L'inhibition logicielle ne crée pas une coupure indépendante de traction. Un niveau bas n'est pas une impulsion de neutre. Avant toute future commande d'actionneur, il reste à qualifier les niveaux électriques, l'inhibition matérielle au démarrage et sur défaut, les limites mécaniques, le neutre réel, la coupure de puissance et le comportement avec radio et perte de liaison.
