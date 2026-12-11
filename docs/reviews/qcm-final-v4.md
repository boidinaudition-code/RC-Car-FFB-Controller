# Révision finale QCM — proposition v4 à valider

**Statut : proposition de conception sur branche de revue, NON normative, NON fusionnable en l'état.** Base main d13b159dcb2d0cc725c9e2d4afc778e2e9ff1695. Les quinze réponses du propriétaire sont approuvées comme intentions. Les détails d'implémentation ci-dessous constituent l'arbitrage final proposé, non une autorisation d'essai ni une modification de la spécification v3 de main. Après validation, propager les modifications dans tous les contrats, tables, fixtures, maquettes et tickets avant dispatch ; ne pas coder sur deux versions concurrentes. Aucune intervention sur les agents.

## 1. Décisions et effets

| Q | Décision | Conséquence |
|---:|---|---|
| 1 | Gain FFB +/- armé après qualification | baisse toujours possible ; hausse uniquement sous qualification et limites |
| 2 | Cinq effets FFB uniquement désarmé | aucune édition individuelle armée |
| 3 | Profil et luminosité armé après qualification | Rapides autorisée avec trois champs seulement ; qualification distincte des transitions et lisibilité |
| 4 | Expo direction 0–70 %, départ 35 % | ID13 proposé, global, pas 5, désarmé |
| 5 | Progressivité accélération 0–100 %, départ 50 % | ID14 proposé, global, pas 5, désarmé |
| 6 | Plage volant 270° initiale | uniquement si driver et calibration qualifiés ; aucun fallback implicite |
| 7 | Reverse préparé pour version future | aucun flag, commande, impulsion reverse ni activation MVP |
| 8 | Frein proportionnel actif après qualification ESC sans reverse | fallback initial NEUTRAL_ONLY, frein toujours prioritaire |
| 9 | IMU invalide bloquante | inchangé, même FFB OFF ou mode sans CYD |
| 10 | CYD perdu : STOP puis réarmement dégradé volontaire | indication indépendante qualifiée, aucune reprise automatique |
| 11 | Mémoriser préférence FFB | préférence persistée distincte de l'autorisation volatile ; effet uniquement après ARM neuf confirmé et santé |
| 12 | Autosave après validation désarmée | commit asynchrone A/B, aucune écriture à chaque cran, pas de sauvegarde critique armée |
| 13 | Approuver trois dépendances | 49 liens, 24 IDs, mêmes portes ; aperçu du graphe dans qcm-final-v4.json |
| 14 | MIT | texte LICENSE proposé pour validation, composants tiers gardent leur licence |
| 15 | Vérifier script Node avant lancement ; identifier matériel en parallèle | préflight obligatoire ; identification physique avant qualification concernée, pas de blocage global des builds |

Toutes les autres décisions restent : aucun deadman, START >=1000 ms, neutralité >=500 ms, SELECT et GT prioritaires, NC, délais 120/150/500/1000, cap FFB initial 50 et max qualifié 150 millièmes, cap traction dur 20 %, aucune reprise automatique, aucune activation motrice en banc. Aucune modification du matériel sans accord et qualification. Aucune marche arrière MVP.

## 2. UX armée et transition FFB

Conduite : molette -5 points immédiatement, +5 points seulement si qualification live du gain pour la configuration courante ; limiter demandes de hausse à 1 pas/250 ms sans empilement ni application différée de crans rejetés. Aucun changement de cap. Conduite, Rapides et Télémétrie accessibles armé ; Rapides n'autorise que gain, profil et luminosité, autres lignes grisées. D-pad sélection, molette candidat, Enter applique, Rond annule ; START toujours depuis Conduite sans édition. Pas de navigation vers FFB avancé/Système armé. GT/SELECT/Carré et faute avant tout événement d'édition ; annuler brouillon sans restauration dangereuse. Luminosité pas 10, 0 minimum lisible jamais extinction ; si non qualifiée, verrouiller.

