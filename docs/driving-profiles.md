# Profils et courbes de conduite — v1.0

Statut : réglages initiaux de conception ajustés sur simulations de référence le 11/12/2026, non qualifiés sur matériel. [Registre canonique](../config/parameters.json), [modèle FFB v1](force-feedback.md), [règles de persistance](parameters.md), [matrice sécurité](safety-matrix.md). Pas de nouvelle fonctionnalité de conduite, ID de paramètre, format wire, matériel ou ticket. Aucun plafond relevé.

## 1. Trois intentions distinctes

| Réglage | SOFT (0) | ROUTE (1) | TERRE (2) |
|---|---:|---:|---:|
| Gain global | 30 % | 50 % | 40 % |
| Recentrage | 25 % | 40 % | 25 % |
| Amortissement | 20 % | 35 % | 30 % |
| Effort en virage | 15 % | 30 % | 20 % |
| Lacet | 10 % | 15 % | 20 % |
| Bosses | 30 % | 15 % | 70 % |
| Plafond effectif (cap initial 50 millièmes) | 15 | 25 | 20 |

SOFT : prise en main, rappel modéré et efforts latéraux faibles. ROUTE : direction plus ferme, amortissement et ressenti latéral renforcés, texture réduite. TERRE : rappel modéré, amortissement intermédiaire, bosses et lacet plus présents. Les noms décrivent l'intention, ne prouvent pas une tenue de route adaptée à chaque surface. SOFT est le profil usine. Cap initial 50 millièmes = 5 % de l'échelle de commande ; 150 uniquement après qualification explicite, jamais automatiquement.

Comparaison des coefficients appliqués (unités normalisées, pas N·m) :

| Coefficient | SOFT | ROUTE | TERRE |
|---|---:|---:|---:|
| Kc | 0,020 | 0,032 | 0,020 |
| Kd | 0,008 | 0,014 | 0,012 |
| Ka | 0,009 | 0,018 | 0,012 |
| Kr | 0,003 | 0,0045 | 0,006 |
| Kb | 0,0045 | 0,00225 | 0,0105 |

Le modèle et ses filtres ne changent pas. Les pleines échelles des effets restent identiques. La diminution des coefficients SOFT par rapport au point 6 réserve de la marge aux contributions simultanées ; la texture est augmentée sans relever son plafond de 25 % du plafond effectif. La compression douce envisagée au point 6 n'est pas retenue dans le MVP : conserver la somme et le clamp, limiter complexité et faciliter les tests. Les effets peuvent être affinés après mesures, jamais en contournant les limites.

## 2. Comparaison numérique effectuée

[Traces comparatives](../tests/fixtures/profiles/comparison-v1.json), [outil reproductible](../tools/reference/profiles_reference.mjs), [configuration figée](../tests/fixtures/profiles/reference-config-v1.json). Les 14 scénarios du point 6 sont rejoués pour chaque profil avec les mêmes entrées synthétiques déjà corrigées/anti-aliasées, à précision stockée, cap 50 ; gain initial du profil (sauf baisse à 10 % au tick 800 ms dans gain_reduction). Aucun modèle physique de voiture ou boucle mécanique DFGT. Ancien SOFT rejoué comme référence ; comparaison additionnelle à gain identique 30 % pour distinguer coefficients et plafonds.

| Scénario | Ancien SOFT | SOFT v1 | ROUTE v1 | TERRE v1 |
|---|---:|---:|---:|---:|
| Pic rotation volant (millièmes) | 15 | 8 | 14 | 10 |
| Pic virage modéré (millièmes) | 15 | 8 | 14 | 10 |
| Pic texture 8 Hz (millièmes) | 1 | 2 | 1 | 5 |
| Saturation virage modéré (ticks/241) | 96 | 0 | 0 | 0 |
| Saturation rotation rapide (ticks/221) | 132 | 46 | 50 | 42 |

Saturation = valeur absolue de la somme brute strictement supérieure au plafond effectif ; une contribution dynamique peut avoir déjà subi son propre clamp. Les résultats ne signifient donc pas absence de tout écrêtage. Les dénominateurs comprennent les phases sans excitation du scénario. Rotation rapide = signal synthétique sinusoïdal 3 Hz, amplitude normalisée 0,5, avec ay et lacet imposés ; ne pas reproduire cette excitation sur matériel dans le but de rechercher une résonance.

À gain identique 30 %, cap 50, les pics de texture restent différenciés : SOFT 2, ROUTE 1, TERRE 3 millièmes. Les rotations rapides saturent davantage ROUTE (140/221) et TERRE (110/221) à ce gain que leurs réglages initiaux respectifs. Le gain limite le plafond sans multiplier les coefficients, conformément au contrat. Ne jamais augmenter le cap pour résoudre cette saturation ; réduire les coefficients si nécessaire après essais.

Vérifications : 42 replays, 8 262 ticks, 34 assertions ciblées (dont symétrie, arrêt, baisse de gain, vieillissement, bornes et courbes) et 9 000 ticks de stress déterministe (3 profils × cap 0/50/150 × 1000). Cap 150 est uniquement hypothétique dans le stress numérique. Aucun dépassement du plafond, sortie non nulle sur arrêt/invalide ou échec d'assertion observé. Les scénarios n'établissent ni stabilité mécanique, ni résolution HID réelle, ni ressenti, ni absence de saturation dans toutes les situations. L'intégration sécurité doit verrouiller les défauts ; le modèle de référence seul n'est pas une machine d'états de conduite.

