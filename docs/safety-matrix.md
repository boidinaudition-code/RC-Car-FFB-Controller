# Matrice de sécurité — v1.2, compatible contrats v4

**Évolution propriétaire du 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md) requis pour la prochaine cible. Les interdictions IMU distante ci-dessous décrivent le socle v4 historique uniquement ; l'extension v5 reste à geler par DEV-02 avant S1. Les autres opérations véhicule restent exclusivement locales, aucune commande d'actionneur distante.


**Statut : spécification de conception du 11/12/2026, à revoir dans DEV-02/04/22.** Complément normatif de [contracts.md](contracts.md). Aucun firmware ni essai matériel validé. Ce document fixe les transitions et oracles de test ; il ne constitue pas une garantie de sécurité fonctionnelle certifiée. Les trois portes humaines, le DAG de 24 tickets, les plafonds et le matériel restent inchangés.

## 1. Invariants et autorités

- La station S3 est seule habilitée à demander ARM/RUN et émettre la consigne FFB ; la voiture S3 est seule habilitée à appliquer les PWM et possède son propre interverrouillage local. Le CYD ne demande jamais ARM, RUN, PWM ou FFB. La vidéo Caddx est indépendante, ne prouve pas une liaison saine.
- En BOOT, DISARMED, FAILSAFE et ARM_PENDING station : RUN interdit, FFB demandé zéro et effets arrêtés. Voiture ARMED avant premier RUN : traction neutre, direction sûre ; le mot ARMED seul ne permet pas une sortie. Le [registre des paramètres](parameters.md) ne permet aucune modification de ces interverrouillages. En exploitation, la traction n'est autorisée que sur RUN accepté frais, session et santé valides et état ARMED. Aucun état restauré depuis NVS.
- ESC au neutre **calibré** en arrêt si backend sain et profil vérifié ; jamais présumer que 1500 µs est le neutre réel. Direction recentrée à pente bornée si profil et backend sûrs. Si PWM non fiable, profil inconnu, reset ou alimentation absente : inhiber les sorties si possible, état PWM inconnu ; une sortie absente ne garantit pas l'arrêt. Jamais de freinage automatique non qualifié ni de reverse. Si perte PWM laisse la traction active, protection indépendante obligatoire avant tout roulage.
- FFB = 0 immédiatement dans la logique lors d'un arrêt ou Carré, sans limiteur de pente ; purger les anciennes forces, writer unique, priorité STOP/arrêt d'effet même file pleine. USB inaccessible = arrêt demandé mais non confirmé, coupure physique 24 V disponible. Aucun couple en mode normal désarmé. Le plafond de banc 50 millièmes, maximum 150 après validation explicite, gain relatif et clamp final restent obligatoires.
- Limite accélération station <=20 % course calibrée ET plafond local voiture <=20 %, les deux indépendants ; frein prioritaire (au-delà de zone morte calibrée), neutre par défaut. Ne jamais augmenter une limite de sécurité armé ou en attente. Hausse gain et transition profil armé NORMAL seulement après qualification v4 ; baisse immédiate, aucun réglage en ARM_PENDING ou DEGRADED_CYD. Carré OFF ne désarme pas si transport et autres conditions restent sains ; la conduite sans FFB est autorisée après ARM volontaire, l'autorisation FFB n'est pas un interverrouillage traction.
- Ne jamais afficher « arrêté » ou une force mesurée sur la seule foi d'un ACK, d'une consigne PWM ou d'un état distant périmé. Véhicule peut rouler en roue libre ; arrêt logique NC ne coupe pas la puissance, arrêt physique de traction et coupure du volant accessibles. Aucun roulage hors portes validées.

## 2. Ordre déterministe d'un cycle

Horloge monotone locale u32, elapsed modulo comme contracts.md ; décisions et écriture sûre bornées, aucune attente d'un mutex, NVS, réseau, UI ou log. Un cycle collecte une image cohérente des niveaux, erreurs latched et derniers messages acceptables ; événement critique capturé même si une transition presse/relâche entre deux cycles. Une perte/overflow critique invalide la source. Ordre :

