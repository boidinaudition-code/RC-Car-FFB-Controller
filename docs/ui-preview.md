# Ergonomie CYD — spécification UX v0.2 (11/12/2026)

**Évolution propriétaire du 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md) requis pour la prochaine cible. Les interdictions IMU distante ci-dessous décrivent le socle v4 historique uniquement ; l'extension v5 reste à geler par DEV-02 avant S1. Les autres opérations véhicule restent exclusivement locales, aucune commande d'actionneur distante.


**Statut : ergonomie et affectations de principe approuvées par le propriétaire le 11/12/2026 ; aucun firmware, rendu matériel ni mappage HID validé.** Cette v0.2 remplace la navigation v0.1 avec menu principal et Select retour. Complément à [dashboard.md](dashboard.md), qui conserve l'architecture ; [contracts.md](contracts.md) définit les formats v4 ; [protocol.md](protocol.md) et [force-feedback.md](force-feedback.md) prévalent pour la sécurité. Les ajouts hors MVP restent optionnels.

![Maquettes statiques 320 × 240](ui/cyd-wireframes.svg)

Les données des maquettes sont synthétiques. Les écrans représentent le contenu utile, pas des captures du CYD.

## Intentions et système graphique

- Combiné automobile minimaliste, 320 × 240 paysage, 2,8 pouces, lisible d'un coup d'œil ; écran fixé près du socle du DFGT (CAO V0.7).
- Français, termes courts ; fond #101216, panneaux #1C2026, blanc #F3F5F7, secondaire #A0A9B5, cyan #50D4ED pour sélection/édition ; vert #52D391 pour OK, ambre pour avertissement, rouge #FF686E pour STOP/défaut. Toujours doubler les couleurs d'un libellé.
- Bandeau d'état permanent ~29 px : état confirmé par maître, radio, FFB. Pied ~24 px : actions physiques disponibles ; cinq points de pagination, page active cyan (hors défaut/édition si nécessaire). Corps ~187 px ; marges 8–12 px, 4–5 lignes au maximum, texte courant 12–16 px cible, valeur principale 48–64 px. Les légendes compactes des maquettes sont indicatives ; vérifier lisibilité à distance réelle.
- Pas de décor, animations bloquantes ni tactile actif (même à l'arrêt dans le MVP). Aucun compteur de vitesse sans mesure. Pas de « batterie % » extrapolé, d'adhérence déduite du gyro ni de couple en N·m.
- Navigation intégralement DFGT → S3 maître → snapshots UART → CYD ; CYD affiche, ne décide ni de la sécurité ni des consignes. Wi-Fi/BLE du CYD désactivés.

## Navigation horizontale (choix v0.2)

```mermaid
flowchart LR
  H[01 Conduite] <--> Q[02 Réglages rapides]
  Q <--> F[03 FFB avancé]
  F <--> T[04 Télémétrie]
  T <--> S[05 Système]
  S <--> H
  S --> C[Calibration guidée]
  S --> R[Appairage et versions]
  T --> X[Statistiques session - option]
  A[Défaut critique] --> Z[Écran STOP prioritaire]
```

D-pad gauche/droite : cycle des cinq pages dans cet ordre, avec rebouclage. Armé NORMAL : Conduite ↔ Rapides (gain/profil/luminosité qualifiés seulement) ↔ Télémétrie lecture seule. Dégradé sans navigation. Pas de menu principal obligatoire. Enter depuis Conduite en NORMAL ouvre directement Réglages rapides. D-pad haut/bas sélectionne les lignes sans rebouclage ; la sélection revient à la première ligne à chaque changement de page. La molette ne sélectionne jamais une ligne. Sur Conduite uniquement, molette = gain direct ; ailleurs elle modifie la valeur en mode édition. En édition, D-pad bloqué (pas de changement de ligne/page). Dans un sous-écran, navigation horizontale de premier niveau suspendue ; Rond remonte d'un niveau, Triangle annule le brouillon et retourne à Conduite. Sur une page de premier niveau autre que Conduite, Rond retourne à Conduite ; sur Conduite, pas d'effet. Aucun appui long requis pour revenir à l'accueil. Les commandes de sécurité restent indépendantes de la navigation.

## Pages et contenu

Valeurs initiales, pas, bornes, droits d'édition et persistance : [registre des paramètres](parameters.md). Les IDs restent ceux du contrat v4. Le CYD ne recalcule ni gain ni limites.

| Page | Contenu et interactions MVP |
|---|---|
| 01 Conduite (défaut) | Gain FFB du profil actif en grand, profil, barre signée de commande de couple (distincte du gain), accélérateur/frein et direction normalisés, état radio et FFB. Molette −5 points immédiatement ; +5 points désarmé ou armé qualifié (un pas/250 ms). |
| 02 Réglages rapides | Gain du profil actif (5 points), profil (choix), limite accélération (5 points dans plage validée, désarmé), luminosité (10 points). Expo direction (35 %, 0..70) et progressivité accél. (50 %, 0..100), pas 5, désarmé. Six lignes, quatre visibles avec défilement ; index 0..5. |
| 03 FFB avancé | Recentrage, amortissement, effort en virage, lacet, bosses ; cinq lignes avec valeur relative et barre. Un cran = 5 points, bornes du maître. Une description courte pour chaque effet (voir ci-dessous). Désarmé uniquement. |
| 04 Télémétrie | RSSI en dBm, RTT d'écho en ms (estimé), âge télémétrie en ms, accélération latérale m/s², lacet °/s, tension batterie V uniquement si mesurée ; -- si absente/périmée. Sous-page technique PWM/IMU si données disponibles. |
| 05 Système | États USB/Radio/IMU/CYD, axes et boutons HID bruts/calibrés, calibration guidée, plage volant, appairage et versions, restauration avec confirmation. Indiquer clairement pourquoi une opération est verrouillée. |
| Défaut (overlay prioritaire) | STOP/FAILSAFE ou STATION INDISPONIBLE, cause explicite, état véhicule inconnu si retour perdu, données périmées grisées ou --. Consigne de réarmement manuel après disparition de la cause ; pas de reprise automatique. |

### Effets FFB

| Libellé | Aide courte |
|---|---|
| Recentrage | Rappel du volant vers le centre |
| Amortissement | Résistance aux mouvements rapides |
| Effort en virage | Réaction à l'accélération latérale |
| Lacet | Réaction à la rotation du châssis |
| Bosses | Texture et irrégularités du terrain |

0–100 % = fraction de la plage de coefficient validée ; gain global 0–100 % = fraction du plafond calibré, jamais pleine puissance moteur. Plafond Umax initial 0,05 au banc, maximum 0,15 après validation selon force-feedback.md. Gain initial 30 %. Accélération initiale plafonnée à 20 % de course calibrée ; aucun contrôle UI ne relève le plafond autorisé. Plage volant 270° proposée, 180–900° seulement si driver et essais le permettent. Pas de marche arrière MVP.

## Affectations physiques DFGT — décision utilisateur v0.2

Fonctions logiques retenues ; codes HID et faisabilité physique à confirmer lors de DEV-06/08, pas de masques inventés.

| Commande physique | Fonction unique / contexte |
|---|---|
| D-pad gauche/droite | Page précédente/suivante (cycle), seulement hors édition et hors sous-écran |
| D-pad haut/bas | Ligne précédente/suivante, hors édition |
| Molette rouge | Gain du profil actif ±5 points sur Conduite ; valeur ± un pas en édition ; sinon aucune action |
| Enter (centre molette) | Réglages rapides depuis Conduite NORMAL ; ouvrir la ligne/sous-écran ; valider édition |
| Rond ○ | Retour / annulation sans sauvegarde |
| Triangle △ | Accueil immédiat ; annuler édition ou sous-écran sans sauvegarde |
| Carré □ | FFB OFF, action unidirectionnelle et immédiate (pas de toggle) |
| START | Demande ARM volontaire après maintien continu ~1 s et interverrouillages |
| SELECT | Désarmement immédiat, hors logique UI |
| Klaxon central GT | STOP logiciel prioritaire, sous réserve de capture HID et accessibilité |
| Palette arrière gauche | Réservée, inactive (diagnostic seulement) |
| Palette arrière droite | Réservée, inactive |
| PS | Demande mode DEGRADED_CYD, maintien 2 s puis relâchement en récupération CYD seule qualifiée |
| Croix ×, +/− argentés, levier | Non affectés, aucune action dans le MVP |

Sécurité : STOP, désarmement et FFB OFF sont traités avant la navigation et dans toutes les pages. STOP et désarmement dominent une demande ARM simultanée. Carré + START refuse ARM pour ce maintien ; Carré seul en conduite coupe le FFB sans désarmer si tout reste sain. Voir [matrice de sécurité](safety-matrix.md). SELECT annule l'édition et désarme ; le contrat v4 définit un flag DISARM distinct de STOP, avec priorité STOP et renouvellement de session. Carré coupe le FFB et verrouille sa réactivation ; réactivation explicite uniquement désarmé, via la préférence FFB ID11 de contracts.md à implémenter DEV-15, jamais par un nouvel appui sur Carré ni simple rotation de molette. Une coupure FFB n'arme pas et ne réarme pas le véhicule.

START : détection front puis maintien continu ~1 s (cible à tester), conditions existantes dont neutre 500 ms, état sain, configuration validée, page Conduite et aucune édition (ou DEGRADED_CYD explicitement acquis, aucun menu) ; sinon refus, pas de demande différée. Émettre au plus une demande par maintien, exiger relâchement et nouvel appui après refus, reboot, perte USB, défaut ou changement d'état ; ne pas armer depuis un bouton déjà pressé à la connexion. Un ARM accepté revient à Conduite ; toute transition de sécurité annule l'édition sans restauration dangereuse. Aucun réarmement automatique.

DEV-08 : confirmer identification GT, distinction START/SELECT et palette gauche/droite, détection appui/relâchement et combinaisons (START + STOP, START + SELECT, palettes sans effet), absence de collision HID, accessibilité GT/SELECT sur le débattement autorisé, même avec boîtier V0.7. Si GT ou SELECT non lisible/inaccessible, bloquer la validation de conduite et soumettre un remappage explicite au propriétaire ; aucun fallback implicite. Arrêt physique accessible obligatoire. Pas de répétition pour ARM/STOP/SELECT/Carré/Enter/Rond/Triangle ; répétition bornée uniquement pour navigation si nécessaire. Au changement de page, attendre relâchement des boutons non critiques ; STOP/SELECT restent traités à chaque cycle. Les commandes réservées sont sans effet. Ne pas supposer codes HID ni masques G923.

## Calibration guidée

Voir [calibration.md](calibration.md) : deux parcours de cinq étapes (volant, pédales), capture stable sur Enter frais, Rond/Triangle annulent, GT/SELECT prioritaires, START interdit. Service passif isolé possible lors d'un premier démarrage CONFIG_INVALID sans masquer FAILSAFE ni permettre ARM. Véhicule : état et instructions de banc uniquement. IMU : assistant complet cible v5, voir évolution ci-dessus (v4 : état et instructions). Le CYD rend step/total et reason confirmés ; aucune valeur normalisée fictive. Aucune activation FFB ni PWM implicite. Timeout et sauvegarde définis dans calibration.md.

## Modification, validation et profils

1. Sélection : contour cyan et valeur actuelle confirmée. Enter ouvre une édition sur la ligne, pied « ENTER : VALIDER / ○ : ANNULER ».
2. Molette : maître calcule le candidat, contrôle état et bornes ; le CYD affiche uniquement le snapshot confirmé. Si refus, garder ancienne valeur et expliquer (ex. « Désarmer pour augmenter »).
3. Prévisualisation réversible de luminosité si qualifiée ; autres paramètres restent candidats jusqu'à validation. Calibration véhicule/IMU et appairage restent locaux sur banc ; le CYD affiche état et instructions, pas de PWM ou provisioning distant. La limite accélération agit côté station sous plafond indépendant voiture. Aucun couple ni traction en DISARMED ; ressentir un effet impose un mode de test banc explicitement autorisé et borné par la sécurité existante, ou un nouvel armement volontaire après validation. Aucun test actif implicite par édition.
4. Enter valide : autosave désarmé, RAM armé. Molette directe désarmée : commit après 750 ms sans cran. Après SELECT et V désarmée confirmée saine, Enter confirme réglages armés puis autosave ; Rond abandonne. Après défaut résolution DIRTY explicite, aucune restauration dangereuse. ARM interdit pendant commit/calibration. STOP/SELECT annulent édition ; Carré OFF immédiat. Voir driving-v4.md.
5. Les paramètres sensibles (calibration, limites servo/ESC, plafond de couple, accélération, plage volant) sont verrouillés armé et font l'objet d'une validation explicite, jamais d'un test automatique. Calibration des sorties moteur déconnecté, avec procédure de banc.

| Profil | Gain initial (simulation) | Intention |
|---|---:|---|
| SOFT | 30 % | Doux / prise en main |
| ROUTE | 50 % | Direction plus ferme |
| TERRE | 40 % | Texture du terrain |
| CUSTOM | Dernier réglage validé | Personnalisation (proposition) |

Profils SOFT/ROUTE/TERRE : seeds inchangées selon driving-profiles.md, qualification physique obligatoire. Changement désarmé ou armé après qualification de transition 500 ms, gain et cinq coefficients propres au profil ; FFB OFF et baisse prioritaires. Courbes et calibration globales. Pas de CUSTOM. Préférence FFB persistée distincte de l'autorisation effective ; après FAILSAFE/coupure acquittement désarmé obligatoire.

## États et alertes

| État | Affichage et restrictions |
|---|---|
| BOOT / maître absent | Initialisation / STATION INDISPONIBLE ; aucune fausse confirmation |
| DISARMED | Désarmé ; réglages permis selon interverrouillages, aucune traction/force en fonctionnement normal |
| ARMED | NORMAL : Conduite, Rapides (gain/profil/luminosité qualifiés), Télémétrie ; DEGRADED_CYD : indication indépendante, FFB OFF, aucun menu |
| FAILSAFE | Écran rouge prioritaire sur toute page ; annulation édition ; données non valides -- ; STOP et FFB coupé selon état confirmé |
| Liaison rétablie | Retour désarmé selon machine d'états, aucune reprise automatique ; nouvel ARM volontaire |

Ne pas présenter la neutralisation réelle du véhicule comme confirmée lorsque la radio est perdue ; véhicule peut rouler en roue libre. Timers existants inchangés (seuils inclusifs v4) : perte télémétrie 150 ms, timeout véhicule 120 ms selon protocol.md, snapshot CYD >=500 ms indisponible, rendu sain CYD absent >=1 s désarmement/STOP maître. STOP logiciel ne remplace pas l'arrêt physique. L'interface ne doit pas retarder la boucle sécurité.

## Implémentation et contrat

Cibles : snapshots 10–20 Hz (20 cible), retour visuel <100 ms à mesurer sur banc, rendu partiel des régions modifiées, aucun blocage ; buffer borné, esp_lcd ou LVGL à décider DEV-01. Couleurs RGB565 et lisibilité plein jour à valider sur révision CYD réelle. Les données manquantes sont explicitement invalidées et jamais réutilisées comme actuelles. Le maître possède menus, état d'édition, profils, paramètres, NVS et sécurité ; CYD rendu et santé de rendu.

Le contrat v4 définit page/sélection/mode édition, motifs de refus, valeurs et révisions confirmées, limite accélération, validités, PWM et diagnostic HID. DEV-02 en effectue la revue avant implémentation. Ne pas modifier les formats unilatéralement ; limite UART décodée 128 octets et vecteurs de référence dans tests/fixtures/contracts/v4.json. Les pages peuvent être prototypées avec snapshots synthétiques, sans commande matérielle.

## Critères d'acceptation et tests

| Ticket | Vérifications UX supplémentaires |
|---|---|
| DEV-02 | Contrat d'affichage, champs et validité, mode édition et refus, aucun armement via UI |
| DEV-06/08 | Captures de tous boutons, simultanéité START/SELECT/STOP, identification GT et palettes sans effet, accessibilité réelle ; remappage bloquant si échec |
| DEV-14 | Sauvegarde/annulation, coupure pendant édition, pas d'écriture par cran, bornes communes |
| DEV-15 | Cycle D-pad, sélection verticale, molette/Enter, Rond annule, Triangle accueil, verrouillage édition, trois pages armé NORMAL, priorité GT/SELECT/Carré, START maintenu et appuis simultanés |
| DEV-16 | 5 pages + pagination + édition + défaut, fixtures valeurs absentes/extrêmes, texte français sans débordement à 320×240, screenshots identifiés |
| DEV-17 | Reboot/panne UART, snapshots périmés, pas de fausse confirmation, heartbeat lié au rendu |
| DEV-21 | Lisibilité à distance de conduite avec boîtier V0.7, ergonomie boutons, lumière, latence mesurée, tests sans moteur connecté |

Objectif pratique : réduction FFB en un geste, accès direct aux pages sans menu intermédiaire ; zéro activation accidentelle par navigation, aucun réarmement automatique. Maquettes statiques à réviser après test réel.

## Hors MVP / à arbitrer

Statistiques session min/max/pertes/saturation, profil CUSTOM et paramètres véhicule par profil, mesure de tension batterie via circuit adapté si absente. Aucun ajout de vitesse estimée, marche arrière, tactile actif ou OTA. Ces idées ne créent pas de tickets ni de dépendances supplémentaires sans décision utilisateur.

**Décision propriétaire :** aucun bouton maintenu pendant la conduite. START ~1 s arme une fois ; relâcher START ou les palettes ne désarme pas. Les palettes restent réservées, sans action ; SELECT, GT et défauts automatiques terminent l'autorisation. Aucun réarmement implicite.

## Maquette et état v4

[driving-v4.md](driving-v4.md) définit les verrouillages. Rapides : 0 gain, 1 profil, 2 limite accélération, 3 luminosité, 4 expo, 5 progressivité ; 4 lignes visibles, scroll automatique pour garder sélection visible. Armé, griser lignes 2/4/5 et toute qualification manquante. PS réservé à la récupération CYD ; indicateur indépendant affiche état réel, ne pas afficher faux ARMED ou faux CYD_OK. Le snapshot v4 distingue préférence et autorisation. L'écran revenu en dégradé affiche DEGRADED_CYD, FFB OFF, instruction SELECT ; pas de menu ni reprise. Voir [maquette v4](ui/cyd-rapides-v4.svg).

Maquettes complémentaires (propositions à vérifier DEV-16) : [sauvegarde, acquittement, transition, retour CYD](ui/audit-states-v4.svg). Afficher transition seulement si état disponible via interface confirmée ; ne pas inventer une progression depuis le CYD. Maquettes historiques indicatives, la page Rapides v4 et le contrat priment.

La planche `cyd-wireframes.svg` est historique et non normative pour Rapides et les états de récupération. Pour V4, utiliser `cyd-rapides-v4.svg` et `audit-states-v4.svg`. En ARMED NORMAL, les trois pages Conduite/Rapides/Télémétrie restent accessibles ; baisse gain toujours possible dans les conditions de santé, hausse/profil/luminosité qualifiés.
