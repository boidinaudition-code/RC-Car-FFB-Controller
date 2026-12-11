# Paramètres — spécification v1 (contrats v2)

[config/parameters.json](../config/parameters.json) est le registre canonique lisible par machine. Ce document précise sa sémantique. Les IDs 1–12, formats wire, plafonds, portes humaines et DAG restent inchangés. Valeurs initiales de conception, non validées sur matériel ; DEV-02/14 doit relire et produire les métadonnées/types C++ communs avant utilisation. Pas de nouveau réglage à inventer côté CYD.

## Réglages utilisateur

| ID | Réglage | Défaut SOFT | Bornes | Pas | Accès |
|---:|---|---:|---|---:|---|
| 1 | Gain FFB | 30 % | 0–100 % | 5 | Conduite et Rapides ; baisse armé seulement |
| 2 | Profil | SOFT | SOFT/ROUTE/TERRE | 1 | Rapides, désarmé |
| 3 | Limite accélération | 20 % | 0–20 % | 5 | Rapides, désarmé, calibration voiture valide |
| 4 | Luminosité | 80 % | 0–100 % | 10 | Rapides, désarmé |
| 5 | Recentrage | 25 % | 0–100 % | 5 | FFB avancé, désarmé |
| 6 | Amortissement | 20 % | 0–100 % | 5 | FFB avancé, désarmé |
| 7 | Effort en virage | 15 % | 0–100 % | 5 | FFB avancé, désarmé |
| 8 | Lacet | 10 % | 0–100 % | 5 | FFB avancé, désarmé |
| 9 | Bosses | 30 % | 0–100 % | 5 | FFB avancé, désarmé |
| 10 | Plage volant | 360° proposée | 180–900° | 30° | Système, calibration désarmée |
| 11 | Activer FFB | OFF au boot | OFF/ON | choix | Système, confirmation désarmée pour ON ; Carré OFF partout |
| 12 | Plafond FFB | 50 millièmes | 0–150 | 5 | service local uniquement ; >50 après validation documentée |

Les valeurs en pourcentage sont des points entiers (pas des fractions). Gain 100 % ne signifie pas moteur pleine puissance. Limite accélération 20 % ne signifie pas 20 % de vitesse. Luminosité 0 correspond au plus bas niveau lisible qualifié, jamais extinction de l'écran ; mapper linéairement entre duty minimal et maximal qualifiés, inversion matérielle éventuelle dans driver CYD. Si aucun niveau lisible n'est qualifié, garder un niveau fixe sûr et verrouiller le réglage jusqu'à validation DEV-21. La valeur de 80 % n'est pas une mesure de luminance. Plage volant totale : pas de commande de changement dynamique, ne présenter que valeurs supportées/qualifiées (sous-ensemble de la grille) ; confirmer application, invalider ancienne calibration avant changement, bloquer ARM jusqu'à nouvelle calibration et sauvegarde ; échec -> diagnostic, pas de retour implicite à une plage non confirmée.

## Conversion du retour de force

Les anciens coefficients du modèle deviennent **pleines échelles provisoires de chaque effet**, et non valeurs appliquées automatiquement à chaque profil. Choix prudent : les réglages initiaux sont inférieurs à ces pleines échelles ; seeds ajustés par simulation au point 7, sensations et bornes à confirmer sur banc DEV-08/21. Conversion déterministe : coefficient normalisé = full_scale_millionths * pct / 100 / 1000000. Les coefficients sont des fractions d'échelle de commande, pas des N·m.

| Effet | Pleine échelle | Initial SOFT |
|---|---:|---:|
| Kc | 0,080 | 0,020 |
| Kd | 0,040 | 0,008 |
| Ka | 0,060 | 0,009 |
| Kr | 0,030 | 0,003 |
| Kb | 0,015 | 0,0045 |

L = floor(cap_permille * gain_pct / 100) en millièmes. À 50 et 30 %, L=15 ; à 150 validé et 30 %, L=45. Appliquer le clamp final à la sortie quantifiée, après slew ; réduction de limite immédiate. Arrêt et OFF imposent zéro même si slew voudrait maintenir une force. Effet à zéro -> contribution exactement nulle. Cap absent/non valide -> interdire autorisation FFB et ARM si configuration critique invalide ; ne pas convertir un défaut en valeur usine valide.

## Profils

Trois enregistrements (0 SOFT,1 ROUTE,2 TERRE), chacun contient gain et cinq effets. Profil actif global, SOFT par défaut. Les trois seeds différenciés (SOFT 30/25/20/15/10/30, ROUTE 50/40/35/30/15/15, TERRE 40/25/30/20/20/70 : gain puis cinq effets) sont définis dans [driving-profiles.md](driving-profiles.md) et le registre JSON ; 42 replays comparatifs et stress numérique exécutés. La direction et l'accélération restent linéaires et globales. Aucune valeur n'est présentée comme testée. Modifier un effet ou gain modifie le profil actif uniquement. Changement profil désarmé transactionnel, confirme le profil et ses six valeurs en un seul snapshot ; si DIRTY, demander explicitement sauvegarder ou abandonner avant changement (pas de sauvegarde implicite, pas de hausse après défaut). Un abandon vers des valeurs plus élevées nécessite confirmation désarmée saine, jamais déclenché par STOP. Limite accélération, luminosité, plage, cap FFB, calibration, clés et FFB_ENABLE restent hors profil. Pas de CUSTOM MVP.

## Règles d'édition et persistance