1. Reset/brownout/initialisation : interdire toutes sorties actives avant init, vérifier matériel et config ; réinitialiser autorisations, historiques et états. Les sorties de boot sont validées sur scope, pas supposées.
2. Évaluer les échéances sur la dernière donnée **déjà acceptée** avant d'accepter des entrées au même instant : à elapsed >= seuil, le défaut gagne ; une trame arrivée exactement à l'échéance ne sauve pas une session active. Les trames arrivées avant l'échéance et effectivement validées sont datées localement à RX ; une file retardée ne doit pas maquiller la fraîcheur. Si réception et traitement non bornés, refuser la donnée trop âgée. STOP local ne dépend jamais du réseau.
3. Évaluer STOP_GT/NC, tous défauts bloquants en ARMED/ARM_PENDING/attente RUN. Cumuler tous bits, appliquer la réaction la plus restrictive. Une trame STOP/DISARM de tuple actif et seq nouvelle, structurellement valide, reste acceptée même sans ACK frais ; un paquet hors tuple, vieux, invalide ou non autorisé ne peut déclencher une action ni rafraîchir un timer. Le timeout autonome reste la protection.
4. Si aucun défaut bloquant : SELECT/DISARM puis perte RUN hors attente initiale. Ensuite Carré OFF (y compris simultané à SELECT/STOP). Carré n'annule pas les autres actions ; verrouille FFB et interdit toute réactivation implicite.
5. Évaluer l'armement uniquement s'il n'y a pas d'arrêt/désarmement, aucun événement de sécurité concurrent, aucun délai expiré, et toutes conditions vérifiées. ARM concurrent à Carré seul est refusé pour ce maintien (aucun ARM différé). Les autres commandes UI ne peuvent jamais produire ARM. Évaluer frein, limites, FFB puis navigation autorisée ; toute transition de sécurité annule l'édition.
6. Appliquer immédiatement les sorties sûres, invalider la session si requis, publier snapshots/logs non bloquants. Les sorties effectives sont déterminées par les interverrouillages, jamais par un écran ni par la seule énumération d'état.

Échéances (inclusives) : commande voiture 120 ms ; télémétrie station 150 ms ; ACK station progressant 150 ms ; ARM_PENDING station 150 ms ; attente premier RUN voiture 150 ms (timeout commande 120 ms également applicable) ; snapshot CYD 500 ms ; rendu sain station 1000 ms ; offre/confirmation 500 ms. START >=1000 ms et neutre continu >=500 ms sont des minima, pas des délais de grâce. Objectif physique radio : délai depuis dernière commande valide jusqu'à PWM neutre <=140 ms, détection et application comprises ; hors temps mécanique. Ne pas additionner deux marges de 20 ms. Seuils de conception du modèle v1 (force-feedback.md) : absence de sample IMU local >=15 ms, imu_age_ms transmis >=30 ms ou invalide -> défaut IMU bloquant même FFB OFF ; retour santé après 200 ms de samples valides et attitude initialisée. Tick modèle hors 1–30 ms -> défaut interne (hors premier tick/arrêt), invalidation autorisation. Les seuils IMU doivent être qualifiés DEV-10/21 ; santé USB selon DEV-05/08 reste à prouver. Tant que santé non démontrable, pas d'ARM. Un heartbeat de tâche seul ne suffit pas.

## 3. États et transitions

Notation : S = station ; V = véhicule ; C = CYD. SAFE = ESC neutre et recentrage borné si calibrés/sains, sinon inhibition et état inconnu. ZERO = demande FFB nulle + arrêt effets prioritaire, pas preuve physique. Session invalidée = oublier tuple/ACK/ARM/RUN, nouveau nonce/epoch, aucun ancien paquet accepté ; envoyer une seule demande STOP/DISARM prioritaire avec ancien tuple si encore disponible, puis abandon (si perdue, timeout V). Ne pas attendre ACK pour arrêter.

### Station

