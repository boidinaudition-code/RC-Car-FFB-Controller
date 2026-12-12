# Plan de validation / feuille de route

**Évolution demandée le 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md), 10 étapes, sans PC en usage normal. Socle v4 inchangé pour reproductibilité ; extension v5 à geler/revoir avant S1. Aucun lancement d'agents ni validation matérielle.


Aucun test matériel exécuté. La [matrice de sécurité](safety-matrix.md) et les [69 oracles historiques adaptés + oracles v4 synthétiques](../tests/fixtures/safety/scenarios-v1.json) sont les références pour DEV-04/20 et les essais physiques autorisés. Les oracles ne sont pas un rapport d'exécution. Cocher uniquement après preuve et consigner version, logs, mesure, matériel, résultat et corrections.

## M0 — inventaire
- [ ] Photographier étiquette Rustler, variante 2WD/4WD, ESC, servo, batterie NiMH 6 cellules confirmée, prise, alimentation DFGT. Noter tension BEC à vide et avec servo. Mesurer PWM d'origine neutre et limites via analyseur logique, déterminer seuil haut et mode de freinage.
- [ ] Vérifier volant/pédales avec alimentation d'origine et S3. Identifier les axes, boutons et capacité FF_CONSTANT. Établir plage souhaitée.
- [ ] Relever courant ESP32/IMU, marge buck et protection accu ; vérifier possibilité de déconnecter traction facilement.

## M1 — volant seul
- [ ] Diagnostic USB S3 : mode natif, axes séparés, neutral, direction positive gauche, boutons GT STOP, SELECT et START ; palettes sans effet. Calibration persistée.
- [ ] Couper autocenter, couple +/-5 % puis retour zéro. Vérifier sens. Test de retour à zéro sur fin d'effet, kill processus, unplug USB ; noter si bloc 24 V doit être coupé.
- [ ] Injecter données synthétiques, vérifier limites FFB, filtre, signes, pas d'oscillation et zéro immédiat sur erreur.

## M2 — radio / IMU seule
- [ ] Deux ESP32, appairage chiffré, données fictives ; journaliser 10 min à 50 Hz. Mesurer RTT p50/p95/p99 et pertes, cible RTT p95 <50 ms et pertes <1% sur banc ; aucun délai de commande dépassant timeout sans désarmement.
- [ ] Tests CRC, longueur, version, valeurs hors plage, doublons, ordre inversé, séquence wrap, reboot station/voiture, changement session, ACK bloqué. Vérifier stop et pas de réarmement seul.
- [ ] IMU immobile gyro proche de zéro (cible <1 deg/s après calibration), norme accel brute proche de g (±0,5 m/s²), orientation vérifiée par rotations à la main. Tester déconnexion IMU et saturation.

## M3 — alimentation et PWM sans moteur
- [ ] Accu débranché, vérifier continuité, polarité, absence court-circuit, BEC séparé du 5 V. Mesurer buck 5 V et 3V3 sous charge, vérifier reset ESP sans à-coups.
- [ ] Mesurer GPIO4/5 sur scope : période, largeur, sortie au boot et arrêt ; tester compatibilité niveau logique. Ne connecter d'abord qu'un servo sans charge, puis servo direction roues levées ; arrêter avant butée.
- [ ] Moteur déconnecté : connecter ESC, vérifier neutral et armer selon manuel exact. Stop local ouvert, câble débranché, radio coupée, hôte tué, USB unplug, ESP reset, batterie logique coupée, IMU unplug. Chaque cas doit retirer l'autorisation de traction (DISARMED ou FAILSAFE selon matrice) ; mesurer neutre/absence PWM suivant cas et réponse réelle ESC. Si perte PWM ou 5 V laisse la traction active, protection indépendante obligatoire avant roulage. Cible timeout radio <=120 ms + un cycle PWM <=140 ms, hors temps mécanique de freinage ; tester avec un chronomètre instrumenté, pas à l'œil.

