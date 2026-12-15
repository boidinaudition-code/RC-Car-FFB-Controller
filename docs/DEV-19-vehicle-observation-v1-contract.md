# DEV-19 — Observation véhicule passive v1 : contrat candidat

## Statut et portée

Carte `t_b0a39f71`. **Proposition avant code, soumise à contre-revue indépendante.**
Ce document ne vaut ni permission d’implémenter la frontière, ni validation produit.
Révision après CORRECTIONS_REQUIRED de `t_1f4614cd` sur `540d37a82cc926bec7df918070725b1283de766d` :
les exigences ci-dessous intègrent les décisions PM P1–P5 enregistrées sur la carte
après le commentaire1519. Le §8 fixe leur portée ; nouvelle contre-revue requise.
**Aucun code de frontière avant arbitrages explicites et nouvelle contre-revue du SHA exact.**
Base inspectée : bundle #469, `2022260ad9673ba6bc5fb0ddf259bb9f0215638d`.
Avis #478–482 relus : A/B ne sont pas repris. Aucun diagnostic-armement,
contexte de conduite diagnostic, préparation, BEGIN, QUERY de service ou lease V.
Le refus Démarrer, les sept RED Station historiques et B3 restent inchangés.

Décision produit : distinguer un capteur brut défaillant d’une calibration manquante,
sans transformer un libellé en droit. Proposition nouvelle : **canal d’observation
sans autorité**, corrélé de bout en bout depuis le CYD. Toute dépendance ci-dessous
est une exigence future, non une capacité déjà démontrée.

## 1. Faits propriétaires effectivement inspectés

- V `car_adapters.cpp:21–40` : `raw_healthy` repose sur des samples validés par
  `sample_error`, acquis il y a strictement moins de 15000 µs et sans faute
  acquisition. Le booléen ne transporte ni timestamp brut ni cause ; sa négation
  ne suffit pas à conclure « capteur mort ». Les champs calibrés peuvent être
  absents avec du brut sain. Il faut enrichir l’observation **chez ce propriétaire**.
