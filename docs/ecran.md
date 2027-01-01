# CYD · Du démarrage à la conduite

[Accueil](../README.md) · [Installation](../README.md#installation) · [Câblage](#branchement-sur-la-station) · [Tous les écrans](galerie.md)

Le CYD affiche les décisions de la station. Tu commandes tout depuis le G29. La V11 regroupe les informations sur **Conduite**, **Réglages FFB** et **Diagnostic**. Les images de ce guide proviennent du moteur de rendu du firmware, avec des données simulées.

## Démarrer

| 1 · Choisis avec ou sans FFB | 2 · Relâche R3 à 100 % | 3 · Arme avec ☰ |
|---|---|---|
| ![Prêt au départ, choix entre R3 et menu](cyd/29-pret.png) | ![Progression du maintien R3](cyd/30-r3.png) | ![Relâcher le bouton menu à 100 %](cyd/34-menu-ok.png) |

1. Pour le premier essai, débranche les deux fils du moteur. Fixe la base du G29 et laisse la jante libre. Pose le Rustler à plat, pédales et boutons relâchés. Le volant peut tourner tout seul pendant le calibrage et le maintien au centre, même avec **DÉSARMÉ · FFB OFF**.
2. Attends **Prêt au départ**. Pour activer les effets de conduite, garde le volant centré et les pédales libres. Maintiens **R3** pendant 1 s, relâche à 100 % et attends [FFB PRÊT](cyd/32-ffb-pret.png). Pour rouler sans effets, saute cet appui.
3. Maintiens **☰** pendant 1 s, puis relâche à 100 %. C’est le bouton à trois traits sur le G29. Attends **ARMÉ** et vérifie l’état FFB. Chaque armement redémarre en marche avant.
4. Pour essayer les effets IMU, tourne légèrement la jante après l’armement, puis incline doucement le châssis. Si le volant reste immobile pendant 5 s, tourne-le à nouveau pour relancer les effets dynamiques.

**PS désarme. Carré coupe le FFB de conduite et laisse la voiture armée.** Si le FFB s’interrompt, désarme avec PS avant de refaire R3 puis ☰. Le STOP D5 agit sur la voiture. La coupure du 24 V du G29 reste indépendante.

## Navigation

| Commande du G29 | Action |
|---|---|
| **L3** | Depuis Conduite, passe de P1 à P2, P3 puis P1. Relâche les deux pédales, même désarmé. |
| **+** ou **−** | Depuis Conduite, modifie le gain du profil actif de 5 points, même en roulant. |
| **←** ou **→** | Désarmé, ouvre Réglages FFB ou reviens à Conduite hors édition. |
| **↑** ou **↓** | Sélectionne une ligne. |
| **Croix** ou clic de la molette | Ouvre un réglage, puis valide la nouvelle valeur. |
| **Molette**, **+ / −** ou flèches | Pendant l’édition, ajuste la valeur de 0 à 100 % par pas de 5. |
| **Rond** | Annule la saisie en cours. Hors édition, revient à Conduite. |
| **Triangle** | Revient à Conduite sans conserver une saisie non validée. Depuis Conduite, maintiens 1 s une fois désarmé pour ouvrir Diagnostic. |

### Lire les jauges et changer de sens

| En conduite | Palette gauche | Palette droite |
|---|---|---|
| ![Profil, gain, pédales et consigne signée](cyd/01-avant.png) | ![Marche arrière en orange](cyd/06-confirmation-ar.png) | ![Marche avant en turquoise](cyd/07-confirmation-av.png) |

**Gaz** et **Frein** indiquent l’appui sur les pédales. Pour connaître la consigne effectivement retenue par le D1, consulte la ligne **PWM variateur** du diagnostic. La jauge **Cons. FFB** indique la commande numérique signée de la station. Le couple réel du volant n’est pas mesuré.

En **Sport**, immobilise la voiture, relâche les deux pédales et reste au neutre au moins **0,5 s**. Donne un seul coup de palette. L’ancien sens reste affiché pendant une [demande en attente](cyd/08-attente-ar.png). Après acquittement du D1 au neutre, l’encart central apparaît pendant **1,2 s**, sauf alerte prioritaire. Le sens validé reste ensuite en haut de Conduite. La station ne mesure pas la rotation des roues.

En cas de refus, relâche les palettes et corrige la cause affichée avant de réessayer. Aucun appui refusé ne se déclenche plus tard. En **Race**, la marche arrière est indisponible. Consulte les [conditions de freinage et de changement de sens](technique.md#sélection-de-sens-et-freinage).

### Régler et mémoriser les profils

| Choisir l’effet | Modifier | Vérifier la sauvegarde |
|---|---|---|
| ![Six paramètres du profil actif](cyd/18-reglages.png) | ![Modification d’une valeur](cyd/19-edition.png) | ![Confirmation après relecture de la mémoire](cyd/20-memorisation.png) |

Les trois profils proposent les mêmes effets, réglables séparément. Le changement de profil en conduite prend **0,5 s**. Le gain affiché est celui du profil choisi.

- **Gain global** règle l’intensité du mélange. À zéro, le FFB se coupe. Pour le réactiver, désarme, remonte le gain, puis refais R3 et ☰.
- **Recentrage** règle le rappel vers le milieu en conduite. **Amortissement** freine le mouvement du volant.
- **Latéral + roulis** module les efforts en virage et à l’inclinaison du châssis. **Lacet** réagit à sa rotation autour de la verticale. **Bosses** traduit les variations d’accélération verticale.

**Pour isoler le roulis**, vérifie d’abord que « Latéral + roulis » et le gain sont non nuls. Sur un [P2 d’origine](technique.md#profils-de-départ-et-réglages-par-le-g29), seul le recentrage est réglé au-dessus de zéro parmi les effets.

La station applique les valeurs validées puis attend que les deux cartes soient désarmées et les effets arrêtés pour enregistrer. Après un changement en roulant, désarme, relâche les boutons et laisse la liaison se rétablir avant de couper le courant. La confirmation verte s’affiche dans **Réglages FFB**, hors édition. Si [l’enregistrement échoue](cyd/45-echec-sauvegarde.png), garde la station sous tension et vérifie le profil après la nouvelle tentative.

## Diagnostic

| Triangle maintenu 1 s | Perte du FFB en conduite | STOP physique |
|---|---|---|
| ![Roulis, lacet, PWM, âge et dernière coupure](cyd/22-diagnostic.png) | ![FFB interrompu, voiture toujours armée](cyd/39-ffb-interrompu.png) | ![Arrêt d’urgence verrouillé sur le D1](cyd/36-arret.png) |

| Indication | Vérification |
|---|---|
| Roulis et lacet | Incline la voiture, puis fais-la pivoter à plat. Le roulis mesure un angle, le lacet une vitesse de rotation. L’IMU se calibre automatiquement au repos. |
| PWM direction et variateur | Ce sont les consignes D6 et D7 rapportées par le D1. Désarmé et sans défaut, les deux valent normalement 1 500 µs. |
| Âge télémétrie | Temps depuis la dernière trame reçue par la station. Ce nombre ne donne pas la latence complète du FFB. |
| Dernière coupure | Dernière cause observée depuis la mise sous tension de la station. Un appui sur PS peut y remplacer un incident précédent. Pour garder la chronologie, utilise [FFB-5min.cmd](../FFB-5min.cmd). |
| Arrêt d’urgence | Coupe l’alimentation de traction, vérifie le STOP et sa liaison D5–GND, puis redémarre le D1. Le relâchement du bouton seul ne réarme rien. |

## Branchement sur la station

La cible est un **ESP32-2432S028**, ESP32 classique avec flash de 4 Mio et dalle ST7789 en paysage 320 × 240, tournée de 180°. Raccorde les trois fils hors tension.

| Station S3 | CYD | Fonction |
|---|---|---|
| GPIO17 · TX | GPIO22 · RX | S3 → CYD, contenu à afficher |
| GPIO18 · RX | GPIO27 · TX | CYD → S3, identification et confirmation de rendu |
| GND | GND | Masse commune |

Chaque carte reçoit son alimentation 5 V par sa propre prise USB. Utilise la prise USB-UART pour la S3 et réserve sa prise USB native au G29. Laisse les broches 3V3 séparées. Les GPIO utilisent des signaux **3,3 V**. La liaison UART v6 fonctionne à **115 200 bauds, 8N1**, sans contrôle de flux.

### Diagnostic de liaison

Si [Station hors ligne](cyd/00-hors-ligne.png) persiste, contrôle la masse et les deux croisements TX/RX. Vérifie que la S3 V11 et le CYD 1.8.0-cyd180 sont installés ensemble. Si l’affichage fonctionne mais que les réglages ne répondent pas, vérifie aussi le retour GPIO27 vers GPIO18, la liaison avec le D1 et la présence du G29. Relâche tous les boutons avant de réessayer.

La [station](../station/firmware/station-s3/main/main.cpp) envoie au plus 20 vues par seconde. Le [CYD](../station/firmware/dashboard-cyd/main/uart_link.cpp) confirme le numéro de la vue rendue environ toutes les 200 ms. Sans données fraîches, les barres d’appui et les changements de sens en attente ou confirmés expirent après 180 ms, les autres vues après 500 ms. Après 500 ms sans confirmation valide, la station suspend les réglages et annule une saisie en cours. Les commandes de conduite restent indépendantes de l’écran.

## Écran neuf ou issu de la V8

Ces instructions concernent le **CYD ESP32-2432S028, dalle ST7789 et flash 4 Mo** du montage. La mise à jour automatique accepte la version 1.7.0-cyd180. Pour un CYD de la V8 en 1.6.0-cyd180, la table Rustler est identique. Pour un écran neuf, il faut aussi installer le chargeur et la table.

Coupe les alimentations, débranche le faisceau UART et branche uniquement le CYD au PC. Identifie son port avec le gestionnaire de périphériques. Depuis la racine du dossier, dans un terminal **ESP-IDF 5.4.2**, compile la cible et remplace `COMx` ci-dessous par ce port. Choisis **une seule** des deux méthodes suivantes.

- **CYD neuf dédié au projet** — Le premier flash écrit le chargeur à `0x1000`, la table à `0x8000` et l’application à `0x10000`.

```sh
idf.py -C station/firmware/dashboard-cyd -D IDF_TARGET=esp32 build
idf.py -C station/firmware/dashboard-cyd -p COMx flash
```

- **CYD du dépôt V8 déjà identifié** — Mets à jour uniquement l’application. Le chargeur, la table et la mémoire des paramètres restent en place.

```sh
idf.py -C station/firmware/dashboard-cyd -D IDF_TARGET=esp32 build
idf.py -C station/firmware/dashboard-cyd -p COMx app-flash
```

Un programme compilé localement peut avoir une empreinte différente de celle de l’image distribuée. Ces commandes ESP-IDF ne créent pas la sauvegarde de l’installateur. Si l’origine du programme en place est inconnue, identifie-le avant toute écriture.

Attends la fin de la vérification. Vérifie que « Station hors ligne » est lisible à l’endroit. Débranche l’USB et reconnecte le faisceau hors tension. La station doit aussi être en V11.

## Compiler et tester

Pour installer la version distribuée, suis la [procédure d’installation](../README.md#installation) avec `Installer-CYD.cmd`. Pour compiler les sources, utilise un terminal ESP-IDF 5.4.2 à la racine du dépôt.

```sh
idf.py -C station/firmware/dashboard-cyd -D IDF_TARGET=esp32 build
```

Sous Linux avec g++ et C++17, lance le test du codec, du récepteur UART et du rendu RGB565. Pour recréer les 47 images dans un dossier séparé, la deuxième commande utilise aussi ImageMagick.

```sh
sh station/firmware/dashboard-cyd/tests/ecran.sh
sh station/firmware/dashboard-cyd/tests/ecran.sh --apercus
```

Les [sources graphiques](../station/components/cyd_ui/atlas-source/README.md) permettent de modifier les éléments du rendu. Le test logiciel ne vérifie ni la liaison électrique ni l’orientation physique de la dalle.