| État courant | Condition prioritaire | État suivant | Action |
|---|---|---|---|
| BOOT | autotests et configuration requis valides, aucune cause bloquante | DISARMED | ZERO, aucune RUN, FFB autorisation OFF ; verrou si marqueur non clôturé/ambigu ou cause de défaut, START relâchement obligatoire ; liens initiaux non sains |
| BOOT | autotest/config/reset dangereux | FAILSAFE | ZERO, aucun ARM, diagnostic |
| DISARMED | liaison/USB/CYD initialement absents, aucune exploitation précédente | DISARMED non prêt | ZERO, ARM interdit, diagnostic/handshake ; défaut explicite si panne connue |
| DISARMED | GT ou défaut local explicite bloquant (config, IMU, FFB transport, interne, alimentation, NC distant confirmé, etc.) | FAILSAFE | ZERO ; invalider session lors du front de défaut, puis diagnostics seulement |
| DISARMED | START maintien complet et toutes conditions valides | ARM_PENDING | un ARM neutre, RUN=0, ZERO, deadline 150 ms |
| DISARMED | START refusé, déjà tenu au boot, page/édition/axes non neutres ou santé insuffisante | DISARMED | motif, aucun ARM, consommer maintien jusqu'à relâchement |
| ARM_PENDING | télémétrie ARMED fraîche du tuple, ACK ARM ou suivant valide avant échéance, santé, axes toujours neutres | ARMED | autoriser RUN ; FFB seulement en NORMAL, préférence ON, qualification et marqueur relu, sans verrou |
| ARM_PENDING | mouvement volant/pédales avant confirmation, refus voiture, délai, défaut ou STOP | FAILSAFE | ZERO, STOP, invalider ; jamais envoyer neutre fictif pour masquer une entrée déplacée |
| ARMED | STOP/défaut bloquant/retour V FAILSAFE ou inattendu DISARMED | FAILSAFE | ZERO, STOP, invalider |
| ARM_PENDING ou ARMED | SELECT sans défaut concurrent | DISARMED | ZERO, DISARM, invalider ; état V UNKNOWN jusqu'à nouvelle confirmation |
| ARMED | Carré seul, aucun autre défaut | ARMED | ZERO, FFB verrouillé ; RUN encore permis si autres conditions satisfaites |
| ARMED NORMAL | baisse gain | ARMED | clamp immédiat, RAM uniquement |
| ARMED NORMAL | hausse gain qualifiée, transition profil qualifiée ou luminosité qualifiée | ARMED | appliquer règles v4 ; RAM uniquement, aucune hausse cap |
| ARMED | hausse/transition/luminosité non qualifiée, effet individuel/courbe/limite/calibration ; ou toute édition en DEGRADED_CYD | ARMED | refus sans changement |
| FAILSAFE | cause toujours présente ou santé/neutralité/release non prouvés | FAILSAFE | ZERO, diagnostic ; ne pas recréer une session à chaque cycle ; seule exception de récupération CYD ci-dessous |
| FAILSAFE | seul CYD_INVALID actif ; V DISARMED frais, autres interverrouillages et indicateur qualifiés/sains, neutre >=500 ms, PS frais >=2000 ms puis relâché, START/GT/SELECT relâchés | DISARMED DEGRADED_CYD | ZERO, conserver faute active CYD, nouveau START obligatoire |
| ARMED DEGRADED_CYD | retour CYD sain seul | ARMED DEGRADED_CYD | FFB OFF, aucune navigation ; retour NORMAL après SELECT confirmé |
| DEGRADED_CYD | perte indicateur ou toute autre faute bloquante | FAILSAFE NORMAL | ZERO/STOP, invalider mode/session ; nouvelle récupération obligatoire |
| FAILSAFE | causes actives disparues, liens et configs sains, V DISARMED frais, axes neutres >=500 ms, START relâché, GT/SELECT relâchés, cycle distinct de l'arrêt | DISARMED | ZERO, aucune ARM ; nouveau front START exigé, pas de réactivation FFB implicite |