## M4 — moteur / roulage très lent
- [ ] Roues levées, zone dégagée, moteur reconnecté. Profil ESC sans marche arrière si possible, limite logicielle 20 %, pas de marche arrière, test accélération + frein priorité. Observer courant/tension, servo sous charge, brownouts ; arrêt physique accessible.
- [ ] Au sol à vue, espace privé fermé, sans public/animaux, assistant de sécurité conseillé. Petits cercles, lignes droites, arrêts. Tester FFB 5 % puis 10–15 % uniquement si stable. Comparer r et ay avec sensations, pas de correction automatique servo.
- [ ] Mesurer portée et pertes à distance progressive, à faible vitesse ; conserver marge et arrêter si dégradation. Essais VTX éteint/allumé pour EMI, aucune modification vidéo. Cible latence capteur→application FFB p95 <100 ms (mesure horodatée synchronisée ou écho et instrumentation).
- [ ] Vérifier frein à basse vitesse, perte radio et coupure hôte en zone sécurisée. Ne pas faire d'essai de perte de contrôle en pleine vitesse.

## M5 — station autonome
- [ ] ESP32-S3 N16R8 USB Host : VBUS, énumération, mode natif, axes, compatibilité réelle bibliothèque.
- [ ] Capture usbmon sous Linux, reproduire force constante et stop à faible niveau. Test blocage firmware / watchdog, expiration réelle d'effet, reprise USB désarmée.
- [ ] Valider le S3 seul, puis refaire les tests intégrés avant toute augmentation du couple.

## M6 — options
Vitesse de roue, télémétrie batterie adaptée chimie, mesure courant direction, retour radio classique, boîtier résistant aux projections, profils asphalte/terre. Ces améliorations ne sont pas des prérequis V1.

## M7 — tableau de bord (peut commencer avec snapshots synthétiques)
- [ ] Identifier révision CYD, driver et rotation ; tester affichage 320x240, couleurs, lisibilité, mémoire, 10–20 Hz sans saccade, luminosité.
- [ ] Vérifier UART remappé et broches (USB-UART réservé flash/diagnostic), alimentation stable, perte de liaison, CRC, trames tronquées, redémarrage CYD/maître, état périmé et STOP. Tester avec données synthétiques.
- [ ] Mapper chaque bouton DFGT en mode natif (molette crans, Enter, D-pad, GT STOP, SELECT, START et palettes réservées). Contrôler que STOP/SELECT restent prioritaires sur toutes les pages.
- [ ] Gain utilisateur 0/30/100 % respecte plafond maître (Umax initial 0.05), hausse armée uniquement qualifiée, baisse immédiate, transition profil qualifiée, persisté seulement désarmé, aucun réarmement au retour de l'écran. Mesurer temps de boucle FFB avec et sans affichage.
- [ ] Boîtier : gabarit puis coupon puis intégration ; avant tout FFB avec boîtier monté, valider fixation positive, jeu couronne/mains/palettes hors tension, accès câbles et coupure électrique. Puis chauffe, radio et FFB sur banc selon M9. G1 peut être réalisé sans boîtier monté. Suivre hardware/enclosure/README.md. Aucun roulage avant revalidation M1–M4.

## M0bis — preuve USB autonome prioritaire (en parallèle de M1)
- [ ] DFGT seul sur S3, sans liaison véhicule : relever PID, descripteurs et captures de chaque axe/bouton, y compris crans de molette. Identifier le format natif et vérifier le décodeur spécifique sur captures. Ne pas supposer la compatibilité générique LogiWheelHost.
- [ ] Comparer les vecteurs de rapports FFB avec DFGT Control et capture Linux ; tests unitaires sans matériel, puis banc à 5 % maximum. Vérifier arrêt de tous les effets et zéro, signe, retour après déconnexion, transfert bloqué et watchdog. Pas de roulage tant que M1–M4 non validés.
- [ ] Diagnostic CYD : axes, boutons, état USB, saturation, profils verrouillés. Tester rejouage de traces hors ligne et journaux horodatés. Si le S3 échoue, bloquer l'intégration et corriger le backend USB. Aucun repli Pi. Voir prior-art.md.