- Le maître valide type entier/enum, grille min+n*pas, plage, état et conditions de capacité ; rejeter entrées externes hors grille plutôt que les arrondir. Molette applique n crans dans une arithmétique élargie, saturation aux extrémités, pas de wrap. Pour plage volant choisir prochain élément supporté, pas valeur intermédiaire non qualifiée. En enum SOFT/ROUTE/TERRE, pas de wrap. Booléen ON requiert écran de confirmation et Enter explicite.
- En DISARMED sain, Conduite gain direct et réglages en édition ; le candidat n'est pas une nouvelle valeur persistée. Prévisualisation luminosité uniquement si driver sain ; autres paramètres restent candidats jusqu'à validation (aucune force/traction). Sur Conduite gain direct en RAM, DIRTY ; ouvrir Rapides/gain puis Enter pour sauvegarde explicite. Pour un cran armé, gain baisse immédiatement de 5 points, clamp et DIRTY ; hausse ignorée avec motif NOT_DISARMED. Aucune autre édition armée/ARM_PENDING.
- Enter valide et lance sauvegarde asynchrone seulement désarmé ; interdire ARM tant que commit/calibration en cours. Après commit relu et validé, actualiser active/saved_revision et DIRTY. En échec, conserver ancien record valide, aucune hausse appliquée par échec/annulation ; faute CONFIG_INVALID si sauvegarde critique, sinon motif SAVE_FAILED et DIRTY reste explicite. Rond annule, Triangle accueil, STOP/SELECT annulent sans restaurer de limite plus élevée. FFB_ENABLE jamais NVS ; Carré coupe en RAM, activation explicite désarmée uniquement, aucune force en résultat. Après FAILSAFE verrouiller FFB ; ne pas le réactiver automatiquement.
- Deux slots A/B par record, écriture record complet canonique versionné et vérification relue ; commit atomique, ancien slot conservé jusqu'à réussite. Ne pas écrire à chaque cran, à chaque snapshot ou heartbeat. Distinguer stockage profils+globaux ordinaires, calibration station, cap autorisé avec preuve de validation, calibration voiture et provisioning privé. Enregistrement de profil ne peut jamais modifier cap ou calibration. Pas de secret dans fixtures, logs ou dépôt. Pas de sauvegarde ARM/RUN/FFB_ENABLE.
- Au boot : BOOT puis DISARMED/FAILSAFE, FFB OFF, aucune traction. Relire le dernier record valide et committé ; une baisse RAM non sauvegardée peut être perdue au reboot, afficher la valeur réellement relue, aucune force sans nouvelle activation et nouvel ARM. Record critique invalide/incompatible -> CONFIG_INVALID, ARM interdit. Les valeurs d'usine sont des valeurs d'affichage/préparation, jamais preuve de calibration. Restauration ordinaire réinitialise profils et globaux non calibrés (gain/effets/limite/luminosité) après confirmation désarmée ; ne pas effacer calibrations, cap autorisé ni provisioning silencieusement, FFB OFF ; si valeur d'usine augmente la limite, confirmation explicite saine. La plage calibrée n'est pas réinitialisée sans recalibration. Reset complet de calibration/provisioning = service distinct, invalide ARM.

## Calibration et limites non éditables

Zones mortes proposées 2 % direction, 3 % pédales, plage de réglage service 0–5 % (pas 1) ; valeurs de départ, à valider au point 8. Appliquer après normalisation des mesures et avant limitation accélération ; seuil inclusif <= zone morte donne zéro, au-delà remap linéaire jusqu'à pleine course (arithmétique i64, troncature et cas asymétriques dans [calibration.md](calibration.md)). Vérifier neutralité physique avant plafond de vitesse/accélération : cap 0 ne masque pas une pédale pressée. Pas de réglage de sensibilité ou zones mortes par profil MVP.

Aucune valeur par défaut numérique pour min/centre/max HID, inversion, neutre PWM, butées servo, limite ESC ou biais/repère IMU : null = non calibré. Les mesures signées/ordres de bornes et niveaux réels sont spécifiés dans calibration.md et seront qualifiés DEV-08/21. Pour servo, centre strictement entre bornes gauche/droite mesurées (ordre peut être inversé) ; pour ESC, neutral et forward_limit distincts, sens et mode qualifiés, jamais supposer 1500 µs. Frein NEUTRAL_ONLY par défaut, frein actif seulement mode sans reverse qualifié. Cap local voiture absent jusqu'à calibration ; ensuite 0–20 %, indépendant de station. Appairage et clés exclusivement locaux, aucune valeur de clé dans registre.

Les délais de sécurité (120/150/500/1000 ms, maintien START 1000 ms, neutre 500 ms), plafonds d'accélération/FFB, deadman et interdiction reverse/réarmement sont constants, non paramètres utilisateur, ni NVS modifiable. Registre les recense pour vérifier cohérence ; la matrice et les contrats prévalent en cas d'écart. Fréquences de filtre, seuils motion_gate, dérivée, slew et IMU sont définis comme valeurs de conception dans config/parameters.json/ffb_model et [force-feedback.md](force-feedback.md), non éditables en exploitation. À qualifier sur matériel ; aucun seuil mesuré prétendu.

## Tests et intégration

[Oracles de paramètres](../tests/fixtures/parameters/scenarios-v1.json) : calculs de référence et transitions attendues non exécutées sur firmware. DEV-02 vérifie IDs et types ; DEV-14 centralise validation et stockage ; DEV-09 calcule effets et clamp ; DEV-11/13 applique cap local ; DEV-15 contrôle édition ; DEV-16/17 affiche valeurs confirmées, DIRTY et motifs sans logique de sécurité concurrente. Le registre ne doit pas être chargé dynamiquement en exploitation : génération/validation au build ou tables C++ déterministes vérifiées contre JSON. Aucun nouvel ID de fil, aucune nouvelle tâche. Les profils sont différenciés dans driving-profiles.md ; [calibration.md](calibration.md) définit calibration et représentation persistée exacte des records de calibration. Revue indépendante et essais physiques restent requis.