SELECT en DISARMED annule édition, reste DISARMED, bloque ARM du même cycle ; si session valide, DISARM/invalidation au front (pas répétition). GT en DISARMED crée FAILSAFE, même sans lien. Carré verrouille FFB et préférence RAM OFF. Acquittement après FAILSAFE/coupure uniquement DISARMED sain, jamais de force en résultat ; préférence ON relue et session clôturée permettent FFB seulement après ARM neuf confirmé qualifié en NORMAL. Release START = observation d'un niveau valide relâché après boot/perte USB/refus/arrêt ; un START maintenu pendant récupération ne déclenche jamais ARM. Toute sortie de FAILSAFE consomme le cycle : aucun ARM simultané.

### Voiture

| État courant | Condition prioritaire | État suivant | Action |
|---|---|---|---|
| BOOT | autotest/profil/PWM/NC/IMU sains | DISARMED | SAFE ; aucune session persistée |
| BOOT | défaut local | FAILSAFE | SAFE/inhibition, aucun ARM |
| DISARMED | HELLO/OFFER/CONFIRM valide | DISARMED | SAFE, nouvelle session sans autorisation RUN |
| DISARMED | ARM valide, session fraîche, neutre commandes >=500 ms, config/IMU/NC/PWM sains, ARM non déjà consommé | ARMED attente RUN | SAFE, ACK, délai 150 ms ; aucun mouvement |
| DISARMED | ARM invalide au niveau interverrouillage (non neutre, défaut, etc.) | DISARMED ou FAILSAFE si défaut | SAFE, invalider session ; pas de mise en file ARM |
| DISARMED | RUN sans ARM accepté | DISARMED | SAFE, invalider session ; aucun mouvement |
| ARMED attente RUN | COMMAND neutre, pas de RUN/ARM, avant échéance | ARMED attente RUN | SAFE ; ne pas réinitialiser deadline |
| ARMED attente RUN | premier RUN frais, santé, délai non expiré | ARMED RUN actif | appliquer consignes bornées ; aucune traction sans RUN |
| ARMED attente RUN | STOP/défaut/ARM supplémentaire/échéance/mouvement sans RUN | FAILSAFE | SAFE, invalider |
| ARMED RUN actif | RUN frais, santé locale | ARMED RUN actif | consignes bornées, frein prioritaire |
| ARMED RUN actif | STOP/défaut/timeout | FAILSAFE | SAFE, invalider |
| ARMED RUN actif | DISARM ou absence RUN sans défaut | DISARMED | SAFE, invalider |
| FAILSAFE | cause locale active ou absence de session/neutralité valide | FAILSAFE | SAFE, diagnostic ; handshake permis si sorties sûres |
| FAILSAFE | cause locale disparue, session neuve, commandes neutres sans ARM/RUN/STOP/DISARM pendant >=500 ms, cycle distinct | DISARMED | SAFE, aucune ARM ; preuve START release reste station, jamais inférée par V |

La voiture n'exige pas un capteur START inexistant. La station transmet les axes effectifs (après zones mortes et limite), sans RUN, pendant la récupération ; elle ne prétend pas que les pédales physiques sont neutres quand elles ne le sont pas. Station contrôle la neutralité **avant** courbes et limite accélération (cap=0 ne masque pas une pédale pressée), V contrôle les valeurs reçues ; le frein et la direction restent également à zéro. Voiture et station ne doivent pas attendre mutuellement leur sortie de FAILSAFE : V récupère d'abord sur preuve locale + session + commandes neutres, S attend ensuite V DISARMED frais et ses propres conditions. Pendant cette récupération, S continue le flux diagnostic/non-RUN, même si V rapporte encore FAILSAFE et les causes latched ; ne pas renvoyer STOP ou invalider en boucle pour ces mêmes causes. Tout nouveau front GT/SELECT ou nouveau défaut bloquant distinct reste prioritaire. V ne considère pas les bits latched comme une cause active ; S ne les efface pas avant son propre retour sûr.

