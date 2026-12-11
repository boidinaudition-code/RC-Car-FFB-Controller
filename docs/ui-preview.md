# Ergonomie CYD — spécification UX v0.1 (11/12/2026)

**Statut : conception documentaire retenue pour préparer DEV-02/14/15/16/17 ; aucun firmware, rendu matériel ni mappage HID validé.** Complément à [dashboard.md](dashboard.md), qui conserve l'architecture et le contrat UART de référence ; [protocol.md](protocol.md) et [force-feedback.md](force-feedback.md) prévalent pour la sécurité. Les ajouts hors MVP restent optionnels.

![Maquettes statiques 320 × 240](ui/cyd-wireframes.svg)

Les données des maquettes sont synthétiques. Les écrans représentent le contenu utile, pas des captures du CYD.

## Intentions et système graphique

- Combiné automobile minimaliste, 320 × 240 paysage, 2,8 pouces, lisible d'un coup d'œil ; écran fixé près du socle du DFGT (CAO V0.7).
- Français, termes courts ; fond #101216, panneaux #1C2026, blanc #F3F5F7, secondaire #A0A9B5, cyan #50D4ED pour sélection/édition ; vert #52D391 pour OK, ambre pour avertissement, rouge #FF686E pour STOP/défaut. Toujours doubler les couleurs d'un libellé.
- Bandeau d'état permanent ~29 px : état confirmé par maître, radio, FFB. Pied ~24 px : actions physiques disponibles. Corps ~187 px ; marges 8–12 px, 4–5 lignes au maximum, texte courant 12–16 px cible, valeur principale 48–64 px. Les légendes compactes des maquettes sont indicatives ; vérifier lisibilité à distance réelle.
- Pas de décor, animations bloquantes ni tactile actif (même à l'arrêt dans le MVP). Aucun compteur de vitesse sans mesure. Pas de « batterie % » extrapolé, d'adhérence déduite du gyro ni de couple en N·m.
- Navigation intégralement DFGT → S3 maître → snapshots UART → CYD ; CYD affiche, ne décide ni de la sécurité ni des consignes. Wi-Fi/BLE du CYD désactivés.

## Arborescence

```mermaid
flowchart TD
  H[Conduite - accueil] --> M[Menu principal]
  M --> Q[Réglages rapides]
  M --> F[Retour de force avancé]
  M --> T[Télémétrie]
  M --> S[Système et diagnostic]
  Q --> P[Choix profil]
  S --> C[Calibration guidée]
  S --> R[Appairage et versions]
  T --> X[Statistiques session - option]
  A[Défaut critique] --> Z[Écran STOP prioritaire]
```

Deux niveaux maximum jusqu'à un paramètre courant (menu puis page ; édition sur place, pas de troisième écran). Retour long vers accueil, sauf défaut bloquant. À l'état ARMED, accès lecture seule à la télémétrie si la logique de sécurité le permet, pas de menus profonds. Le raccourci de baisse FFB fonctionne sans ouvrir le menu.

## Pages et contenu

| Page | Contenu et interactions MVP |
|---|---|
| 01 Conduite (défaut) | Gain FFB global en grand, profil, barre signée de commande de couple (distincte du gain), accélérateur/frein et direction normalisés, état radio et FFB. Molette −5 points immédiatement ; +5 points uniquement désarmé. |
| 02 Réglages rapides | Gain global (5 points), profil (choix), limite accélération (5 points dans plage validée, désarmé), luminosité (10 points). Sensibilité direction proposée en évolution ; ne pas afficher de réglage non implémenté. |
| 03 FFB avancé | Recentrage, amortissement, effort en virage, lacet, bosses ; cinq lignes avec valeur relative et barre. Un cran = 5 points proposé, bornes du maître. Une description courte pour chaque effet (voir ci-dessous). Désarmé uniquement. |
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

0–100 % = fraction de la plage de coefficient validée ; gain global 0–100 % = fraction du plafond calibré, jamais pleine puissance moteur. Plafond Umax initial 0,05 au banc, maximum 0,15 après validation selon force-feedback.md. Gain initial 30 %. Accélération initiale plafonnée à 20 % de course calibrée ; aucun contrôle UI ne relève le plafond autorisé. Plage volant 360° proposée, 180–900° seulement si driver et essais le permettent. Pas de marche arrière MVP.

## Commandes physiques (affectations proposées, capture HID DEV-06/08 requise)

| Commande | Accueil | Menu | Édition |
|---|---|---|---|
| Molette rouge | Gain global ±5 points (hausse interdite armé) | Sélection précédente/suivante | Valeur ± un pas |
| Enter (centre molette) | Ouvre menu si désarmé | Ouvre page ou édition | Valide |
| D-pad haut/bas | Pas d'action critique | Sélection | Pas de changement de ligne |
| D-pad gauche/droite | Option lecture télémétrie/retour | Alternative navigation si utile | Alternative −/+ |
| Select | Retour si autre page | Retour | Annule modification |
| Select long (~800 ms, à tester) | Accueil | Accueil | Annule puis accueil |

STOP, deadman et ARM volontaire utilisent des commandes physiques distinctes, réservées avant affectation définitive ; STOP prioritaire, deadman relâché déclenche sécurité indépendamment du menu. ARM n'est jamais un effet d'Enter ou du retour accueil. Ne pas réutiliser de masque G923 : consulter mappage HID du dashboard et capturer les rapports réels. Pas de répétition automatique pour ARM/STOP/Enter ; anti-rebond logiciel et répétition bornée uniquement pour navigation si nécessaire. Au changement de page, attendre relâchement des boutons non critiques ; STOP/deadman restent traités à chaque cycle. Les valeurs 800 ms et 5 points sont des cibles UX à tester.

## Modification, validation et profils

1. Sélection : contour cyan et valeur actuelle confirmée. Enter ouvre une édition sur la ligne, pied « ENTER : VALIDER / SELECT : ANNULER ».
2. Molette : maître calcule le candidat, contrôle état et bornes ; le CYD affiche uniquement le snapshot confirmé. Si refus, garder ancienne valeur et expliquer (ex. « Désarmer pour augmenter »).
3. Pour les paramètres non critiques, prévisualisation réversible dans la configuration de travail désarmée. Aucun couple ni traction en DISARMED ; ressentir un effet impose un mode de test banc explicitement autorisé et borné par la sécurité existante, ou un nouvel armement volontaire après validation. Aucun test actif implicite par édition.
4. Enter valide et enregistre transactionnellement à l'arrêt. Select annule et restaure le dernier réglage validé ; si défaut, annuler l'édition sans restauration pouvant augmenter un gain en état dangereux. Pas d'écriture NVS à chaque cran ; le raccourci de baisse armé agit immédiatement en RAM, persistance seulement désarmé.
5. Les paramètres sensibles (calibration, limites servo/ESC, plafond de couple, accélération, plage volant) sont verrouillés armé et font l'objet d'une validation explicite, jamais d'un test automatique. Calibration des sorties moteur déconnecté, avec procédure de banc.

| Profil | Gain de départ illustratif | Intention |
|---|---:|---|
| SOFT | 30 % | Doux / prise en main |
| ROUTE | 50 % | Direction plus ferme |
| TERRE | 40 % | Texture du terrain |
| CUSTOM | Dernier réglage validé | Personnalisation (proposition) |

Profils initiaux SOFT/ROUTE/TERRE et paramètres FFB selon dashboard.md ; valeurs d'effets à définir et valider sur banc, pas de préréglages prétendument testés. CUSTOM, sauvegarde de sensibilité, zone morte et limite accélération par profil sont des propositions d'évolution ; préserver les plafonds globaux et calibration hors profil. Changement de profil exclusivement désarmé ; jamais de hausse indirecte du gain armé. FFB OFF toujours autorisé (raccourci à affecter après capture HID).

## États et alertes

| État | Affichage et restrictions |
|---|---|
| BOOT / maître absent | Initialisation / STATION INDISPONIBLE ; aucune fausse confirmation |
| DISARMED | Désarmé ; réglages permis selon interverrouillages, aucune traction/force en fonctionnement normal |
| ARMED | Armé confirmé ; conduite, télémétrie lecture seule et baisse FFB/OFF ; pas d'édition de profil ou hausse |
| FAILSAFE | Écran rouge prioritaire sur toute page ; annulation édition ; données non valides -- ; STOP et FFB coupé selon état confirmé |
| Liaison rétablie | Retour désarmé selon machine d'états, aucune reprise automatique ; nouvel ARM volontaire |

Ne pas présenter la neutralisation réelle du véhicule comme confirmée lorsque la radio est perdue ; véhicule peut rouler en roue libre. Timers existants inchangés : perte télémétrie 150 ms, timeout véhicule 120 ms selon protocol.md, snapshot CYD >500 ms indisponible, heartbeat CYD absent >1 s désarmement/STOP maître. STOP logiciel ne remplace pas l'arrêt physique. L'interface ne doit pas retarder la boucle sécurité.

## Implémentation et contrat

Cibles : snapshots 10–20 Hz (20 cible), retour visuel <100 ms à mesurer sur banc, rendu partiel des régions modifiées, aucun blocage ; buffer borné, esp_lcd ou LVGL à décider DEV-01. Couleurs RGB565 et lisibilité plein jour à valider sur révision CYD réelle. Les données manquantes sont explicitement invalidées et jamais réutilisées comme actuelles. Le maître possède menus, état d'édition, profils, paramètres, NVS et sécurité ; CYD rendu et santé de rendu.

DEV-02 doit figer page/selection/mode édition, motif de verrouillage/refus, valeurs confirmées, identifiant/révision de config et champs supplémentaires requis (limite accélération, validité par mesure, états diagnostic, PWM, axes bruts si retenus) avant implémentation. Ne pas modifier le format radio/UART unilatéralement ; documenter taille/version/vecteurs et respecter limite UART décodée 128 octets. L'UART v1 actuel ne contient pas tous les champs de ces maquettes. Les pages peuvent être prototypées avec snapshots synthétiques, sans commande matérielle.

## Critères d'acceptation et tests

| Ticket | Vérifications UX supplémentaires |
|---|---|
| DEV-02 | Contrat d'affichage, champs et validité, mode édition et refus, aucun armement via UI |
| DEV-14 | Sauvegarde/annulation, coupure pendant édition, pas d'écriture par cran, bornes communes |
| DEV-15 | Parcours molette/Enter/Select/D-pad, retour long, limites armé, STOP/deadman sur toutes les pages et pendant édition, appuis simultanés |
| DEV-16 | 5 pages + menu + défaut, fixtures valeurs absentes/extrêmes, texte français sans débordement à 320×240, screenshots identifiés |
| DEV-17 | Reboot/panne UART, snapshots périmés, pas de fausse confirmation, heartbeat lié au rendu |
| DEV-21 | Lisibilité à distance de conduite avec boîtier V0.7, ergonomie boutons, lumière, latence mesurée, tests sans moteur connecté |

Objectif pratique : réduction FFB en un geste, accès réglages courants en deux niveaux ; zéro activation accidentelle par navigation, aucun réarmement automatique. Maquettes statiques à réviser après test réel.

## Hors MVP / à arbitrer

Sensibilité direction (courbe autour du neutre indépendante des butées), statistiques session min/max/pertes/saturation, profil CUSTOM et paramètres véhicule par profil, mesure de tension batterie via circuit adapté si absente. Aucun ajout de vitesse estimée, marche arrière, tactile actif ou OTA. Ces idées ne créent pas de tickets ni de dépendances supplémentaires sans décision utilisateur.