## Ordre normatif v0.4
Voir ROADMAP.md et portes G1 (volant seul), G2 (banc intégré moteur déconnecté), G3 (audit), G4 (roulage propriétaire). La numérotation M historique est une checklist technique, pas un ordre de dispatch.

## Complément matériel v0.6 (portes DEV-08 / DEV-21)
- [ ] Identifier les deux cartes N16R8 reçues, connecteurs USB natif/UART, révision, flash et PSRAM ; flash et logs via pont USB-UART, pas USB natif station en mode host.
- [ ] Avant DFGT : vérifier adaptateur OTG, rôle USB-C, VBUS 5 V sous charge appropriée, limitation/protection et absence de réinjection. Interface externe protégée si échec ; aucun branchement DFGT tant que non validé.
- [ ] Vérifier UART S3 17/18 vers CYD 22/27 sur révision réelle, I2C véhicule 8/9 et PWM 4/5 ; STOP NC GPIO6, LED GPIO7, buffer GPIO10. Mesurer état au boot, reset et perte alimentation, moteur déconnecté.
- [ ] NiMH 6 cellules : mesurer tension accu basse et en charge, MP1584EN ajusté à 5,00 V avant connexion et rails stables sous charge factice puis réelle, courant logique continu/appel, fusible 1 A DC adapté et courbe ; ne pas dépasser limites, pas de 2 A sans justification. Vérifier séparation positif BEC et MP1584EN et débranchement accu avant USB.
- [ ] Reporter toutes mesures dans les preuves des tickets ; ne pas transformer une hypothèse en validation.

- [ ] MP1584EN : consigner réglage à vide, mesure sous 0,6 A environ, balayage tension d'entrée NiMH (8,4 / 7,2 / 6 V et baisse progressive), marge de régulation, transitoires/ondulation, température, démarrage avec 470 µF et 100 nF. Critère rail 4,75–5,25 V, aucun reset ; déterminer limite basse réellement utilisable et bloquer roulage si non conforme. Voir BOARD_PROFILE.md.

## Complément modèle FFB v1
- [ ] Reproduire les 14 traces FFB et 18 assertions offline, ainsi que les 11 contrôles gravité idéaux, via implémentation C++ native ; comparer à tests/fixtures/ffb et registre figé.
- [ ] Vérifier IMU 208 Hz nominal, FIFO, absence de sample >=15 ms, âge transmis >=30 ms, warm-up 200 ms, saturation et retard anti-alias ; aucun effet actif sur invalidité.
- [ ] Mesurer cadence et latence HID, signe, résolution et arrêt réel à faible force ; contrôler oscillations et taux de saturation. Cible capteur->FFB p95 <100 ms à mesurer sur chaîne complète, sans confondre RTT ou âge estimé. Ne jamais augmenter le cap pour corriger une saturation.
- [ ] Voir force-feedback.md, matrice de sécurité et portes DEV-08/21. Référence mathématique offline exécutée ; ces essais firmware et matériels ne le sont pas.

## Complément profils de conduite v1
- [ ] Reproduire les 42 replays comparatifs, 34 assertions et stress 9000 ticks de tests/fixtures/profiles ; conserver références du point 6.
- [ ] Vérifier changement profil désarmé et transition armée qualifiée, résolution DIRTY, courbes globales et calibration indépendantes, aucun reverse.
- [ ] Qualifier sur banc les trois profils à faible force, puis roulage propriétaire après portes validées. Documenter saturation, réponse et résolution HID, arrêter sur oscillation ; ne pas relever le cap pour corriger. Voir driving-profiles.md.