- `imu.cpp:27–33,55–84` : erreurs I/O, FIFO, continuité, cadence, non fini,
  saturation ; dt réel [3000,15000[ µs et séquence suivante. Sans métadonnées
  qualifiées, pas de santé inventée. Un bus silencieux au-delà de la borne locale
  constitue une perte de mesures constatée par V, pas une perte radio.
- `imu.cpp:129–169` : récupération de conduite existante = attitude réinitialisée,
  3 s continues à plat selon contrôles existants, puis warm-up ≥200 ms et mesures
  calibrées fraîches. Ce lot ne remplace pas ces critères par un compteur brut.
- `car_bridge.cpp:5–14,73–74` : contrôle courant kind IMU et cause Absent/Invalid
  CRC, distinct de la configuration Vehicle et du CRC d’une trame. Le cache de
  contrôle n’est pas une nouvelle lecture NVS déclenchée par l’observation.
- `car_runtime.cpp:40–107` : poll acquisition, service, reducer et sorties dans cet
  ordre ; le résultat service peut changer les contrôles du cycle. La publication
  nouvelle doit suivre ces décisions, jamais précéder les vetos courants.
- `safety.cpp:228–318` et `station_loop.cpp` : garder reducer, masques, fronts,
  latches, invalidations et émissions STOP/DISARM inchangés. Le canal ne fournit
  aucun `SafetyInput`, `SessionIdentity`, `Health`, ACK, neutre ou état distant.
- CYD `runtime.cpp` et `display/render.cpp:64–88` : l’overlay sûreté court-circuite
  les pages. Un nouveau DTO rendu uniquement par une page serait invisible.
  Le sink `result_deadline` existant ne vaut pas automatiquement capacité pour
  cette nouvelle région. Pas de preuve de retrait physique par un simple tick.

## 2. Modèle natif propriétaire proposé

V produit `VehicleObservationV1`, version 1, avec deux axes indépendants :

| Axe | Valeurs admissibles | Producteur et sens |
|---|---|---|
| `raw` | Unknown=0, Responding=1, Lost=2 | Acquisition V uniquement. Responding exige un nouvel échantillon qualifié post-demande, `sample_error==None`, temps monotone et âge <15000 µs au constat. Lost exige un constat V daté post-demande : erreur acquisition avérée ou expiration locale des mesures après démarrage de la surveillance. Boot non initialisé, identité/cadence non qualifiée seule, donnée future ou preuve absente : Unknown, pas Lost. |
| `calibration` | Unknown=0, Valid=1, Absent=2, Corrupt=3, Unresolved=4 | Store/qualification V. Absent = contrôle IMU explicite Absent ; Corrupt = record IMU rejeté par son validateur (CRC/format/identité/montage), jamais CRC radio. Valid exige record relu/validé, révision non nulle, aucun marqueur et qualification appliquée cohérente. Unresolved inclut SAVE en cours, doute/annulation, marqueur et transaction non résolue ; ni Valid ni Absent par repli. |

Le producteur doit porter le constat brut (instant µs, génération, erreur et
surveillance initialisée) séparément de la sortie calibrée. Pas de conversion
`!healthy => Lost`. Une erreur de configuration d’acquisition sans preuve de
perte brute donne Unknown ; le refus de conduite existant reste entier.

Le statut durable Valid n’est pas une confirmation du SAVE perdu. Les caches
sont invalidés conformément au vrai propriétaire sur écriture/annulation ; aucune
lecture ou écriture NVS additionnelle ni résolution d’incertitude par ce canal.
Si la provenance d’une corruption n’est pas disponible, calibration Unknown.
L’attestation post-probe de calibration porte sur le **cache propriétaire courant**,
dont la provenance est une relecture antérieure validée, pas sur une nouvelle lecture
NVS. Réévaluer sa qualification après les décisions du cycle : pending, doute,
annulation, marqueur ou qualification non cohérente retirent Valid immédiatement
au propriétaire. Sans cette provenance conservée, Unknown même si la révision existe.

`generation` est le numéro non nul de publication du constat V, local à son boot,
commun aux deux axes et incrémenté pour chaque nouvelle réponse (pas à chaque relais).
S/C vérifient l’ordre strict dans un même vehicle_boot ; doublon/réordre sont rejetés.
À épuisement u32, V cesse ces publications et les attentes expirent vers Unknown ;
aucun wrap, changement artificiel de boot ou reset de propriétaire pour continuer.
Seul un vrai nouveau boot V ouvre une nouvelle génération ; les règles de sûreté
et les invalidations de ce reboot restent intégralement applicables.

Le retour brut isolé permet seulement de constater Responding, pas de déclarer
la conduite récupérée. Pour un capteur intermittent, chaque rupture remet les
critères existants d’attitude/warm-up à zéro ; START tenu/vieux ne peut être repris.
Avec calibration invalide, le brut peut redevenir Responding mais la conduite
reste bloquée ; avec calibration valide mais pipeline non récupéré, refus conservé.

## 3. Transport versionné sans autorité de conduite

Périmètre PM courant : spécification et preuves hôte seulement. Sur cible, zéro
émission diagnostic sur le backend partagé : ni probe ni réponse, même si le slot
semble libre. Aucun budget additionnel STOP n'est accepté par défaut. Les règles
d'activation future ci-dessous sont des obligations non satisfaites, pas une option
activable par le worker. Pas de modification opportuniste des latches historiques.

### 3.1 Extension candidate exacte à contre-revoir

Conserver wire version 5 et tous payloads historiques octet pour octet ; ajouter
uniquement des types explicitement versionnés. Rejet Type par un ancien codec,
rejet Version pour payload différent de 1. Ni repli par flags ni interprétation
partielle. Encodage LE champ par champ, CRC/enveloppes et directions stricts.
Les valeurs ci-dessous sont réservations **proposées**, à vérifier sans collision
contre main au moment du code :

- UART C→S `ObservationProbeV1=7`, payload `version:u8, token:u32` (5 octets).
- Radio S→V `ObservationProbeV1=0x22`, payload `version:u8, cyd_epoch:u64,
  token:u32` (13 octets).
- Radio V→S `VehicleObservationV1=0x23`, payload `version:u8, cyd_epoch:u64,
  token:u32, generation:u32, raw:u8, calibration:u8, revision:u32` (23 octets).
- UART S→C `VehicleObservationV1=8`, payload `version:u8, token:u32,
  vehicle_boot:u64, generation:u32, raw:u8, calibration:u8, revision:u32,
  snapshot_seq:u32` (27 octets).

Révision non nulle seulement pour Valid ; sinon zéro. Énumérations hors plage,
version/identités/génération/token nuls, directions inversées, tailles incorrectes,
réservés non nuls, CRC invalide ou mélange de types sont refusés.

Radio : `station_nonce` = boot station non nul, `car_epoch` = boot V non nul dans
la réponse, zéro dans la demande ; `seq=token`, `ack_valid=false`, `ack_seq=0`.
Ces en-têtes sont spécifiques à ces deux types, jamais des tuples actifs.
Le champ cyd_epoch lie l’origine C. Les réponses reprennent exactement la demande.
V fixe son boot local, S ne le fabrique pas. Toute autre convention historique
reste inchangée. UART conserve son vrai station_boot/cyd_epoch/seq existant.

### 3.2 Isolation exigée au dispatch radio

Le backend conserve pair MAC provisionné, destination unicast et chiffrement
configuré ; CRC n’est pas authentification. Dispatch types observation **après**
validation enveloppe/direction/pair, **avant et hors** `radio::Session`.
Ni `Session::receive`, ni HELLO/OFFER/CONFIRM, ni `take_command/take_service`,
ni mutation des compteurs/ACK de conduite. Observations incapables de créer,
renouveler, révoquer ou libérer un tuple, un service, un lease ou une inhibition.
Une COMMAND empruntant les mêmes champs passe exclusivement par Session et ses
gardes ; jamais par ce dispatcher. Le diagnostic n’a pas à interdire la conduite
par un nouveau contexte : il n’existe aucun contexte ayant ces droits.

Un seul probe en attente par origine, au plus un toutes les 50 ms, sans attente
bloquante ; remplacer une attente annule son ancien résultat. V attend un nouveau
sample ou constat d’erreur post-RX, puis évalue après les vetos/sorties du cycle.
Aucun cache brut antérieur ne devient post-demande par changement de timestamp.
Rejouer une demande ne rajeunit pas une observation ; réponse unique ou refus.
Tous budgets bornés et files séparées/slots dernière valeur ; STOP et flux
COMMAND/TELEMETRY normalement dus gagnent l’arbitrage avant soumission. Si TX non
disponible, abandon observation, jamais seconde soumission concurrente. Cela ne
prouve PAS la préemption d’un paquet observation déjà soumis au SDK.

### 3.3 Ressource TX partagée : exigence candidate, activation interdite sans preuve

Le backend #469 possède un seul `in_flight_`. Un callback FAIL pose `failed_`
partagé et `poll` invalide Session. Le dispatch hors Session seul ne sépare donc
ni l’occupation TX ni l’effet d’un échec. **Avec ce backend inchangé, ne soumettre
aucun probe/résultat observation.** Pas de deuxième backend, framework ou radio.

Pour une future activation, un writer/arbitre unique du backend doit posséder
toutes les soumissions (critiques historiques et observation) et leurs complétions.
Le slot en vol est réservé avant appel SDK avec propriétaire Critical/Observation,
identité locale de soumission et instant monotone. Un rejet synchrone termine
uniquement cette soumission. Un callback admissible termine exactement le slot
qu’il possède ; il ne valide ni réception distante, ni conduite, ni état UI.
La MAC du callback seule n’identifie pas un ancien envoi : absence/ambiguïté de
complétion impose quarantaine TX, Unknown et le chemin conservateur historique,
sans libérer le slot par timeout puis attribuer son callback tardif au suivant.
La sortie de quarantaine doit être qualifiée côté SDK avant toute réutilisation ;
à défaut aucune réutilisation pendant ce boot. Aucun reset automatique de sûreté.

Un échec **attribué sans ambiguïté à Observation** retire sa preuve et ne fabrique
pas une faute de conduite. Les échecs Critical, pertes ingress, pair/chiffrement
invalide et fautes SDK non attribuables conservent leurs effets conservateurs.
Ne pas supprimer globalement `failed_`, vider les pertes ou acquitter un échec
critique en drainant les complétions d’observation. Callback inattendu/dupliqué,
mauvaise MAC, concurrence callback/poll et résultat tardif sont des négatifs TDD.

Admission : aucun flux critique dû ou pending, slot libre, pas de défaut connu,
et headroom démontré jusqu’à la prochaine échéance critique. Les demandes
observation en attente sont jetables et bornées, sans retry ni nouvelle attente
bloquante. Le rate-limit 50 ms ne constitue ni headroom ni preuve de non-interférence.
Les mêmes règles valent sur S et V, pour probes ET réponses.

STOP survenant après soumission ne peut pas préempter ESP-NOW. La décision locale
et les sorties STOP restent exécutées dans leur cycle, sans attendre la radio ;
le writer sert le STOP au premier slot réellement disponible avant tout autre
envoi. Définir avant activation `B_obs` (occupation SDK maximale observation),
`J_writer` (délai maximal d’arbitrage/soumission après libération) et les budgets
critiques autorisés par le pilote. Invariant candidat : si aucune autre occupation
critique ne précède, `t_submit_STOP - t_request_STOP <= B_obs + J_writer`,
avec les échéances historiques toujours respectées ; pour un flux périodique,
headroom >= `B_obs + J_writer`. Ce n’est ni une borne de réception ni une nouvelle
tolérance accordée aux timeouts. Valeurs et preuve de borne SDK **non acquises** :
sans elles, zéro émission observation ; timeout/callback absent ne démontre aucune
borne. P1 ne qualifie aucun budget : une activation cible exigerait une nouvelle
décision PM et des preuves SDK/temps, pas seulement la contre-revue du présent texte.

## 4. Fraîcheur causale et invalidation : contrat proposé, pas révocation magique

**Borne PM du dernier constat daté : strictement <150 ms depuis t0 C.**
Le probe est réservé avant toute émission ; la preuve source post-probe est donc
bornée causalement par t0, sans horloges synchronisées. Retrait dès t0+150 ms,
jamais renouvelé par répétition. Aucun allongement des 120/150/300/500/1000 ms
existants. Ce n'est jamais une garantie de santé actuelle ni une permission.

C réserve `(cyd_epoch,token,t0)` avant writer. S réserve cette clé avec son vrai
boot avant TX. V constate seulement après RX probe ; Responding exige sample
acquis après RX, Lost constat post-RX. Donc causalement `t0 C ≤ constat V` ;
C refuse toute réponse à `elapsed(C.now,t0)>=150`, toute clé absente/annulée,
tout doublon et tout ordre ancien. Aucun réémission, snapshot ou RX ne change t0.
Le radio et l’UART peuvent perdre/retarder : au pire inconnu à l’échéance,
pas de prolongation par réception récente. Wrap monotone traité ; token ne wrap
pas : renouveler l’epoch/invalider avant épuisement, sans effet conduite.

S lie le résultat à un Snapshot v5 exact de son cycle, conservé **sans modifier**
états/validité/masques/raison. C attend snapshot_seq exact et epochs concordants ;
un nouveau snapshot retire l’ancien résultat s’il n’a pas sa propre preuve.
Les trames supplémentaires ne renouvellent ni snapshot500, ni santé UI1000,
ni télémétrie/ACK150. Pas d’UiStatus sain pour une observation seule.

Purger à S sur boot/epoch C, remplacement de demande, nouvelle identité V connue,
perte/expiration RX, incohérence, défaut transport connu. Purger à C sur boot S,
epoch local, remplacement/annulation, snapshot indisponible, service/mire,
échéance et erreur sink. Les messages ne dépendent d’aucun geste HID, ne sont
pas une préparation et n’affirment pas qu’un STOP a été effacé. GT/SELECT/Carré
continuent leur chemin prioritaire ; snapshot associé reflète leurs effets.

**Limite distribuée explicitement acceptée par P2 :** V peut tomber en
panne/rebooter après réponse, avant que S/C l’apprenne. Une observation fraîche
est un constat daté, jamais une attestation de santé simultanée aux pixels.
Aucun nonce ne prouve une révocation distante instantanée perdue. Cette proposition
permet seulement un dernier constat daté strictement avant t0+150 ms, avec retrait
immédiat dès veto connu et à la borne. Ne jamais le présenter comme une santé
actuelle. P2 ne promet pas de révocation instantanée distante non reçue.

**Liaison/télémétrie :** une perte connue de la télémétrie de conduite (timeout,
ACK timeout, session perdue/protocol mismatch actifs au propriétaire S) impose
Unknown même si un paquet observation arrive ; ne jamais utiliser ce canal pour
lever ce constat. Avant toute session de conduite, information indisponible :
aucun libellé affirmatif, même avec une observation brute fraîche en test hôte.
Après perte de session de conduite, suppression jusqu’à un vrai retour des
observations de conduite selon leurs règles existantes. P3 impose cette règle :
aucun bootstrap ni récupération de session ajouté pour
faire revenir un libellé. Une absence de réponse ne produit jamais Lost.

## 5. Pixels et priorité

Région proposée R = `(10,160,300,18)` dans l’overlay faute actuel, police normale,
visiblement secondaire au bandeau rouge et à la raison principale. Ne pas déplacer
bandeau, raison, états, masques, FFB OFF, réarmement manuel ou arrêt indépendant.
Sous écran nominal, pas de message d’anomalie (pas de certificat « capteur OK »).
Sous STOP, bandeau/raison restent STOP ; seule R peut contenir le constat passif.
Sous perte de liaison connue, R = « État inconnu », y compris sous le bandeau STOP.

Ordre exclusif, après validation de la preuve et du snapshot :

1. preuve absente/expirée/invalidation ou perte liaison connue : inconnu ;
2. raw Lost : **« Défaut capteur »**, y compris calibration Absent/Corrupt ;
3. raw Responding + calibration Absent/Corrupt : **« Calibration obligatoire »** ;
4. tout autre cas : inconnu ou région vide en nominal ; jamais « prêt à armer ».

Aucune action disponible dans R, pas WAIT, confirmer, Démarrer, BEGIN ou clear.
Un calibrage réussi n’efface aucun STOP ni doute ; la disparition du texte ne
modifie aucune admission. Aucun état/masque historique réécrit pour le rendre.

**Exigence sink** : propriété explicite de R avec échéance C, retrait autonome
à t0+150 même sans boucle/RX, avant nouvelle écriture périmée ; contrôle avant
chaque bande, à l’achèvement et avant santé/TX. Retirer/effacer R à expiration,
y compris DMA retenu et écriture partielle. Un sink sans capacité prouvée ne
rend pas ces deux libellés, garde l’overlay et inconnu. Ne pas créditer un callback
accepté comme preuve de pixels retirés. Capacité matérielle non qualifiée : ne
pas l’activer implicitement ; preuve hôte chronométrée distincte du matériel.

## 6. Matrice TDD après accord de contrat

Ordre PM : après contre-revue indépendante recevable de ce SHA, premier petit
commit produit testable sur main autorisé : classification V de causes réelles
chez les propriétaires présents, nominaux et négatifs (pas une fixture autonome).
Persister ce commit avant la suite verticale. Si un propriétaire nécessaire manque
sur main, décrire la limite exacte sans importer aveuglément #469 ni simuler son
existence. La matrice complète reste requise pour le besoin global, non démontrée
par cette première tranche. Transport et pixels affirmatifs sont hôte seulement ;
leur désactivation cible ne rend aucun critère positif matériel GREEN.

Suite verticale hôte après ce premier commit : vrai store absent + vrai adaptateur brut qualifié
→ runtime V → nouveaux octets radio → runtime S → octets UART/Snapshot inchangé
→ runtime C → renderer/framebuffer R ; RED d’abord pour texte manquant, puis
premier GREEN et **commit produit immédiatement**. Pas d’injection directe DTO
admis ni remplacement des RED IMUC02. Horloges, bus/transport/NVS et sinks hôtes
injectés ; vrais codecs/reducers/runtimes ; sorties PWM/USB réellement observées.

| Cas | Assertions exigées |
|---|---|
| Absent, CRC record | Brut post-probe sain, message Calibration obligatoire, calibration toujours bloquante, zéro ARM/RUN/traction/FFB ; CRC wire séparé rejeté. |
| Lost + absent/corrompu | Défaut capteur prioritaire ; vrai état/sorties sûres immédiats dans leur cycle, aucun délai diagnostic accordé à STOP. |
| Intermittent | Chaque discontinuité valide remet pipeline/récupération existants à zéro ; sample isolé ne permet ni START repris ni ARM ; après brut revenu et cal invalide : Calibration obligatoire ou inconnu, jamais autorisation. |
| Calibration valide + retour stable | 3 s + warm-up existants et toutes gardes inchangées ; aucun armement spontané ou START tenu. Nouveau relâchement/front/maintien START et nouveau tuple s’ils sont requis ; nominal conduite séparé réellement vert. |
| Cal/save douteux | Unknown/Unresolved, pas Valid ; worker tardif, SAVE non relu, marqueur, annulation et reboot d’un seul propriétaire ne libèrent aucun verrou. |
| Pertes séparées | Probe, réponse radio, réponse UART, Snapshot, STOP perdu ; silence sans RX. Temps C149/150/151, raw14999/15000 µs, seuils historiques120/150/300/500/1000 intacts. Perte liaison=Unknown, V timeout inchangé. |
| Rendu | Captures framebuffer entier + R ; bandeau/raison/masques identiques hors R au témoin. Expiration avant/pendant/après sink et avant TX, DMA retardée, pas de repaint ni santé périmée ; capacité absente=aucun libellé affirmatif. |
| Simultanéité | GT/NC/SELECT/Carré/Power avec constat, première télémétrie après reconnexion et rendu ; STOP ancien/répété sans changement de bits. Décisions/invalidation/sorties identiques ; délai de soumission critique borné selon §3.3, jamais présumé nul. |
| TX déjà en vol | Vrai backend SDK mocké : retenir le callback observation, présenter STOP/COMMAND/TELEMETRY ; priorité au prochain slot, sorties sûres sans attente et borne approuvée. Callback FAIL observation seul sans révocation de tuple ; FAIL Critical, perte ingress et panne globale conservent leurs effets. Callback absent/tardif/dupliqué/mauvaise MAC : quarantaine, aucune réattribution. Dépassement de borne/headroom insuffisant : aucune nouvelle émission observation. |
| Ancien pair | Nouveau C/S/V isolément face ancien pair : Type rejeté, Unknown, pas de reset/permission/rafraîchissement santé ; nominal legacy reste identique. Saturation de probes n’allonge pas les échéances historiques ; admission fermée sans preuve §3.3. |
| Rejeu/boots | Doublon, réordre, epochs/boots/générations/snapshot_seq discordants, token épuisé, reboot S/V/C séparés avec survivants conservés ; aucune résurrection ni modification NVS. Limite de connaissance distante §4 explicitement mesurée. |

Comparaisons appariées avec/sans observation, mêmes entrées et mêmes temps :
reducer/latches/new_fault/rejected_session/STOP/DISARM et sorties identiques
pour les mêmes événements critiques admis. Comparer aussi les événements critiques
effectivement admis et leurs temps pour éviter un oracle qui masquerait une perte.
Le délai TX additionnel non préemptible n’est admissible que dans la borne §3.3
explicitement approuvée et sans rater un flux critique ; sinon test rouge et
activation interdite. Autres différences autorisées : octets observation,
compteurs propres, pixels R. Aucun droit ni état critique différent autorisé.
Exécuter Station intégrale (référence historique86/93, sept RED conservés),
natif, car, services, adaptateurs, CYD, préflight et trois builds IDF pour le
candidat produit. Ne pas compter les vérifications documentaires comme tests
produit ni un négatif déjà vert comme un correctif RED→GREEN.

## 7. Intégration et porte de revue

Main distant inspecté `1ddbf94084b468dadab02deaa7ff8504fd75bce4` : #469 porte
beaucoup d’ancêtres DEV-04…19 non publiés. **Ne pas publier ce graphe comme cette
feature.** Le contrat peut être livré seul sur main courant. P5 autorise uniquement
ce main pour le produit : relever les propriétaires présents, signaler ceux absents
et limiter la tranche à ce qui est réellement testable ; pas de transplantation de centaines de
fichiers ni d’ancêtres hors scope dans la PR. Refaire diff/tests/revue après
changement de socle. Le worker ne pousse pas, même après validation.

Contre-revue demandée avant code sur ce contrat : tables de causes, bornes source,
canal sans Session et budgets, compatibilité, suppression liée à la conduite,
limite de révocation distante, capacité sink/pixels et portée d’intégration.
Verdict explicite requis : contrat recevable pour TDD (avec limites et conditions)
ou CORRECTIONS_REQUIRED/non-faisabilité. Après premier produit, revue indépendante
du **SHA complet exact** et bundle/diff main courant ; retour explicite au pilote
pour décision push/PR. Jamais GO matériel, clôture B3 globale ni validation des
anciennes propositions A/B/R1/R2.

## 8. Décisions PM P1–P5 et portes restantes

Décisions explicites enregistrées sur t_b0a39f71 par le PM après1519.
Elles autorisent cette révision documentaire, pas le code de frontière avant revue.
La désactivation cible n'est pas une livraison fonctionnelle de DEV-19.

| Gate | Décision PM retenue | État de preuve / conséquence |
|---|---|---|
| P1 — TX partagé | Aucune latence additionnelle présumée acceptable pour STOP ; sans budget qualifié et attribution certaine des callbacks, zéro émission diagnostic en cible sur backend partagé. | Aucune qualification acquise. Tester contention, perte et callback tardif sur hôte ; jamais de réutilisation ambiguë. Future activation soumise à décision et qualification nouvelles. |
| P2 — fraîcheur distante | Dernier constat daté seulement, strictement <150 ms depuis preuve source bornée par t0 ; pas de renouvellement par répétition ; invalidation au veto connu et à la borne. | Ni santé actuelle, ni révocation instantanée distante, ni permission ; tests causaux et pixels hôte encore à produire. |
| P3 — perte conduite | Avant session information indisponible ; après perte effacer la cause distante, priorité STOP/liaison. | Ne jamais déduire défaut capteur du silence radio ni restaurer Session/RADIO OK par observation. |
| P4 — pixels | Rendu réel sur hôte ; indication affirmative désactivée sur cible faute de sink/délais qualifiés. | Ne pas annoncer disponible sur matériel ; tests pixels hôte et qualification cible distincts, besoin global non clos. |
| P5 — socle produit | Main autorisé `1ddbf94084b468dadab02deaa7ff8504fd75bce4`, contrat précédent `6d7336df89150bb55abab820c763c343c1896f4b`. | Vérifier main avant publication ; pas d'intégration aveugle #469, pas d'ancêtres hors scope. Inventorier les propriétaires effectivement présents avant première tranche. |

Persister ce SHA documentaire et demander la contre-revue préalable exacte selon
ces décisions. Après avis recevable seulement : TDD propriétaire, premier commit
produit, puis progression verticale hôte et revue produit complète du SHA exact.
Retour explicite au pilote pour décision push/PR ; aucun push worker ni matériel,
aucune clôture B3 globale. Reporter précisément acquis et manques sans relance identique.