En DISARMED/FAILSAFE, timeout d'une session existante invalide le tuple et interdit ARM ; reste état sûr (FAILSAFE conservé si déjà présent), pas de boucle de renouvellement sur faute persistante. Le premier établissement de lien n'est pas un succès de conduite. Lorsqu'une cause disparaît, conserver les bits de la faute passée dans le journal ; dans FaultMask live, les causes actives restent visibles, causes latched d'arrêt effacées seulement lors de transition sûre DISARMED. Les défauts historiques de reset sont journalisés et ne bloquent pas éternellement : autotests et validation explicite de la cause requise pour récupération.

## 4. Matrice des défauts

Bits FaultMask de contracts.md, inchangés. Tous les bits actifs sont conservés ; la cause affichée n'écrase jamais le masque. « STOP distant » : bit0 STOP_GT signifie pression GT réelle côté station, **demande STOP reçue** côté V (origine exacte non transportée) ; ne pas prétendre avoir identifié GT côté V. V expose STOP_NC uniquement pour son contact local. Un défaut propagé peut provoquer STOP distant et une cause locale distincte. Un paquet invalide isolé n'est pas une faute PROTOCOL_MISMATCH : le rejeter, journaliser ; seulement incompatibilité confirmée du pair (diagnostic explicite) bloque le lien, pas de timer rafraîchi.

| Bit | Cause / détection | Réaction S | Réaction V | Déblocage minimal / preuve |
|---:|---|---|---|---|
| 0 STOP_GT | GT niveau/edge S ; STOP valide V | FAILSAFE + ZERO/STOP | FAILSAFE + SAFE, epoch perdu | relâcher GT, session neuve, neutre ; DEV-08/21 |
| 1 STOP_NC | contact NC ouvert, câble coupé | ZERO/STOP dès télémétrie valide ou timeout | FAILSAFE immédiat local, SAFE | contact sain vérifié ; pas de contournement ; DEV-21 |
| 2 réservé | Aucun défaut associé ; bit toujours zéro en v4 | — | — | Toute trame avec ce bit est rejetée |
| 3 COMMAND_TIMEOUT | dernière commande valide >=120 ms V | STOP dès état reçu ou timeout retour | SAFE, invalider session, FAILSAFE si actif | session fraîche, neutre ; scope <=140 ms DEV-21 |
| 4 TELEMETRY_TIMEOUT | retour valide >=150 ms S | FAILSAFE + ZERO/STOP, V UNKNOWN | STOP ou timeout autonome | télémétrie fraîche, nouveau tuple ; DEV-20/21 |
| 5 ACK_TIMEOUT | pas d'ACK progressant >=150 ms S | FAILSAFE + ZERO/STOP | STOP ou timeout | ACK vérifiés, nouveau tuple ; DEV-20/21 |
| 6 USB_INVALID | detach, format inconnu, backend malsain, overflow critique S | ZERO, STOP ; FAILSAFE si actif | STOP/timeout | HID santé et release START prouvés ; DEV-08 |
| 7 IMU_INVALID | saturation, I2C, non fini, orientation/calibration ou âge invalide | ZERO/STOP ; FAILSAFE | SAFE local immédiat, ARM bloqué | nouvelles données saines et calibration ; DEV-10/21 |
| 8 CYD_INVALID | rendu sain absent >=1000 ms, reboot/epoch nouveau intégré, panne driver confirmée | ZERO/STOP, FAILSAFE si actif | STOP/timeout | nouveau rendu sain ou récupération PS explicite qualifiée v4 ; jamais réarmement automatique ; DEV-17/21 |
| 9 CONFIG_INVALID | NVS sans record compatible, calibration/limites absentes, échec critique | ZERO/STOP, ARM bloqué | SAFE/inhibition, ARM bloqué | record valide relu et calibration vérifiée ; DEV-14/21 |
| 10 PWM_UNSAFE | backend ou niveau/impulsion non conforme | ZERO/STOP | inhibition si PWM non fiable ; état inconnu | mesure et correction ; DEV-11/21 |
| 11 POWER_FAULT | rail/brownout détecté, pas tension batterie inventée | ZERO si encore alimentée ; STOP si possible | inhibition si possible ; perte puissance non confirmable | alimentation stable et cause résolue ; DEV-21 |
| 12 SESSION_LOST | tuple invalidé, échec handshake actif ou reboot pair | ZERO/STOP, UNKNOWN si perdu | SAFE, aucun ancien RUN | tuple neuf et preuves saines ; DEV-12/20 |
| 13 WATCHDOG_RESET | cause reset enregistrée | BOOT puis FAILSAFE/diagnostic, ZERO | BOOT puis FAILSAFE/diagnostic, SAFE | autotests et cause traitée, nouveau ARM ; DEV-08/21 |
| 14 PROTOCOL_MISMATCH | incompatibilité confirmée | ZERO, ARM bloqué | SAFE, ARM bloqué | firmware compatible, session neuve ; DEV-03/20 |
| 15 FFB_TRANSPORT | transfert/arrêt backend en erreur S | ZERO demandé, STOP, aucune force confirmée | STOP/timeout | vérifier backend et arrêt 24 V accessible ; DEV-07/08 |
| 16 INTERNAL_FAULT | assertion/invariant, overflow, watchdog santé, erreur critique inconnue | ZERO/STOP | SAFE/inhibition | diagnostic et cause corrigée ; DEV-04/22 |

