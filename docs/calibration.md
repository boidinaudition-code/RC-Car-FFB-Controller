# Calibration — spécification v1.0

**Cible v5 stricte :** [contracts.md §§3.1–3.2/4](contracts.md) et DEC-12 introduisent uniquement le service IMU passif guidé. Les interdictions radio générales de ce socle v4 ci-dessous restent vraies pour tout autre service ; aucune commande servo/ESC, cap, provisioning ni essai actif distant. Records calibration v1 et leurs octets inchangés. La représentation candidate du record ordinaire V2 est désormais fixée dans [components/contracts](../components/contracts/README.md#record-ordinaire-v2--représentation-candidate-figée-pour-dev-14), sans migration implicite ni implémentation de stockage.

**Évolution propriétaire du 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md) requis pour la prochaine cible. Les interdictions IMU distante ci-dessous décrivent le socle v4 historique uniquement ; l'extension v5 reste à geler par DEV-02 avant S1. Les autres opérations véhicule restent exclusivement locales, aucune commande d'actionneur distante.


Préparation point 8, 11/12/2026. Normatif avec contracts.md, safety-matrix.md, parameters.md et force-feedback.md. Valeurs et seuils proposés pour validation, aucune mesure matérielle effectuée. 14 IDs et contrat v4 ; formats binaires des cinq records de calibration v1 et portes humaines inchangés. Aucun ARM, RUN ni force automatique pendant calibration.

## 1. Parcours de première mise en service

1. Vérifier alimentation, USB VBUS, identification matériel, arrêt NC et coupures physiques selon BOARD_PROFILE.md et DEV-08/21. Moteur déconnecté physiquement avant toute calibration véhicule ; roues dégagées, zone libre, alimentation servo maîtrisée. Ne pas supposer neutre 1500 µs.
2. Station : identifier DFGT, descripteurs/axes et boutons réels, vérifier santé USB, plage qualifiée et sens FFB (DEV-08). Calibrer volant puis pédales via CYD. Aucune action FFB pendant ces assistants ; bloc 24 V uniquement selon procédure DFGT qualifiée, tenir les mains hors trajectoire d'auto-calibration.
3. Voiture : identifier servo/ESC/BEC, calibrer direction/ESC, choisir plafond local, orienter/calibrer IMU ; appairage local avec clés uniques. Aucun PWM brut ni commande de calibration sur radio.
4. Redémarrer en mode diagnostic, relire records, vérifier cohérence et santé. Effectuer G1/G2/G3 puis G4 propriétaire. Aucun assistant ne valide une porte humaine.

### Cas du premier démarrage (éviter blocage circulaire)

Le record absent déclenche CONFIG_INVALID et empêche ARM. L'accès passif à la calibration ou à la réparation de configuration est permis en DISARMED **ou FAILSAFE dû uniquement à des causes réparables de configuration/liaison/IMU initiale**, sur station en mode service explicitement isolé (aucune session RUN, véhicule hors tension ou traction physiquement isolée par opérateur). Les autres défauts critiques, STOP, USB/CYD malsain ou perte de santé pendant capture bloquent/annulent. Le masque et l'état FAILSAFE restent vrais, pas de fausse transition DISARMED. Une opération de réparation est distincte d'une édition normale : pas de changement de profil/gain ni ARM. Le CYD peut montrer l'assistant avec bandeau « NON ARMABLE / CALIBRATION » et motif ; STOP et défaut nouveau restent overlay prioritaire. Service local voiture analogue, sans radio active et sans autorisation RUN. Après succès, sortir du service, remettre en place conditions de santé et récupération normale, aucun ARM ni FFB auto. Si une panne n'est pas réparable par l'assistant, procédure locale diagnostic seulement.

## 2. Ergonomie CYD 320×240

