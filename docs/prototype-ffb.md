# Retour de force du prototype G29

La S3 de la station pilote un seul ressort symétrique centré sur le zéro calibré. Les accélérations et le lacet transmis par la voiture modulent le rappel. Seule la composante qui ramène le volant au centre est conservée. Le profil de conduite exclut les forces constantes, le ressort décalé, les impulsions et les commandes de banc par le terminal.

**Le prototype démarre sans effet demandé, même si le FFB est qualifié.** Au branchement, le G29 peut lancer sa calibration matérielle et présenter un rappel avant que la S3 prenne la main. Dégager le volant et garder la coupure physique 24 V accessible.

## Compilation de la station

Dans le PowerShell ESP-IDF 5.4.2, à la racine du dépôt, après l’appairage des deux S3, utiliser le port de la station. Pour tout flash, débrancher le moteur de traction, le servo et le 24 V du G29. Fermer les terminaux qui occupent le port.

La commande suivante installe l’image avec sortie de force verrouillée et boutons à vérifier.

```powershell
python tools/rc_prototype.py --only station --station-port COM6 --bench-isolated --build --flash
```

Après vérification physique des commandes du G29, des calibrations et de la procédure d’arrêt, la variante qualifiée se compile séparément. Les deux options de qualification attestent ces essais manuels. Les tests natifs et les ACK USB ne les remplacent pas.

```powershell
python tools/rc_prototype.py --only station --station-port COM6 --bench-isolated --controls-qualified --ffb-qualified --build --flash
```

Pour rouler sans FFB avec les contrôles vérifiés, omettre uniquement `--ffb-qualified`. L’outil sélectionne `RC_PROTOTYPE` et crée une configuration distincte pour chaque variante. L’initialisation USB est commune aux variantes. Laisser les modes de banc et les sondes de watchdog désactivés.

## Utilisation

1. Vérifier la station, la voiture, le CYD et les calibrations avec la traction débranchée. Contrôler physiquement l’affectation des boutons avec la sortie de force verrouillée avant de la déclarer qualifiée. Les indices bruts attendus sont PS 24, Share 8, Options 9, Carré 1 et R3 10.
2. Après la calibration automatique du G29, vérifier la direction au CYD. Sur la page Conduite, station et voiture désarmées et liaison saine, tourner le volant d’environ 15° d’un côté, revenir au centre et relâcher les pédales. Deux rapports distincts doivent montrer une excursion hors de la zone neutre et un retour au neutre avec au moins 400 unités brutes de variation. Le geste est utilisable pendant 30 s.
3. Pour autoriser le rappel pendant cette session, maintenir R3 seul au moins une seconde puis relâcher. Pour rouler sans rappel, passer cette étape.
4. Après le neutre de 500 ms, maintenir Options seul une seconde. L’effet reste interdit tant que l’armement de la voiture et de la station n’est pas confirmé. Le premier mouvement après confirmation permet le rappel.
5. Carré coupe le FFB pour le reste de la session. Share désarme. PS demande le STOP. En cas de force inattendue, utiliser la coupure physique 24 V. Pour autoriser à nouveau le FFB, revenir à l’état désarmé et refaire la procédure. Une perte de liaison, une reconnexion ou un redémarrage ne relance aucun effet.

## Limites et vérifications

- Le G29 identifié au banc est `046D:C24F`, révision `6401`, interface 0, IN `81` de 16 octets, OUT `01` de 64 octets. L’identification seule ne suffit pas à autoriser la conduite. À chaque nouvelle connexion native, la tâche USB doit confirmer les sept transferts d’initialisation, dans l’ordre `13 F5 23 43 83 F8/81/84/03 0D`. Ils arrêtent les quatre emplacements, désactivent le rappel par défaut, règlent la plage matérielle à 900° et sélectionnent le mode normal. La plage utile de conduite est calculée séparément à partir des deux demi-courses calibrées.
- La cible du [modèle de force](force-feedback.md) est une mise à jour toutes les 10 ms. La direction du modèle est positive à gauche alors que la mesure brute du G29 augmente à droite. Les deux signes sont vérifiés avant de transmettre le ressort. Le centre utilise une zone silencieuse de 32 unités brutes de chaque côté.
- Le plafond initial est de 50 millièmes de la commande numérique. Même à 100 % du réglage utilisateur, l’écrêtage USB ne dépasse pas 12 sur 255. Le CYD rapporte la consigne bornée, sans mesure du couple mécanique. Le seuil de perception observé sur le banc peut dépasser ce plafond. La puissance du [banc V5.3](g29-ffb-drive-v5-3.md) reste propre à ce firmware de banc.
- Le G29 peut répondre avec une valeur figée quand son alimentation moteur est coupée. La S3 attend un mouvement de 8 unités brutes après armement et interdit toute hausse après 250 ms sans variation suffisante. Ces contrôles ne permettent pas de déterminer la présence du 24 V.
- La tâche USB ne conserve que la dernière consigne. Elle vérifie son autorisation, son époque USB, l’état des boutons et la fraîcheur des données. Elle demande STOP sur expiration à 40 ms pour la consigne ou la position et à 150 ms pour la réception télémétrique. Le modèle rejette un âge IMU déclaré de 30 ms ou plus et un intervalle de calcul supérieur à 30 ms. La cadence nominale de rafraîchissement du ressort est de 20 ms, avec priorité aux réductions et à l’arrêt.
- En sortie de session, seul l’arrêt du ressort et du rappel par défaut est commandé. Un échec de transfert verrouille la sortie jusqu’au redémarrage. La station surveille la progression USB. Un reset de la S3 ou un acquittement USB ne garantit ni l’extinction du moteur, ni son délai. La validation sur matériel doit inclure déconnexion, délais, sens du rappel et arrêt physique, traction isolée.

Les tests natifs `prototype_ffb_0` et `prototype_ffb_1` rejouent le pilote de la S3 sur USB simulé avec le vrai modèle C++. Ils couvrent l’initialisation, la reconnexion, les autorisations, les deux sens, le signal IMU, la position figée, les délais et les erreurs de transfert.