Reproduire à la racine du dépôt (Node.js optionnel, hors firmware) :
```sh
node --input-type=module -e 'import fs from "node:fs"; import {buildProfiles} from "./tools/reference/profiles_reference.mjs"; const read=p=>JSON.parse(fs.readFileSync(p,"utf8")); console.log(JSON.stringify(buildProfiles(read("tests/fixtures/profiles/reference-config-v1.json"),read("tests/fixtures/ffb/reference-config-v1.json"),read("tests/fixtures/ffb/model-v1.json"))))' > /tmp/profiles-v1.json
```
Ne pas modifier les fixtures historiques du point 6. Toute évolution des coefficients implique nouvelle version de référence.

## 3. Courbes de commande véhicule : linéaire en MVP

Les profils modifient seulement le FFB. Les calibrations et limites de direction/accélération sont globales, jamais remplacées par un profil. On conserve les courbes linéaires pour faciliter le premier diagnostic et isoler les effets FFB. Aucun ID/menu supplémentaire, aucune courbe spécifique à un profil.

- Direction : après normalisation et zone morte calibrée (point 8), steering_permille = x_permille, de -1000 à +1000 ; véhicule mappe vers ses butées réellement mesurées. FFB utilise la position calibrée du volant, pas l'angle servo estimé. Aucune correction IMU de la direction.
- Accélérateur : après normalisation/zone morte, station = floor(pedal_permille * accel_limit_pct /100), véhicule = min(station, local_accel_cap_pct*10). Cap station et voiture indépendants <=20 %, aucune vitesse estimée. Neutre physique vérifié avant limitation.
- Frein prioritaire dès valeur non nulle après zone morte ; ESC au neutre tant qu'un frein actif sans marche arrière n'est pas qualifié. Aucun mélange accélérateur/frein, aucun reverse. Les courbes ne sont jamais une autorisation de traction.

### Étude de courbes futures — offline uniquement

Les deux propositions suivantes sont calculées dans les fixtures mais **non implémentées dans le firmware MVP**. Elles pourront être évaluées après calibration et roulage de référence, avec accord propriétaire. Aucun changement de bornes/neutralité, aucune modification dynamique en conduite.

Direction : x ∈ [-1,1], expo e=0,35 ; y=sign(x)*((1-e)*abs(x)+e*abs(x)^3). Plus douce près du centre, extrémités conservées. Symétrique, monotone, bornée. FFB doit continuer à utiliser x avant transformation éventuelle.

Accélération : p ∈ [0,1], mélange quadratique b=0,5 ; y=(1-b)*p+b*p². Puis appliquer le plafond station et celui de la voiture (arrondi inférieur). Plus progressive au début de la course, même maximum. Frein et interverrouillages inchangés.

| Entrée après zone morte | Direction linéaire | Direction expo 35 % | Accélération linéaire (cap20) | Accélération progressive (cap20) |
|---:|---:|---:|---:|---:|
| 0 % | 0 % | 0 % | 0 % | 0 % |
| 20 % | 20 % | 13,3 % | 4 % | 2,4 % |
| 50 % | 50 % | 36,9 % | 10 % | 7,5 % |
| 80 % | 80 % | 69,9 % | 16 % | 14,4 % |
| 100 % | 100 % | 100 % | 20 % | 20 % |

Valeurs direction arrondies au millième de course ; accélération arrondie par défaut au millième. Les pourcentages accélérateur sont des fractions de course ESC calibrée, pas de vitesse ni puissance mesurée. Monotonie et symétrie vérifiées sur grille de 100 millièmes ; pas une qualification du comportement réel.

## 4. Ergonomie et persistance

Les trois profils gardent leurs propres six réglages personnalisables. La station possède l'ensemble, le CYD rend le snapshot complet confirmé ; aucun calcul concurrent de FFB. Dans Rapides sélectionner SOFT/ROUTE/TERRE, Enter valide uniquement désarmé. Si DIRTY, résolution explicite sauvegarder/abandonner/annuler ; aucun changement silencieux ni retour vers un gain supérieur après défaut. Le switch est atomique (profil + six valeurs), n'autorise ni force ni traction désarmée, réinitialise état du modèle FFB, ne change pas FFB_ENABLE. Carré OFF, boot et FAILSAFE restent verrouillés. Ne pas recharger un profil usine à chaque boot si un record valide personnalisé existe. Restauration explicite désarmée seulement ; FFB OFF, calibration et cap autorisé préservés, pas de hausse après défaut sans confirmation.

## 5. Critères pour agents

DEV-02/09 : préserver modèle v1, reproduire fixtures historiques puis comparatives en natif, vérifier limites et quantification. DEV-14/15 : seeds du registre, personnalisation indépendante, switch atomique, résolution DIRTY et absence de modification des paramètres globaux. DEV-19/20 : replays, stress et invariants d'intégration, courbes linéaires seules dans firmware. DEV-08/21 : mesurer résolution et signe FFB, délai, arrêt, puis ajuster gains à faible force ; DEV-23 : roulage propriétaire après portes validées. Si oscillation ou sensation imprévisible, interrompre et réduire les effets, pas de relèvement du plafond. Aucun test matériel effectué ici.