Page Système : Calibration > Volant / Pédales ; Véhicule = état + instructions banc. IMU : état seul en v4, assistant complet 10 étapes dans la cible v5 (voir évolution ci-dessus). D-pad haut/bas choisit le sous-écran, Enter ouvre ou capture, Rond annule tout brouillon, Triangle accueil, SELECT/GT annulent et arrêtent selon priorité, Carré OFF verrouille FFB (ne valide pas une capture). START refusé tout le long et exige nouveau relâchement. Aucun tactile, aucune molette nécessaire sauf édition préalable de plage. Calibration passive : FFB OFF, aucune RUN, mode service exclusif. Entrée invalide, déconnexion/reconnexion HID, changement de plage, CYD indisponible ou nouvelle session UI annule les captures. Timeout inactivité 60 s (activité = action utilisateur valide, pas télémétrie), durée totale 300 s, inclusifs. Enter nécessite front frais et relâchement entre étapes ; aucun maintien, aucune avancée automatique.

Sous-page CAL_WHEEL (2), ui_mode SUBPAGE puis CONFIRM à dernière étape :
| step/total | Instruction CYD | Acceptation |
|---|---|---|
| 1/5 | « Centre le volant » | capture centre stable |
| 2/5 | « Tourne à gauche » | capture extrémité gauche sans forcer |
| 3/5 | « Tourne à droite » | capture extrémité droite sans forcer |
| 4/5 | « Reviens au centre » | contrôle retour et sens, pas de correction automatique |
| 5/5 | « Vérifier et sauver » | confirmation explicite, record relu, succès après commit |

Sous-page CAL_PEDALS (3) :
| step/total | Instruction CYD | Acceptation |
|---|---|---|
| 1/5 | « Relâche les pédales » | capture repos des deux |
| 2/5 | « Accélérateur à fond » | capture accel, frein reste repos |
| 3/5 | « Frein à fond » | capture frein, accel reste repos |
| 4/5 | « Relâche les pédales » | contrôle retour des deux |
| 5/5 | « Vérifier et sauver » | confirmation explicite, record relu |

Maître maintient captures et étapes ; step/total existants, reason existant (NOT_NEUTRAL, OUT_OF_RANGE, NOT_CALIBRATED, USB, CYD, SAVE_FAILED, BUSY, etc.), UI_MODE CONFIRM pour revue, VIEW/step=0 après sortie ; candidate/edit_param restent réservés édition ordinaire, 0 ici. Afficher valeurs brutes seulement DIAG valide du même epoch/snapshot, sinon -- ; pas de barre de pourcentage basée sur calibration inconnue. Pas de champ nouveau ni fake validité INPUT_AXES. Confirmation de réussite = retour liste après commit et révision persistée, pas de toast de réussite avant relecture. Le CYD ne décide jamais de la stabilité : affiche étape, motif de refus et instruction « Maintenir puis Enter ». Motif NONE avant première tentative. Appui refusé reste étape, nouvelle tentative explicite ; après défaut annulation complète. Étapes de plage dans réglage ID10, jamais dans assistant de capture.

## 3. Capture, validation et normalisation HID

Utiliser axes bruts i32 décodés et plage logique HID confirmée par descripteur/capture DEV-06/08, pas une plage typique supposée. Chaque capture : fenêtre glissante de 500 ms de données saines et au moins 10 observations distinctes du backend (pas 10 copies de dernière valeur). Si périphérique événementiel, le backend doit prouver la valeur maintenue par lecture qualifiée ou observations de santé+état autorisées et documentées ; sinon bloquer capture, ne pas inventer des rapports. Toutes valeurs dans domaine qualifié. Stable si max-min <= max(2, floor(span_HID*0,005)). Valeur médiane de la fenêtre (moyenne des deux médianes arrondie vers zéro si paire, calcul i64). Ne pas inclure un échantillon absent ou périmé ; la santé réelle du backend reste DEV-05/08. Seuils de conception à qualifier sur DFGT, aucun relâchement automatique.