## Complément calibration v1
- [ ] Reproduire 43 calculs et 10 vecteurs binaires de tests/fixtures/calibration/v1.json, exécuter 38 oracles comportementaux, vérifier limites i32 et CRC, identité et invalidation durable.
- [ ] DEV-08 : santé USB, capture stable réelle, plage/sens et axes/pédales indépendants, arrêt FFB et coupure 24 V, aucune force en assistant passif.
- [ ] DEV-21 : moteur déconnecté, identifier servo/ESC, mesurer neutre, butées et mode, NC et perte PWM/5 V ; calibration IMU six orientations, warm-up, sens, qualité. Qualifier lease de banc avant tout essai actif. Aucun PWM brut radio.
- [ ] Première mise en service : réparation isolée sans masquer FAILSAFE, aucun ARM/RUN, aucun réarmement automatique. Procédures et preuves dans calibration.md ; aucune validation physique effectuée par cet ajout.

## Complément simulation système v1
- [ ] Reproduire 25 scénarios/56 assertions de la référence abstraite tests/fixtures/system/v1.json avec config figée ; distinguer preuve modèle et tests natifs.
- [ ] DEV-20 : exécuter harnais C++ avec composants de production, adaptateurs et injections selon simulation.md ; vérifier toutes fixtures et limites temporelles, horloges indépendantes, files, NVS, UART et défauts combinés.
- [ ] CI : conserver seeds, traces et résultats PASS/FAIL/SKIP ; aucune mesure virtuelle substituée à DEV-08/21/23.

## Complément diagnostic v1
- [ ] Reproduire 36 cas syntaxiques, 15 autorisations et 15 scénarios lease de tests/fixtures/diagnostics/v1.json, puis exécuter les 18 oracles d'intégration (UART fragmenté, overflow, STOP, saturation logs, perte maintien, défaut et reboot).
- [ ] Vérifier aucun ARM/RUN, PWM brut, secret ou commande distante ; mesurer débit et latence avec logs/capture, absence de blocage critique.
- [ ] DEV-08/21 : procédures docs/diagnostics.md et modèle evidence/diagnostic-template.md ; qualifier matériel et arrêt, moteur déconnecté, avant essais actifs. Aucun test matériel exécuté.

- [ ] Régression v4 : armer puis conduire sans palette tenue, appuyer/relâcher les deux palettes sans modifier l'autorisation ; GT/SELECT et NC toujours prioritaires, perte USB/radio/IMU/CYD et reset toujours sûrs ; rejet des anciennes trames v1/v2/v3 et bits/motif réservés. Aucun essai roulant sans G1/G2/G3.

## Validation v4 (non exécutée sur firmware)
- [ ] DEV-02/03 : 41 vecteurs v4 (17 valides, 24 négatifs), CRC/COBS, tailles et champs, ancienne version rejetée.
- [ ] DEV-04/20 : tous oracles v4, mode CYD seul avec PS 1999/2000 ms et relâchement, retour écran, défaut combiné, indicateur perdu, START neuf, marqueur FFB et coupures, priorité STOP.
- [ ] DEV-09/14/15/20 : qualifier transition 500 ms, hausse gain 250 ms, slew 0,05/s et baisse immédiate, pas d'écriture armée, autosave 750 ms, profil/courbes globales et pré-neutralité ; comparer référence mathématique.
- [ ] DEV-08/21/22 : vérifier PS et GT/SELECT, indicateur indépendant, transition FFB stable et arrêt réel, frein proportionnel sans reverse sur toutes séquences et perte PWM ; aucun mode/augmentation non qualifiés.

## Complément intégration véhicule et persistance — audit 12/12
- [ ] DEV-14/20 : vérifier record complet, changements de gain par profil, switch et luminosité, échec commit puis ARM refusé, modification OFF pendant commit et comparaison de la relecture. Aucun ARM avec DIRTY/SAVE_FAILED non résolu.
- [ ] DEV-21 : preuves RV2–RV5 et RV6 banc selon [roadmap véhicule](../hardware/vehicle/ROADMAP.md), moteur déconnecté ; orientation/déport IMU, accès arrêt, tenue des accessoires, rails et températures.
- [ ] DEV-22 : revue indépendante des preuves préalables et protocole des essais dynamiques restants. DEV-23 : seulement après G1/G2/G3, réaliser la partie roulante RV5/RV6 puis RV7 propriétaire. DEV-24 archive les preuves ; ne pas exiger RV7 avant le roulage qui permet de la clore.
