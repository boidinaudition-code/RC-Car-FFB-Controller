# Paramètres — spécification v2 (contrats v4)

[config/parameters.json](../config/parameters.json) est le registre canonique lisible par machine. Ce document précise sa sémantique. Les IDs 1–12 sont conservés (ID11 devient préférence persistée), 13/14 ajoutés ; contrat v4, plafonds et portes inchangés, trois liens DAG approuvés. Valeurs initiales de conception, non validées sur matériel ; DEV-02/14 doit relire et produire les métadonnées/types C++ communs avant utilisation. Pas de nouveau réglage à inventer côté CYD ; voir [arbitrages v4](driving-v4.md).

## Réglages utilisateur

| ID | Réglage | Défaut SOFT | Bornes | Pas | Accès |
|---:|---|---:|---|---:|---|
| 1 | Gain FFB | 30 % | 0–100 % | 5 | Conduite et Rapides ; baisse armé ; hausse armé après qualification |
| 2 | Profil | SOFT | SOFT/ROUTE/TERRE | 1 | Rapides, désarmé ou transition armée qualifiée |
| 3 | Limite accélération | 20 % | 0–20 % | 5 | Rapides, désarmé, calibration voiture valide |
| 4 | Luminosité | 80 % | 0–100 % | 10 | Rapides, désarmé ou armé si lisibilité qualifiée |
| 5 | Recentrage | 25 % | 0–100 % | 5 | FFB avancé, désarmé |
| 6 | Amortissement | 20 % | 0–100 % | 5 | FFB avancé, désarmé |
| 7 | Effort en virage | 15 % | 0–100 % | 5 | FFB avancé, désarmé |
| 8 | Lacet | 10 % | 0–100 % | 5 | FFB avancé, désarmé |
| 9 | Bosses | 30 % | 0–100 % | 5 | FFB avancé, désarmé |
| 10 | Plage volant | 270° proposée | 180–900° | 30° | Système, calibration désarmée |
| 11 | Préférence FFB | OFF usine | OFF/ON | choix | Système, confirmation désarmée et autosave ; Carré OFF partout |
| 12 | Plafond FFB | 50 millièmes | 0–150 | 5 | service local uniquement ; >50 après validation documentée |
| 13 | Expo direction | 35 % | 0–70 % | 5 | Rapides, désarmé |
| 14 | Progressivité accél. | 50 % | 0–100 % | 5 | Rapides, désarmé |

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

Trois enregistrements (0 SOFT,1 ROUTE,2 TERRE), chacun contient gain et cinq effets. Profil actif global, SOFT par défaut. Les trois seeds différenciés (SOFT 30/25/20/15/10/30, ROUTE 50/40/35/30/15/15, TERRE 40/25/30/20/20/70 : gain puis cinq effets) sont définis dans [driving-profiles.md](driving-profiles.md) et le registre JSON ; 42 replays comparatifs et stress numérique exécutés. Les courbes direction/accélération sont globales, IDs 13/14. Gain et effets restent propres au profil ; changement désarmé atomique et autosave, ou armé seulement transition qualifiée 500 ms, sans reset des filtres. En armé, modifications RAM conservées par profil sans écriture flash ni abandon silencieux. Révision des effets invalide qualification live. Résolution DIRTY après SELECT sûr ou avant reprise après défaut. Limite accélération, luminosité, plage, cap FFB, calibration, clés, préférence FFB et courbes hors profil.

## Règles d'édition et persistance

- Le maître valide type entier/enum, grille min+n*pas, plage, état et conditions de capacité ; rejeter entrées externes hors grille plutôt que les arrondir. Molette applique n crans dans une arithmétique élargie, saturation aux extrémités, pas de wrap. Pour plage volant choisir prochain élément supporté, pas valeur intermédiaire non qualifiée. En enum SOFT/ROUTE/TERRE, pas de wrap. Booléen ON requiert écran de confirmation et Enter explicite.
- En DISARMED sain, édition candidate jusqu'à Enter ; molette directe gain validée en RAM et autosave après 750 ms sans cran. En ARMED NORMAL, baisse gain immédiate, hausse qualifiée au plus un pas/250 ms sans file ; profil et luminosité uniquement qualifiés ; aucune autre édition. ARM_PENDING et DEGRADED_CYD sans édition. Prévisualisation luminosité uniquement si driver et lisibilité qualifiés.
- Enter valide et lance sauvegarde asynchrone A/B seulement désarmé ; interdire ARM pendant commit/calibration, relecture obligatoire. Après SELECT et voiture DISARMED confirmée saine, confirmation Enter des modifications armées déclenche autosave ; Rond abandonne sans effet actif. Après STOP/défaut, aucune sauvegarde automatique : résolution DIRTY désarmée et verrouillage FFB. Échec critique CONFIG_INVALID, sinon SAVE_FAILED et DIRTY. Pas de hausse par annulation/échec. Carré OFF immédiat et préférence RAM OFF ; préférence persistée distincte de l'autorisation volatile, marqueur de session durable avant ARM avec FFB et acquittement après défaut/coupure (driving-v4.md).
- Deux slots A/B par record, écriture record complet canonique versionné et vérification relue ; commit atomique, ancien slot conservé jusqu'à réussite. Ne pas écrire à chaque cran, à chaque snapshot ou heartbeat. Distinguer stockage profils+globaux ordinaires, calibration station, cap autorisé avec preuve de validation, calibration voiture et provisioning privé. Enregistrement de profil ne peut jamais modifier cap ou calibration. Pas de secret dans fixtures, logs ou dépôt. Record ordinaire schéma 2, préférence FFB persistée ; aucun ARM/RUN, autorisation FFB ou mode dégradé persistés. Marqueur de session FFB séparé, écrit/relit avant ARM et effacé après sortie sûre et commit.
- Au boot BOOT puis DISARMED/FAILSAFE, mode NORMAL, aucune force/traction. Relire record committé ; préférence ON n'autorise FFB qu'après nouvel ARM confirmé, qualification et absence de marqueur non clôturé/verrouillage. Marqueur présent ou ambigu -> FFB OFF, acquittement explicite désarmé. Restauration ordinaire réinitialise profils, courbes 35/50, limite/luminosité et préférence OFF après confirmation ; calibrations/cap/plage calibrée/provisioning préservés. Config critique invalide -> ARM interdit. Pas de reset complet implicite.