Profil : Enter valide une seule transition, pas de changement au simple survol. Gain et cinq coefficients propres au profil. Les courbes de commande et calibrations globales ne changent pas. En ARMED, autoriser uniquement si les profils source/cible et la transition sont qualifiés (identité DFGT, plage, backend, cap, révision des coefficients, gain autorisé ; preuves locales). Éditer un coefficient désarmé invalide qualification live du profil concerné jusqu'à requalification. Ne pas déduire une qualification d'une trace mathématique. Un switch armé n'est pas une édition individuelle des effets. Conserver états des filtres/derivative/activité ; mélanger les cinq coefficients sur 500 ms (proposition), cible de gain appliquée sous cap : toute baisse de plafond immédiatement, toute hausse de magnitude limitée à 0,05 échelle normalisée/s pendant transition (et hausse gain armé), en plus des autres clamps et garde. Pas de second switch pendant transition (BUSY), baisse gain/OFF/STOP prioritaires, aucune force ancienne dans file. À la fin, conserver modèle v1, vérifier continuité et stabilité sur banc ; ces valeurs sont à qualifier, pas de preuve de stabilité. Si qualification absente, changements de profil uniquement désarmé et gain armé baisse seule. Aucune hausse par annulation, retour écran, reboot ou défaut. Les presets historiques ne changent pas.

## 3. Courbes de commande — proposition exacte

Les paramètres ID13 steering_expo_pct et ID14 accel_progress_pct sont globaux, pas 5, modifiables désarmé seulement, sauvegardés avec préférences ordinaires ; 0 donne réponse linéaire historique. Rapides comporte six lignes (gain/profil/limite/luminosité/expo/progressivité), 4 visibles avec défilement, index 0..5 pour cette page seulement. Neutralité et FFB utilisent axes normalisés après zone morte **avant** courbes et caps ; une quantification vers zéro ou cap 0 ne peut masquer une entrée non neutre. Pas de couplage IMU-direction. Arithmétique i64 avant multiplication, valeurs hors plage/grille rejetées.

x entier -1000..1000, e entier 0..70, p entier 0..1000, b entier 0..100, c limite station 0..20 :

```text
steering = trunc(((100-e)*x*1000000 + e*x*x*x)/100000000)
station_accel = floor(((100-b)*p*1000 + b*p*p)*c/10000000)
car_accel = min(station_accel, local_cap_pct*10)
```

Troncature signée vers zéro ; extrémités direction exactes, monotone et symétrique. Accélérateur monotone, jamais au-dessus de la réponse linéaire ni de c*10, plafonds indépendants. À demi-course : expo 35 -> 368 millièmes (36,8 % avec troncature), progressivité 50 et cap20 -> 75 millièmes (7,5 % course ESC). Aucun effet sur FFB mathématique. Plage 270° = 135° par côté, pas de commande driver si non qualifiée ; invalidation durable et recalibration selon calibration.md.

Frein : à p_frein>0 après zone morte, traction nulle quel que soit accélérateur ; mode initial NEUTRAL_ONLY. Après identification et qualification explicite du mode de l'ESC pour toutes séquences (frein maintenu, relâchement, réappui, frein au neutre, reset, perte signal), mapping proportionnel local : neutral + trunc((brake_limit-neutral)*brake_permille/1000), avec limite mesurée, sens, envelope et absence de reverse prouvés. Si mode non qualifié ou ESC nécessite séquence ambiguë frein/reverse : rester NEUTRAL_ONLY ; ne pas inventer impulsions. Reverse futur : point d'extension type interne/documentation seulement, aucune commande active, aucun changement des bits réservés en MVP. La sécurité d'arrêt n'est pas un freinage garanti ; conserver tests absence PWM/5V et protection indépendante si nécessaire.

## 4. Mode sans CYD — autorisation exceptionnelle

Perte snapshot/rendu suit les délais existants : indisponibilité écran à 500 ms, STOP station à >=1000 ms sans rendu sain ; FFB zéro, session invalidée, voiture neutralisée selon contrat. Aucun basculement automatique en conduite dégradée. Mode NORMAL par défaut au boot ; mode DEGRADED_CYD uniquement si le seul défaut actif restant est CYD_INVALID et autres interverrouillages sains (USB, IMU, lien/ACK, config, NC, PWM, alimentation, backend FFB), véhicule DISARMED confirmé dans session fraîche et neutralité >=500 ms. Latch historique conservé. Ne jamais fabriquer CYD_OK ni masquer bit8. Définir un prédicat d'autorisation séparé qui exempte **seul** CYD_INVALID en mode dégradé explicite ; tout autre défaut reste bloquant.