Les timers station en absence de première donnée bloquent ARM ; ils ne provoquent pas une boucle FAILSAFE permanente durant initialisation. Pendant ARMED/ARM_PENDING une santé non prouvée est bloquante, sauf CYD_INVALID seul en mode DEGRADED_CYD déjà acquis et indicateur sain. DIAG ne rafraîchit pas SNAPSHOT ; un UI_STATUS non progressant ne rafraîchit pas le rendu sain. Le CYD affiche station indisponible après 500 ms sans snapshot valide ; cela ne signifie pas que la voiture est déjà neutralisée, la station surveille son propre délai 1000 ms. Pas de tension accu mesurée -> validité false, pas POWER_FAULT à elle seule.

### Priorité de Reason (premier motif applicable)

Pour fautes actives ou latched de l'arrêt : STOP_GT/STOP_NC -> STOP(1) ; PWM_UNSAFE/POWER_FAULT -> PWM_POWER(8) ; WATCHDOG_RESET/INTERNAL_FAULT -> INTERNAL(21) ; SESSION_LOST -> SESSION(9) ; COMMAND_TIMEOUT/TELEMETRY_TIMEOUT/ACK_TIMEOUT/PROTOCOL_MISMATCH -> LINK(3) ; USB_INVALID/FFB_TRANSPORT -> USB(4) ; IMU_INVALID -> IMU(5) ; CYD_INVALID -> CYD(6) ; CONFIG_INVALID -> CONFIG(7). Pour refus sans faute : START_RELEASE_REQUIRED(22), NOT_DISARMED(10), NOT_DRIVE_PAGE(12), EDIT_ACTIVE(13), NOT_CALIBRATED(14), NOT_NEUTRAL(11), LINK(3), FFB_LOCKED(18) si demande de réactivation refusée, OUT_OF_RANGE(15), UNSUPPORTED(16), SAVE_FAILED(17), BUSY(20) selon opération. ARM_TIMEOUT(19) si délai ARM expiré sans cause plus prioritaire ; journaliser même si SESSION_LOST masque le motif. Aucune renumérotation des codes actifs ; motif 2 réservé.

## 5. Situations combinées et exigences temporelles

