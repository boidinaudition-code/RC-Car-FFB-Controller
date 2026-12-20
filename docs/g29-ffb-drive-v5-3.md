# DEV-07 — Recentrage du G29 sur 270° · V5.3

Banc local ESP32-S3 et G29 natif 046D:C24F, révision 6401. La demande opérateur de régler le ressort de 0 à 100 % concerne ce profil de banc uniquement. Le firmware de conduite et la [V5.2](g29-ffb-drive-v5-2.md) conservent leurs limites. Aucun armement de la voiture. Aucun changement de firmware CYD.

## Installation Windows

Fixer le volant, déconnecter la traction de la voiture. Fermer Miniterm et les autres panneaux. Débrancher le 24 V et l’USB du G29 pendant le flash. Garder la liaison série de la S3 sur COM6. Utiliser PowerShell ESP-IDF 5.4.2, Tk et pyserial. La station attend l’enregistrement de calibration du G29 en NVS. Ne pas effacer la flash.

```powershell
Set-Location "$HOME\RC-Car-FFB-Controller"
git fetch origin
if ($LASTEXITCODE) { throw "Échec de la récupération" }
git switch dev/DEV-07-g29-ffb-drive-v5-3
if ($LASTEXITCODE) { throw "Vérifier la branche" }
git pull --ff-only
if ($LASTEXITCODE) { throw "Vérifier la mise à jour" }
Set-Location firmware\station-s3
idf.py -B build-drive-v53 -D SDKCONFIG=build-drive-v53/sdkconfig -D IDF_TARGET=esp32s3 -D G29_FFB_DRIVE_V5_3=ON -p COM6 build flash
if ($LASTEXITCODE) { throw "Compilation ou flash interrompu" }
python ..\..\tools\g29_center.py --port COM6
```

## Une session

1. Vérifier la coupure indépendante du 24 V et la garder accessible. Dégager la jante pendant l’autocalibration. Rebrancher le G29, attendre la fin de la calibration et le STOP USB. CYD sur Conduite, paramètres sauvegardés, boutons et pédales relâchés. Le panneau lit l’état et demande l’affichage de la direction. Acquitter uniquement un défaut identifié de démarrage ou de reconnexion.
2. À gain nul, vérifier d’abord que l’angle estimé évolue normalement et revient près de zéro. Commencer à 10 %. Volant centré et immobile, cliquer sur **Activer le rappel**. La S3 vérifie la stabilité pendant 500 ms puis collecte environ 100 ms de mesures. Aucun test clavier ni balayage imposé.
3. Attendre **Tourner doucement**. Tourner lentement la jante de quelques degrés par l’extérieur sans engager les doigts dans les branches. Le premier mouvement dans un sens ou l’autre autorise la montée. Vérifier que le rappel s’oppose au mouvement et que le STOP libère la jante avant d’envisager une hausse. En cas d’assistance dans le mauvais sens, d’oscillation, de blocage ou de doute, couper immédiatement le 24 V.
4. Le curseur modifie le réglage en direct. La hausse se fait par incréments, la baisse est prise en compte à la prochaine actualisation. À zéro, le panneau demande un STOP et une hausse ultérieure exige un nouveau clic. STOP, Échap, perte du premier plan, expiration de 29 s ou fermeture arrêtent la session. Une nouvelle session commence au centre, sans reprise automatique. Le bouton **Copier le bilan** donne le résultat après l’arrêt.
5. Si un défaut d’essai reste verrouillé, couper le 24 V, débrancher le G29 et vérifier la cause avant de redémarrer. Un défaut de stockage exige de vérifier la calibration enregistrée. Après une coupure du 24 V, déconnecter également l’USB du G29 avant de rétablir l’alimentation.

## Correctif du retour libre · DEV-07

Sur le banc à 59 %, le retour libre a déclenché `step_limit` après 12,19 s, sans oscillation observée. Le seuil fixe de 300 points s’appliquait à chaque rapport. L’ancien bilan ne contient ni le déplacement ni la durée du pas fautif. Le propriétaire a demandé de relever ce seuil pour le ressort. Les valeurs suivantes sont expérimentales et propres au banc V5.3.