Volant : raw_min=min(gauche,droite), raw_max=max ; min < centre < max ; chaque demi-course >=20 % du span HID qualifié pour la plage active (pas du descripteur pleine plage si driver réduit réellement la plage ; preuve nécessaire). Asymétrie ratio max(demi)/min(demi) <=1,5 ; centre retour à <= max(2, floor(min(demi)*0,02)) de centre capturé. wheel_invert=1 si gauche<centre, sinon 0. Vérifier l'orientation avec l'opérateur. Pédales indépendantes : |pressed-released| >=60 % span HID qualifié, signe implicite via ordre des valeurs ; pédale non capturée reste dans tolérance repos max(2,floor(span*0,03)), contrôle retour identique ; rejeter axes combinés ou report inconnu. Capture de bruit et butées non validées ne constituent pas calibration. Plage volant et identité HID liées au record. Si mappage physique GT/START/SELECT non prouvé, pas d'ARM même axes calibrés.

Normalisation déterministe, arithmétique i64 avant soustraction/multiplication, division entière tronquée vers zéro :
```text
d = raw - center
s = (d >= 0 ? max-center : center-min)
x = clamp(trunc(1000*d/s), -1000,1000)
if invert: x = -x
p = clamp(trunc(1000*(raw-released)/(pressed-released)),0,1000)
dz = 10*deadzone_pct
deadzone_signed(x,dz) = sign(x)*floor(1000*max(abs(x)-dz,0)/(1000-dz))
deadzone_pedal(p,dz) = floor(1000*max(p-dz,0)/(1000-dz))
```
Rejeter record invalide avant division, raw hors domaine HID -> USB_INVALID ; raw dans domaine mais hors extrémités mesurées -> clamp normal, journaliser dépassements. Zones mortes initiales direction 2 %, pédales 3 %, 0–5 % service uniquement, pas de modification armée. Neutralité avant limite accélération et avant toute courbe future ; direction/pédales doivent valoir 0 après zone morte. Pas de recalage automatique du centre. Le modèle FFB reçoit x normalisé après zone morte, non la position servo.

## 4. Procédures véhicule locales

Aucune commande de service PWM par radio/CYD. Service local USB-UART identifié, alimentation unique conforme BOARD_PROFILE.md, moteur traction physiquement déconnecté, radio RUN désactivée. État normal reste DISARMED/FAILSAFE et run_allowed=false. Diagnostic passif par défaut. Essai actif servo/ESC signal uniquement avec procédure explicitement autorisée par propriétaire, bornes instrumentées **avant** connexion actionneur, arrêt NC sain, sortie stop indépendante du menu, opérateur présent. Ne jamais explorer des impulsions inconnues sur ESC alimenté. Si la connexion USB impose double source non protégée, arrêter et revoir alimentation ; ne pas contourner.

- Servo : roues dégagées, vérifier neutre et sens d'après servo/émetteur d'origine ou instruments, régler palonnier hors tension, mesurer gauche/centre/droite avant butées sans contrainte. Commencer dans enveloppe étroite qualifiée, pas une valeur numérique universelle. Vérifier centre strictement entre bornes, sens inversable, marge mécanique, courant et absence de blocage. Enregistrer trois µs mesurés. Pour x>=0: center + trunc((left-center)*x/1000) ; x<0: center + trunc((right-center)*(-x)/1000). Saturation aux extrémités mesurées.
- ESC : identifier modèle/révision et mode d'origine ; relever neutre et direction avant avec documentation ou émetteur/instrument. Moteur déconnecté. Ne jamais lancer séquence d'apprentissage automatique universelle. Qualifier PWM 50 Hz si réellement accepté, valeurs de repos, forward_limit et comportement absence PWM/5 V/boot/NC. Mode NEUTRAL_ONLY initial, aucun signal de reverse, aucune impulsion sous neutre non qualifiée. Accel effectif a<=200, pwm=neutral+trunc((forward_limit-neutral)*a/1000) ; forward_limit est la pleine course avant calibrée, non le plafond déjà réduit (éviter double application). local cap 0..20 % choisi explicitement sur banc. Frein non nul -> neutre ; mode QUALIFIED_NO_REVERSE seulement preuve réelle spécifique, procédure indépendante et accord. Si perte signal ne neutralise pas traction, protection indépendante avant roulage.
- IMU : déterminer repère physique droit X avant/Y gauche/Z haut, permutation signée det+1 ; six positions statiques ±axes avec capteur/fixture orienté correctement, 3 s continues chacune, 208 Hz nominal, critères de force-feedback.md. Mesurer moyenne brute spécifique SI, pour chaque axe b=(mean_plus+mean_minus)/2, vérifier demi-différence proche de g (tolérance 0,5 m/s²) et résidu transversal <=0,5 m/s² après correction. Ne pas appliquer gain d'échelle non qualifié ; rejet et diagnostic si écart. Gyro biais moyen sur 3 s immobile à plat, norme brute <=5°/s, norme accélération corrigée g±0,5 ; prouver sens de rotation gauche positif. Attitude volatile initialisée à plat après boot, warm-up 200 ms, pas de persistance du vecteur n ni recalibration en mouvement. Si montage déplacé ou capteur remplacé, invalider calibration.
- Appairage : procédure locale, MAC et canal vérifiés, PMK/LMK uniques, pas de secret dans Git/logs ; aucune action motrice. Reboot ou remplacement carte impose nouvelle vérification. Pas de provisioning distant.