Proposition à confirmer : maintenir PS (actuellement inutilisé) 2 s désarmé, relâcher, puis START neuf 1 s pour ARM dégradé ; aucune action si PS indisponible ou non qualifié, pas de remappage silencieux. Indicateur indépendant station, lisible en plein jour, visible depuis le volant et non alimenté/dépendant du CYD : au minimum états non prêt/armable/armé/défaut, motifs distincts (ex. LED dédiée avec séquences à qualifier). Aucun GPIO ni composant choisi ici : vérifier matériel et accord propriétaire avant ajout ; si impossible de prouver indication et détection de défaillance, mode indisponible. Pas de confiance dans un simple write GPIO pour preuve d'affichage. Signalisation armé distant confirmée uniquement ; état inconnu en défaut liaison. GT et SELECT actifs partout. FFB OFF en mode dégradé (proposition prudente), pas de réglage aveugle, pas de menu ni sauvegarde, aucune hausse de plafond. Perte indication -> STOP ; CYD revient -> rester dégradé jusqu'à SELECT puis retour normal après rendu sain et nouveau START ; ne jamais activer FFB par retour écran. Mode non persisté, sortie par SELECT/GT/faute/reboot. Tester tous cas et combinaisons avant autorisation G2/G3/G4. Mode dégradé indisponible tant que l'indication indépendante n'est pas qualifiée.

## 5. Préférence FFB et persistance

ID11 proposé devient ffb_preference (0/1) persisté ordinaire ; FFB_ENABLED et FFB_LOCKED restent état volatile distinct. Boot : aucune force, aucune autorisation active, relire préférence (défaut 0). En NORMAL, nouvel ARM confirmé + qualification backend/profil/cap/FFB + préférence ON + absence latch -> autorisation automatique au prochain ARM, montée bornée ; jamais au boot, ARM_PENDING, rétablissement liaison, retour CYD ou reset. Après FAILSAFE, exiger acquittement explicite désarmé de la préférence ON avant nouvel ARM avec FFB ; pas de restauration implicite de force. Carré OFF immédiat et latch session, préférence RAM OFF ; pas de réactivation sans confirmation désarmée, prochaine sauvegarde désarmée de préférence OFF. Si coupure avant commit, ancien record peut être restauré, afficher valeur réellement relue ; nouvel ARM volontaire reste requis. Après SELECT normal, préférence ON reste pour nouvel ARM normal qualifié ; après OFF/fault, verrouillage prioritaire. Mode dégradé toujours FFB OFF. La préférence ne constitue pas un interverrouillage traction ; défaut transport FFB reste bloquant.

Enter en DISARMED valide et déclenche commit async A/B relu ; ARM interdit pendant commit/calibration. Pas d'écriture armée ou à chaque cran. Molette directe désarmée : valeur confirmée RAM ; après 750 ms sans cran, validation automatique et commit (proposition, pas pour calibration/plafond). En ARMED, gain/profil/luminosité RAM seulement, DIRTY ; retenir les réglages indépendants par profil, pas d'abandon silencieux lors switch. Après SELECT et DISARMED confirmé sain, présenter sauvegarde des réglages armés en attente ; Enter déclenche autosave (pas de commande sauvegarde séparée), Rond abandonne sans effet actif. Après défaut/STOP, pas d'autosave, pas de hausse par rollback ; garder verrouillage, revue explicite désarmée avant nouveau ARM si DIRTY. Échec commit : précédent record valide préservé, CONFIG_INVALID pour critique, SAVE_FAILED/ DIRTY pour ordinaire, jamais d'ARM pendant commit. Restauration usine préférence OFF, calibration/cap/préprovisionnement intacts. Nouveau schéma ordinaire versionné, pas de migration inventée d'un firmware non livré.

## 6. Contrat candidat v4 (à geler après validation)

