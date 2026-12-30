# Aperçu direction véhicule — développement uniquement

Les [tests croisés](../../../tests/integration/station_pwm_host/run.py) exécutent aussi les deux adaptateurs pilotes ensemble. Voir le [bilan de direction](../../../docs/direction-d1.md).

`include/steering.hpp` est un cœur C++17 mono-propriétaire, sans dépendance Arduino ni Linux. L'inclusion `proto_car.hpp` se résout vers le profil véhicule S3 dans le harnais et son miroir D1 dans le build Arduino. Aucun changement de protocole ou de profil existant. Ce lot n'installe pas de pilote sur le véhicule S3.

## Couture

- Horodater à l'entrée RX dans l'horloge monotone véhicule et conserver le timestamp et la génération NC jusqu'au dépilage. Purger en cas d'overflow ou de génération nouvelle. Faits de santé et défauts transitoires doivent être actualisés/mémorisés par le propriétaire, pas déduits d'une commande mise en cache.
- `receive` appelle la vraie `Session`, retire sa boîte une fois, lie tuple, séquence, progression et RX à l'événement. `decide` appelle le vrai `car_step` avec cet événement. Le propriétaire garde le dwell, les latches STOP/DISARM, les gardes avant RX et commit et la révocation de `Session`/transport. Un `tick`, ARM ou un verdict d'un autre événement ne dépose rien. Si `monitor` échoue ou `apply` renvoie `Veto`/`Refused`, finir la révocation et purger les files ; ne pas continuer l'egress de ce tuple.
- Kind3 relu en entier via le vrai codec, identité attestée et `car::valid_vehicle`, puis rapprochement avec une qualification locale indépendante liée à l'intégralité des octets (révision incluse). Le cœur ne conserve que les trois valeurs de direction. Les valeurs d'ESC exigées pour valider kind3 ne donnent aucun canal, aucun bit de validité ni aucun ordre d'ESC.
- Déposer avec `publish` une seule fois après commit : RX original <120 ms, publication <15 ms au sink. Pas de répétition automatique, ni de recentrage. Le propriétaire sérialise la prise de faits et l'invocation effective du sink ; le sink est borné, non réentrant, ne reporte pas l'effet. Nouveau snapshot après réponse : seul un succès encore frais et corrélé peut fournir un feedback. Une livraison validée ne donne pas de droit à une nouvelle livraison ; un feedback déjà livré cesse d'être publiable à 15 ms, sans prolonger ni la publication ni le RX.

## Rejouer sans carte

Depuis l'export, passer un répertoire de résultats hors sources à `python3 -B /chemin/absolu/firmware/d1/pilot/tests/run.py --out /chemin/absolu/evidence/native`. Les assertions restent actives et UBSan est non récupérable. Pour le harnais, copier l'export sous evidence, puis remplacer uniquement `tests/integration/station_pwm_host/vehicle_side.cpp` dans la copie par `pilot/tests/vehicle_side.cpp`. Lancer CMake Release, construire `-j 1`, puis `ctest --no-tests=error --output-on-failure`. Les données synthétiques ne sont présentes que dans ces tests.

## Profil D1 `pilot_preview`

Diagnostic passif : véritable entrée NC D5/GPIO14 avec pull-up et ISR sur les deux fronts ; niveau et front en attente échantillonnés, génération conservée, fermeture qualifiée après 30 ms. Statut série à 115200 baud. D6/D7 restent en entrée ; coupure Wi-Fi dès `setup()` sans persister, aucun accès radio d'application, trame artificielle, qualification ou sink. Le marqueur `RC_D1_PILOT_PREVIEW_V1` atteste le profil dans le binaire, pas un boot observé sur carte. La garde de taille s'applique à l'image combinée et réserve toute la zone dès `0x49000`.

Ne pas programmer ni connecter d'actionneur dans ce lot. Pas de preuve sur les niveaux, impulsions parasites, délais réels, comportement au reset/brownout ou à CPU figé, coupure indépendante ou radio avant `setup()`. Le propriétaire a retenu le D1 mini Pro pour la direction. Le branchement ultérieur d’un actionneur exige encore une qualification et une revue séparées.