### Autorisation d'essai actif (banc uniquement)

Le service n'est jamais une exception implicite à la machine de conduite. Distinguer passive et bench_test_allowed dédié, local et volatil, inaccessible à UI ordinaire/radio. Aucun ARM/RUN. Pour DEV-08 FFB seul : véhicule hors tension, cap <=50 millièmes ET gain/plafond de test qualifié, coupure 24 V accessible ; pour DEV-21 servo/ESC signal : moteur déconnecté, preuve opérateur, limites d'essai préqualifiées, FFB OFF. Un seul actionneur sélectionné. Chaque essai nécessite confirmation locale explicite et maintien opérateur qualifié (commande locale de banc distincte de la conduite, avec renouvellement <=100 ms pour station et véhicule ; aucune palette DFGT imposée), lease 250 ms maximum depuis dernier renouvellement valide, durée cumulée d'une activation <=5 s, puis relâcher et reconfirmer. Seuils conservateurs proposés, à valider avant activation. STOP, NC ouvert, perte liaison locale, erreur backend, watchdog, dépassement bornes ou délai -> zéro/neutralité qualifiée ou inhibition si inconnue, lease annulée, pas de reprise. Le STOP matériel/coupure reste indispensable ; lease ne prouve pas l'arrêt électrique. Si impossibilité de vérifier enveloppe, maintien ou arrêt réel, rester diagnostic passif. Aucun essai actif de traction, aucune commande depuis le CYD. L'interface locale, les commandes, les phases prepare/confirm/hold et les preuves sont définies dans [diagnostics.md](diagnostics.md) ; aucun PWM brut ni amplitude libre.

## 5. Persistance — formats calibration v1

Little endian explicite sans padding, mêmes types et CRC16 que contracts.md, enregistrement par propriétaire et type séparé. Enveloppe 14 octets : magic u16=0x4341, schema u8=1, kind u8, revision u32, payload_len u16, reserved u16=0, payload, CRC u16 couvrant header+payload. Taille exacte, champs réservés 0, revision modulo (delta 1..0x7fffffff), égalité avec contenu divergent -> invalide. Kind 1 wheel,2 pedals,3 vehicle,4 imu,5 ffb_cap. NVS slots A/B par kind ; écrire un blob complet validé, nvs_commit, relire et revalider ; le record précédent reste jusqu'à succès. Record complet durable et CRC valide = committé (coupure après commit avant affichage peut restituer nouveau record, jamais mélange). CRC n'est pas preuve d'autorisation. Aucun record partiel, aucune clé dans ces payloads.

| kind | Payload dans l'ordre exact | Octets |
|---|---|---:|
| 1 wheel | HID fingerprint 32 octets SHA-256, range_deg u16, raw_min/center/max i32, invert u8, deadzone_pct u8 | 48 |
| 2 pedals | HID fingerprint 32 octets, accel_released/pressed/brake_released/pressed i32, deadzone_pct u8, reserved u8 | 50 |
| 3 vehicle | hardware fingerprint 32 octets, servo_left/center/right u16, esc_neutral/forward_limit/brake_limit u16, brake_mode u8 (0 neutral,1 qualifié), local_cap_pct u8, pwm_hz u16 | 48 |
| 4 imu | hardware fingerprint 32 octets, transform i8[9] row-major, accel_bias i32[3] microm/s², gyro_bias i32[3] microrad/s, reserved u8 | 66 |
| 5 ffb_cap | HID fingerprint 32 octets, cap_permille u16, evidence_digest 32 octets SHA-256 (zéro si cap<=50 et pas de preuve additionnelle) | 66 |