Un changement de sémantique et d'extension SNAPSHOT justifie version 4 stricte pour les trois firmwares. Tous formats radio inchangés en taille et offsets, version u8=4 ; v1–v3 rejetées. UART SNAPSHOT ajoute en fin de payload 5 u8 : steering_expo_pct, accel_progress_pct, ffb_preference, operating_mode (0 NORMAL/1 DEGRADED_CYD), live_adjustment_flags (bit0 gain rise qualified, bit1 profile switch target qualification available, bit2 brightness qualified, bit3 independent indicator qualified ; autres zéro). Payload 81, total 109 décodés, sous max 128 ; ancienne base 76 intacte ; flags bit7 reste réservé zéro, aucun deadman ressuscité. Ne pas renuméroter FaultMask, Reason, IDs 1–12 (sémantique ID11 modifiée explicitement v4), ajouter 13/14 ; sélection Rapides 0..5, autres pages limites historiques. CYD_INVALID reste actif en mode dégradé, indication distincte, pas de faux CYD_OK. DIAG/HELLO/UI_STATUS et radio payload inchangés ; pas de nouveau flag reverse. Les noms et formats exacts du stockage ordinaire et types natifs restent DEV-02/14 après arbitrage. Aucun firmware v3/v4 mélangé. Régénérer vecteurs CRC/COBS et tests négatifs version, sélection, plages, flags et mode ; préserver historique v3 pour audit.

## 7. Plan de mise à jour après validation finale (bloque fusion/dispatch)

- DEV-02 : contrats v4, registre 14 IDs, état NORMAL/DEGRADED_CYD, règle faute active vs bloquante, snapshot et flags, nouveaux schémas.
- DEV-04/06/08/18 : geste PS et indicateur qualifiés, transitions FAILSAFE/ARM et verrouillage ; gain/profile/FFB prefs ; STOP prioritaire et aucun maintien palette.
- DEV-09 : transition progressive de profils et plafond, garde et qualification ; conserver fixtures figées historiques et ajouter traces.
- DEV-11/13 : frein proportionnel qualifié, cap et priorité, pas de reverse ; courbes calculées station, double cap véhicule.
- DEV-14/15/16/17 : NVS préférences, 14 paramètres, défilement Rapides, accès armé restreint, données v4, écran dégradé sans navigation aveugle.
- DEV-19/20 : oracles numériques exhaustifs, simulation défauts/modes, transitions, coupures NVS, rejeu, version v4, aucune preuve physique supposée.
- DEV-21/22/23 : qualifier matériel, FFB en roulant seulement après banc, frein sans reverse, indication indépendante et retour normal ; audit indépendant avant roulage. Si non qualifié, garder verrouillage.
- DEV-01 : préflight Node réel avant lancement (script v3 actuel + nouvelles vérifications, puis v4 après propagation), licence et inventaire dépendances tiers ; identifier matériel en parallèle sans inventer mesures.
- DEV-24 : inclure LICENSE et notices ; aucune publication sans autorisation.

Fichiers à synchroniser : AGENTS.md, README.md, docs/{contracts,protocol,safety-matrix,parameters,driving-profiles,force-feedback,ui-preview,dashboard,calibration,diagnostics,simulation,log-format,test-plan,decisions,HERMES,launch-hermes,ROADMAP}.md, config/parameters.json, docs/dev-tasks.json, dispatch-plan.json, wireframes, fixtures contracts/parameters/safety/system et script de vérification ; conserver références historiques FFB/profils. Les trois dépendances approuvées peuvent être appliquées sans autre modification du DAG. Contrôler 24 IDs, 49 liens, 10 vagues, 8 tâches max, portes 08/21/23. Les valeurs de qualification sont inconnues tant que matériel non mesuré. Aucun nouveau ticket ni fonctionnalité hors QCM.

**À valider par le propriétaire** : pas 5 des courbes, temporisation/rampes FFB (500 ms/0,05/s/250 ms), accès Rapides armé limité, PS 2 s + indicateur indépendant et FFB OFF dégradé, acquittement FFB après FAILSAFE, autosave 750 ms désarmé et confirmation de sauvegarde des réglages armés après SELECT, version wire 4, attribution copyright MIT. Si non approuvés, ajuster proposition avant propagation. Ne pas lancer Hermes depuis cette branche de revue.