## Calibration et limites non éditables

Zones mortes proposées 2 % direction, 3 % pédales, plage de réglage service 0–5 % (pas 1) ; valeurs de départ, à valider au point 8. Appliquer après normalisation des mesures et avant limitation accélération ; seuil inclusif <= zone morte donne zéro, au-delà remap linéaire jusqu'à pleine course (arithmétique i64, troncature et cas asymétriques dans [calibration.md](calibration.md)). Vérifier neutralité physique avant courbes et plafond d'accélération : cap 0 ne masque pas une pédale pressée. Pas de réglage de sensibilité ou zones mortes par profil MVP.

Aucune valeur par défaut numérique pour min/centre/max HID, inversion, neutre PWM, butées servo, limite ESC ou biais/repère IMU : null = non calibré. Les mesures signées/ordres de bornes et niveaux réels sont spécifiés dans calibration.md et seront qualifiés DEV-08/21. Pour servo, centre strictement entre bornes gauche/droite mesurées (ordre peut être inversé) ; pour ESC, neutral et forward_limit distincts, sens et mode qualifiés, jamais supposer 1500 µs. Frein NEUTRAL_ONLY par défaut, frein actif seulement mode sans reverse qualifié. Cap local voiture absent jusqu'à calibration ; ensuite 0–20 %, indépendant de station. Appairage et clés exclusivement locaux, aucune valeur de clé dans registre.

Les délais de sécurité (120/150/500/1000 ms, maintien START 1000 ms, neutre 500 ms), plafonds d'accélération/FFB et interdiction reverse/réarmement sont constants, non paramètres utilisateur, ni NVS modifiable. Registre les recense pour vérifier cohérence ; la matrice et les contrats prévalent en cas d'écart. Fréquences de filtre, seuils motion_gate, dérivée, slew et IMU sont définis comme valeurs de conception dans config/parameters.json/ffb_model et [force-feedback.md](force-feedback.md), non éditables en exploitation. À qualifier sur matériel ; aucun seuil mesuré prétendu.

## Tests et intégration

Le [dossier d'interfaces DEV-02](reviews/DEV-02-interfaces-s0.md) précise la table commune C++17 et le périmètre du record ordinaire complet : tous les réglages ordinaires des trois profils et les globaux correspondants, sans dupliquer la plage calibrée ni le cap qualifié. DIRTY ou SAVE_FAILED non résolu bloque ARM indépendamment de la page, et une fin de commit ne déclenche jamais d'ARM différé. Registre et oracles v4 restent le socle historique de la cible v5 ; ils ne changent pas de version avec le transport.

[Oracles de paramètres](../tests/fixtures/parameters/scenarios-v1.json) : calculs de référence et transitions attendues non exécutées sur firmware. DEV-02 vérifie IDs et types ; DEV-14 centralise validation et stockage ; DEV-09 calcule effets et clamp ; DEV-11/13 applique cap local ; DEV-15 contrôle édition ; DEV-16/17 affiche valeurs confirmées, DIRTY et motifs sans logique de sécurité concurrente. Le registre ne doit pas être chargé dynamiquement en exploitation : génération/validation au build ou tables C++ déterministes vérifiées contre JSON. Deux IDs supplémentaires en v4, aucune nouvelle tâche. Les profils sont différenciés dans driving-profiles.md ; [calibration.md](calibration.md) définit calibration et représentation persistée exacte des records de calibration. Revue indépendante et essais physiques restent requis.

## Courbes et frein
Formules entières i64 et qualification des transitions : [driving-v4.md](driving-v4.md), config/parameters.json/driving_curves. Le frein est prioritaire, NEUTRAL_ONLY avant qualification sans reverse puis proportionnel local. Les cas historiques linéaires utilisent explicitement progressivité 0 ; [oracles v4](../tests/fixtures/v4/behavior-v1.json) et tests de courbes complètent les cas de paramètres.
