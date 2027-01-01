# Banc de réactivité du retour de force

Ce banc C++ mesure le délai entre le premier échantillon IMU affecté et la première commande que la station peut proposer au pilote USB. Le code exécuté est celui des firmwares fournis, de la lecture des paires FIFO jusqu’à `timed_packet`, avec une télémétrie livrée instantanément et un G29 simulé. Le résultat ne mesure ni le couple ni la latence mécanique au volant.

## Reproduire

Sous Linux ou WSL avec Bash, g++ C++17 et UBSan, lancer depuis la racine du dépôt.

```bash
bash tests/reactivite/run.sh
```

Le script crée `build-reactivite/summary.txt` et `build-reactivite/details.csv` à la racine du dépôt. La variable `OUT` permet de changer le dossier de résultats. L’accès à la méthode interne `Driver::consume` se fait dans une copie temporaire. Le test ne flashe rien.

## Protocole

Le D1 étalonne ses capteurs à plat, puis reçoit des mesures synthétiques à 208 Hz. Le G29 simule R3, l’armement puis un aller-retour du volant qui active P3. Il reste ensuite au centre. Gain 30 %, recentrage 20 %, amortissement 0 %. Le paramètre `pct` règle ensemble les trois effets latéral, lacet et route.

Les deux sens sont testés. Les phases de télémétrie et de calcul sont balayées par pas de 1 ms. Il y a 50 combinaisons par sens (10 phases de télémétrie et 5 phases de calcul). À temps égal, l’IMU précède la télémétrie puis le calcul. Le banc suppose des trames fraîches, sans pertes. Les délais de détection du capteur, de lecture I²C, de transport ESP-NOW, d’envoi USB et de réponse mécanique restent à mesurer sur le matériel.

## Résultats à 20 % par effet

Ce test utilise un signal progressif et un réglage à 20 % par effet. La montée accélérée de la V11 agit quand la consigne augmente suffisamment vite.

Les valeurs indiquent les médianes de toutes les phases dans les deux sens. Le clip est la limite numérique de la commande de ressort, entre 0 et 255. Le seuil de 26 correspond au premier cran à au moins 10 % de la pleine échelle. La pente K et la cible du ressort contribuent aussi au ressenti.

| Mouvement | Premier clip V11 | Clip ≥ 26 V11 | Clip à 100 ms V11 |
|---|---:|---:|---:|
| Roulis à 90°/s jusqu’à 9,1° | 11,5 ms | 29 ms | 76 |
| Latéral à 2 m/s² | 36,5 ms | 46,5 ms | 76 |
| Lacet à 45°/s | 36,5 ms | 56,5 ms | 48 |

Le test vérifie les changements de signe attendus pendant l’inversion de roulis et les oscillations imposées à 2 et 4 Hz, le retour à plat sans poussée inverse et l’absence de consigne au repos ou sous un faible bruit synthétique. Le volant simulé reste fixe pendant ces essais. Il faudra vérifier sur le G29 les éventuelles oscillations quand le volant est libre de bouger.

Chaque triplet du résumé donne minimum, médiane et maximum. `first` indique le premier clip non nul, `k1` le premier avec K ≥ 1 et `ten` le premier clip ≥ 26. Les temps sont en millisecondes. `at50` et `at100` donnent le dernier clip disponible à ces instants, signé dans le sens attendu. `opp` et `opp10` repèrent le sens inverse depuis le début de l’essai. Le roulis franchit zéro à 495,2 ms. Dans le CSV, 9999 indique un seuil jamais atteint.

## Essais complets de la V11

Pour retrouver les délais moyens et le 95e centile du dépôt, lance depuis sa racine la commande suivante avec Python 3 disponible.

```bash
sh tests/radio.sh latence
```

Le test fait varier la phase de disponibilité d’un rapport par rapport à la station et aux impulsions D6 et D7. Le banc de roulis part du début du mouvement imposé. Il inclut la cadence du capteur et les créneaux libres du D1. Il simule P3 actif, gain 30 %, recentrage 20 %, latéral 100 %, autres effets à zéro. Le roulis passe de 0 à 10° à 100°/s. Les délais radio matériels, l’envoi USB et la mécanique ne sont pas simulés.

Pour rejouer les essais radio, les tests de freinage bref, les gestes du CYD et les butées aux deux cadences de calcul, lance les deux commandes ci-dessous.

```bash
sh tests/radio.sh
sh tests/radio.sh slow
```