| Situation | Résultat requis |
|---|---|
| GT + START, GT + SELECT, NC + RUN | STOP/FAILSAFE gagne, aucun ARM/RUN ; tous défauts conservés |
| SELECT + START, SELECT + édition | DISARM, aucun ARM, annuler édition |
| Carré + hausse gain ou profil | ZERO, verrouillage FFB, hausse refusée ce cycle |
| Carré + START | FFB OFF, ARM refusé pour ce maintien ; nouveau front nécessaire |
| Relâchement palette + télémétrie/ACK expirés | FAILSAFE, bits télémétrie/ACK, raison LINK (palette sans effet) |
| STOP valide avec ACK absent/périmé | traiter STOP si tuple/seq/structure valides |
| STOP ancien tuple ou seq dupliquée | rejeter ; ne rafraîchit pas timer, timeout local si perte réelle |
| RUN reçu exactement à 120 ms | timeout gagne, aucun RUN réactivé |
| ACK progresse mais télémétrie invalide, ou inverse | aucune santé globale, délais indépendants |
| Réapparition radio et START maintenu | nouvelle session désarmée, aucune ARM tant que relâchement puis nouveau maintien |
| Reboot voiture avec station ARMED | ancien tuple rejeté, aucune traction au boot ; S arrête sur timeout/retour incohérent |
| Reboot station avec voiture ARMED | FFB zéro demandé au boot, V timeout même si HELLO nouveau nonce ; pas de reprise |
| Panne CYD et UART encore actif | heartbeat non lié au rendu rejeté ; timeout de rendu |
| Perte 5 V voiture avec ESC toujours alimenté | logiciel non exécutable, PWM inconnu ; exigence preuve arrêt ou dispositif indépendant |
| Perte USB/24 V avec force en cours | consigne logique zéro, effet réel non confirmé ; contrôle coupure physique |
| Échec NVS pendant édition | dernier record valide conservé ; pas d'ARM si validation critique échouée |
| Annulation après baisse FFB puis défaut | jamais remonter limite automatiquement ; ZERO prioritaire |
| Frein et accélérateur ensemble | frein domine, ESC neutre si frein non qualifié ; jamais reverse |
| Saturation IMU + STOP NC | SAFE immédiat, bits IMU et NC, raison STOP |
| Panne log/UI ou file saturée | arrêt hors file ordinaire ; si événement critique perdu, défaut source et arrêt |
| Wrap timer ou seq | mêmes seuils, aucune ancienne autorisation restaurée ; delta modulo défini |

## 6. Modes de banc et validation physique

Mode diagnostic par défaut : aucune traction ni FFB, mocks et traces possibles. Le service passif de calibration isolé peut réparer CONFIG_INVALID initial (ou défaut réparable de liaison/IMU initiale) sans quitter FAILSAFE ; aucune RUN/ARM, aucun FFB actif, aucun masquage de faute, STOP ou nouveau défaut annule. Les autres défauts critiques bloquent. Voir calibration.md ; l'état normal n'autorise jamais les sorties de test, seul le lease local dédié qualifié le permet. Le mode banc volant seul (DEV-08) est **distinct de l'exploitation** : aucune radio RUN, aucune connexion véhicule, autorisation opérateur explicite, sortie bornée à 50 millièmes max, commande d'arrêt accessible et coupure 24 V ; protocole de test limité, aucune réactivation automatique, échec -> diagnostic. Les règles du mode actif sont définies dans [calibration.md](calibration.md) : autorisation locale séparée bench_test_allowed, lease 250 ms, renouvellement <=100 ms, durée 5 s max, un actionneur, isolation physique, STOP/NC et défaut prioritaires ; qualification matérielle obligatoire avant activation. Interface service et preuves dans [diagnostics.md](diagnostics.md) ; tant que non qualifiées, diagnostic passif uniquement. Pas de test actif implicite par édition ou menu. Mode banc sans CYD ne permet jamais roulage.

DEV-21 : moteur déconnecté, vérifier impulsions, alimentation, NC, frein, timeout, reset et pertes ; ne pas se fier aux logs de consigne. Si neutralisation non garantie en perte PWM/5 V, arrêt traction indépendant dimensionné et revalidation obligatoires. DEV-23 : seulement après G1/G2/G3, propriétaire, faible vitesse, espace privé fermé à vue, coupures accessibles. Aucun essai de défaut en pleine vitesse. Les mesures de la CAO M8/M9 restent nécessaires avec boîtier monté.

