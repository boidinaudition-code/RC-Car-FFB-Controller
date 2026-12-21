# Volant et tableau de bord du prototype

Le CYD reste un écran. Les boutons du G29 pilotent la station. Les essais de calibration s'effectuent **moteur de traction physiquement débranché**, roues dégagées et voiture stable. Couper l'alimentation de la voiture avant de modifier le câblage. Garder le servo hors tension pendant les manipulations et laisser le volant libre pendant son cycle automatique. La calibration de l'IMU ne commande aucun mouvement.

## Navigation

| Action | Commande du G29 |
| --- | --- |
| Changer de page | Flèche gauche ou droite |
| Choisir une ligne | Flèche haut ou bas |
| Entrer ou confirmer | Croix ou appui central sur la molette |
| Modifier une valeur | Tourner la molette ou utiliser les flèches |
| Annuler ou quitter | Rond |
| Revenir à Conduite | Triangle |
| Demander l'arrêt prioritaire | PS |
| Désarmer | Share |
| Couper le retour de force | Carré |

Ce mappage doit être vérifié physiquement sur le volant utilisé avant d'autoriser la conduite. Depuis Conduite, une pression sur la flèche gauche ouvre Système. Relâcher le bouton entre les validations. Les commandes de réglage et de calibration restent bloquées pendant l'armement et la conduite.

## Volant et pédales

Garder le 24 V du G29 présent pour mesurer l'angle. Après une coupure, la dernière position USB peut rester figée. Laisser finir l'initialisation du volant, puis le remettre physiquement droit.

La station relit les calibrations locales existantes. Sur mémoire vierge, terminer les deux assistants au cours de la même connexion USB. La première calibration reste alors en RAM jusqu'à la confirmation de la seconde. Une modification de réglage seule ne suffit pas pour initialiser le dossier.

1. Ouvrir **Système > Calibration volant**. Pédales relâchées, confirmer successivement le centre, la butée gauche, la butée droite et le retour au centre, puis confirmer l'enregistrement. Ne pas forcer sur les butées.
2. Ouvrir **Calibration pédales**. Confirmer les trois pédales relâchées, l'accélérateur seul à fond, le frein seul à fond et les pédales relâchées, puis confirmer l'enregistrement.
3. À chaque mesure, maintenir la position au moins une demi-seconde avant de valider. Si la position n'est pas stable ou hors plage, recommencer la même mesure. Attendre la fin de l'écriture avant de couper l'alimentation.

## Calibration de la voiture

La station et la voiture doivent avoir établi la liaison. Les angles et pédales doivent rester au neutre au moins 500 ms. Garder les mains loin des pédales et ne pas tourner le volant pendant l'assistant. Fixer l'IMU dans son orientation définitive, vérifier l'alimentation et dégager le câblage. L'orientation mécanique configurée doit correspondre au montage.

Dans **Système**, descendre de deux lignes puis valider **Calibration IMU**. À chaque étape, une nouvelle pression sur Croix lance la mesure. Attendre la fin de la barre avant de changer de position. Une étape refusée indique la cause et peut être relancée si l'écran affiche « À REFAIRE ».

| Étape | Position ou action |
| --- | --- |
| 1 | Vérifier le moteur débranché, les roues dégagées et la stabilité. Confirmer l'isolation en appuyant de nouveau sur Croix. |
| 2 | À plat, roues en bas, immobile 3 s. |
| 3 | Retournée, roues en haut, immobile 3 s. |
| 4 | Nez vers le haut, immobile 3 s. |
| 5 | Nez vers le bas, immobile 3 s. |
| 6 | Côté droit en bas, immobile 3 s. |
| 7 | Côté gauche en bas, immobile 3 s. |
| 8 | À plat, immobile 6 s pour l'estimation et la vérification du gyroscope. |
| 9 | À plat, attendre le signal de rotation à 50 %. Tourner la voiture d'environ 45° vers la gauche sur le plan horizontal en une seconde, puis rester immobile 3 s sans revenir en arrière. |
| 10 | Confirmer l'enregistrement, attendre la relecture et la révision affichée. Remettre à plat et quitter par Croix. |

**En cas d'interruption**, un résultat inconnu peut correspondre à une écriture déjà terminée. Quitter par Rond, attendre une nouvelle liaison et revenir à l'étape 1. Une pression sur la flèche haut consulte la validité et la révision en mémoire sans démarrer de capture. Ce résultat décrit la calibration actuelle. Il ne prouve pas qu'une sauvegarde précédente a abouti.

Après la sauvegarde, garder la voiture à plat et immobile environ quatre secondes pour initialiser les filtres. Voir [le montage et le profil IMU](prototype-imu.md).

La sortie impose un désarmement et le renouvellement de la session radio. Il n'y a aucune reprise automatique. L'absence de progression du statut voiture pendant 300 ms, une minute sans action ou cinq minutes au total interrompent l'assistant. Un défaut d'arrêt, de liaison ou d'alimentation reste prioritaire. Les défauts limités à la configuration et à l'IMU restent visibles avec leurs masques pendant le réglage. Un état FAILSAFE persistant après calibration peut notamment signaler que les sorties PWM ne sont pas encore qualifiées.

## Limite d’accélération

Sur le prototype relié à la voiture, ouvrir **Système > Accél. station / voiture** (quatrième ligne). À l’arrêt, station et voiture désarmées, appuyer sur Croix puis régler la valeur de gauche à la molette, de 0 à 20 % par pas de 5 points. Croix valide et Rond annule. Attendre la sauvegarde. La perte de liaison annule toute édition en cours.

La valeur de droite est le plafond transmis par la voiture, en lecture seule. La page Conduite affiche la plus petite des deux valeurs. Une valeur « -- » signifie que le plafond voiture n’est pas confirmé. Le réglage agit sur la course autorisée de l’accélérateur, sans modifier la calibration de l’ESC. La qualification de l’ESC se fait localement sur la voiture.

## Lecture sur la page Conduite

La page conserve les jauges et affiche les états station et voiture séparément. La consigne FFB correspond à la demande numérique après limitation. Le volant ne mesure pas directement le couple. La page Télémétrie permet de contrôler le signe du lacet et les accélérations lorsque les échantillons sont valides. Une donnée absente s'affiche « -- ».

L'indication **R3 1s pour FFB** n'apparaît que pour une version avec retour de force qualifié et voiture connectée. La demande reste volontaire au neutre et expire avec la session. **Options 1s** signale que les conditions d'armement sont réunies. Ces indications ne remplacent ni les vérifications matérielles ni la qualification des boutons, des arrêts et des sorties de puissance. Ne reconnecter le moteur que hors tension, après qualification du véhicule.