Fingerprint HID = SHA-256 des octets LE VID u16, PID u16, bcdDevice u16, interface u8, report descriptor length u16, descripteur brut exact. L'identité ne distingue pas deux unités identiques sans serial ; remplacement/rebranchement d'un autre volant impose contrôle opérateur et recalibration si doute. Fingerprint matériel = SHA-256 du manifeste local UTF-8 canonique fourni et conservé avec preuve (format JSON trié clés ASCII, sans espaces, valeurs chaînes ASCII exactes, clés obligatoires board_id, servo_id, esc_id, imu_id, mounting_id, qualification_id ; valeurs non vides, pas de secret). Comparer au manifeste courant explicitement attesté par opérateur, pas à une détection automatique prétendue. Kind3 brake_limit=0xffff si mode0 ; mode1 exige preuve et limite mesurée. pwm_hz=50 seulement après qualification ; autres fréquences hors MVP. Kind5 >50 exige digest preuve locale approuvée, pas simplement chaîne non vide, correspondance identité/cap ; jamais accepter preuve inventée. Les valeurs d'usine n'écrivent pas des records calibrés.

Changement de plage : **avant** commande HID, écrire et relire un marqueur d'invalidation persistant de wheel (clé dédiée), puis appliquer plage et vérifier driver. Si coupure ou échec, ARM bloqué tant que marqueur présent ; seul nouveau record kind1 validé à plage confirmée puis suppression/commit/relecture du marqueur réautorise évaluation santé. Même principe avant changement matériel ou procédure invalidant ancienne calibration (opérateur signale avant modification) ; pour captures passives sans modification physique, annulation conserve ancien record si identité/plage encore prouvées. Après coupure ambiguë ou changement matériel non attesté, ne pas restaurer une calibration potentiellement incompatible. NVS profil/ordinaire séparée, schéma exact de ces records à finaliser DEV-14 sans changer calibration ni wire. Provisioning privé séparé.

## 6. Preuves et tests

Fixtures numériques et records synthétiques dans tests/fixtures/calibration/v1.json ; scénarios UI/service attendus, pas exécution firmware. DEV-06/14 : normalisation, inversion, asymétrie, borne i32, bruit, captures et records CRC ; DEV-15/16 : assistant et rendus, annulation et refus ; DEV-04/20 : interverrouillage service/ARM et lease, panne/coupure ; DEV-08/21 : preuves réelles identité/plage, sens, butées, ESC, IMU, arrêt et sécurité. Journaliser date, matériel, SHA, instrument, données brutes, valeurs, statut et approbation sans clé. Fichier docs/evidence/DEV-08.md ou DEV-21.md lors de vraie mesure. Aucun critère matériel marqué réussi sur la base de fixtures.

V4 : plage initiale 270° à qualifier, aucun repli implicite ; neutralité et FFB avant courbes. Frein proportionnel uniquement selon record local QUALIFIED_NO_REVERSE, limites mesurées et validation toutes séquences ; sinon neutre. Voir driving-v4.md. Aucun diagnostic/qualification d'indicateur assimilé à preuve sans mesure.

### Implantation véhicule V0.5
Avant qualification IMU, consigner le repère physique, orientation signée, position du capteur par rapport à un point de référence châssis mesurable, estimation du centre de gravité et incertitude si disponible. Vérifier rotations et vibrations sur banc puis dynamiques autorisées ; ne pas déduire le centre de gravité du modèle OBJ. Voir [roadmap véhicule](../hardware/vehicle/ROADMAP.md) et [modèle FFB](force-feedback.md).