- Avant validation du mouvement, la limite reste à 300 points bruts. Après validation, la S3 accepte jusqu’à 90 points par milliseconde écoulée, avec un minimum de 300 et un plafond de 1 800. Cela donne 900 points à 10 ms et 1 800 à 20 ms. Dès 30 ms sans mesure, l’arrêt pour `hid_gap` reste prioritaire.
- Cette marge s’applique quand la jante revient vers le centre sans le dépasser, ou si elle poursuit un déplacement d’au moins 32 points dans le même sens à l’intervalle précédent. Ce deuxième cas permet le franchissement du centre par inertie. Dans les autres cas la limite reste à 300. Chaque rapport reste soumis à la plage de ±135° et aux contrôles de boutons et de pédales.
- Les rapports traités au même instant se partagent la limite. La S3 additionne les déplacements en valeur absolue, y compris les changements de sens. **Copier le bilan** donne le trajet cumulé `step_raw`, la durée de l’intervalle USB `step_dt_ms` et le seuil appliqué `step_limit_raw`. Ces valeurs décrivent le premier dépassement ou, à défaut, le plus grand trajet enregistré. Il s’agit du temps de traitement sur la S3, sans horodatage du capteur.
- Les essais simulés à 59 % couvrent les deux sens, le passage du centre et le STOP à 901 points en 10 ms. Sur le banc, vérifier d’abord à faible gain et faible débattement que le rappel et le STOP fonctionnent. Pour le retour libre, garder les mains et tout objet hors de la trajectoire, la coupure du 24 V accessible et la voiture déconnectée. Augmenter progressivement. Si le défaut revient, copier le bilan avant de fermer le panneau.

## Interprétation et limites

- La S3 laisse le G29 à 900° pour conserver l’échelle de calibration. Elle utilise 30 % de chacune des demi-courses enregistrées. Cela donne une fenêtre logicielle estimée de −135° à +135°. Au-delà, la S3 demande l’arrêt du ressort. Aucun mur mécanique ou couple de butée à 135°. Les repères du panneau ne prouvent pas la course physique.
- Seul un ressort natif symétrique centré est autorisé. Pas de constante, d’impulsion ni de cible décalée. Le G29 calcule le sens du rappel. Le gain règle la pente sur 16 crans et la saturation CLIP sur 255. Le niveau 100 % autorise les codes maximaux K=15 et CLIP=255. Le couple dépend du G29 et de la position. La mesure de déplacement de la V5.2 à 11,8 % de commande constante ne qualifie pas le comportement de ce ressort à pleine échelle.
- La première trame initialise le ressort au niveau minimal avec CLIP 1. Deux observations à des instants distincts, à 144 points ou plus de l’origine et avec au moins 8 points de progression du même côté, autorisent la montée. Le plafond acquitté augmente d’au plus une unité par actualisation USB de 20 ms, soit au moins 5,08 s de mouvement pour aller de 1 à 255. Après 250 ms sans variation suffisante, la hausse se fige. La résistance peut rester présente à l’arrêt. Cette logique ne mesure ni le 24 V ni le couple.
- La session dépend du panneau au premier plan, du jeton et des numéros de séquence. La S3 révoque le maintien à 250 ms de silence ou 30 s de session. Les contrôles HID, CYD, pédales, boutons, saut de position, NVS, STOP et watchdogs restent actifs. Un ACK USB confirme un transfert. Un ressort natif peut rester actif si la S3 ou le bus tombe en panne. Aucune durée d’arrêt mécanique garantie.
- Les tests utilisent des doubles du G29 et du port série. Aucune qualification physique ou de roulage. Référence de l’encodage du ressort [Logitech Force Feedback Protocol v1.6, §3.2.12](https://manuals.plus/m/f7fd33210f25909cf998d3dadb8942c7a689936fefb80a50d7fc41a62c5599ca.pdf).