La console locale ne dispose d'aucune commande ARM/RUN ni d'écriture PWM brute. Les essais actifs passent exclusivement par le lease qualifié de diagnostics.md ; STOP local prioritaire, aucune attente de log, token/seq invalides annulent le lease.

## 7. Scénarios de test et critères de clôture

[Scénarios JSON](../tests/fixtures/safety/scenarios-v1.json) : oracles synthétiques, non exécutés. Harness natif DEV-04 doit injecter horloge, état initial, santé, entrées/événements et messages acceptés/rejetés ; vérifier états, sorties, masques, invalidation session, demandes ARM/STOP, refus et absence de reprise. DEV-20 rejoue les interactions S/V/C avec transports factices ; DEV-03/12 valide codecs, session et ACK ; DEV-08/21/23 reproduisent uniquement scénarios physiques autorisés. Les tests de transition ne remplacent pas une validation du transport.

Propriétés à vérifier automatiquement sur séquences aléatoires, toutes combinaisons de défauts et frontières t-1/t/t+1 : aucun RUN sans ARM confirmé ; aucun FFB actif hors autorisation ; aucun dépassement plafond ; STOP/défaut dominant ; aucun timer rafraîchi par trame invalide ; après perte/reset/reconnexion aucune reprise sans nouveau geste ; inconnues affichées comme telles ; aucune écriture NVS par cran ; aucun effet critique bloqué par rendu/log. Les assertions portent aussi sur sorties et demandes (pas seulement états). Conserver graines, traces, firmware SHA et résultats. Aucune couverture exhaustive de matériel revendiquée.

DEV-02/04 : revue indépendante des règles et des oracles avant implémentation ; DEV-22 : revue code, preuves physiques et défauts résiduels. La matrice doit être mise à jour en même temps que contracts.md si arbitrage change ; aucun agent ne peut affaiblir une limite pour faire passer un test.

## Décision de conduite sans maintien
Après ARM volontaire, l'autorisation reste latched jusqu'à SELECT, GT, NC ou défaut bloquant. Les deux palettes n'ont aucune fonction de conduite. Le relâchement des mains ou une incapacité du pilote n'est plus détecté par une commande de présence ; une entrée HID valide mais maintenue peut continuer à commander la voiture. Conduite à vue, zone dégagée, STOP et coupures physiques accessibles ; aucune garantie d'immobilisation instantanée. Le lease local des essais de banc reste indépendant. DEV-02/04/20/22 doivent revoir ce risque et DEV-08/21/23 qualifier les arrêts.

## Extension normative v4 — mode et réglages

[driving-v4.md](driving-v4.md) précise les transitions. Les tableaux de base s'appliquent en NORMAL, sauf exception explicitée ici : à première panne CYD, STOP/FAILSAFE obligatoire ; récupération V d'abord puis demande PS fraîche 2 s + relâchement, seul CYD_INVALID actif, indication indépendante qualifiée et tous autres interverrouillages sains, neutre 500 ms, V DISARMED confirmé. Station passe DISARMED/DEGRADED_CYD, garde bit8 actif, consomme cycle et exige START neuf. En dégradé, FFB zéro, aucune édition, aucune écriture de préférence, aucune reprise automatique. Toute autre cause, perte de l'indicateur, STOP/SELECT/reboot termine l'autorisation. CYD rétabli ne change ni mode ni FFB ; retour NORMAL après SELECT confirmé et rendu sain, sinon nouvelle récupération. Historique de défaut non effacé artificiellement. Aucun changement de sécurité V. En NORMAL ARMED, seulement hausse gain qualifiée, switch qualifié et luminosité qualifiée ; effets individuels et courbes désarmés. La perte de qualification en cours de transition arrête FFB et désarme si santé douteuse ; aucun retour forcé vers une valeur plus élevée. Les oracles v4 complètent les 69 cas de base (S17 concerne qualification absente). Le marqueur de session non clôturée et autosave sont spécifiés dans driving-v4.md ; aucune force avant ARM confirmé. Le registre de fautes conserve 16 bits actifs, pas de nouveau code.
