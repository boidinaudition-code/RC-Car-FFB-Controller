# IMU-CAL baseline numérique de CONCEPTION v1

Statut : baseline de conception autorisée par Romain pour avancer sur DEV-02, non qualifiée physiquement et soumise à revue indépendante. Base de travail : `979e167`. Complément strict du §3 de [l'assistant IMU-CYD](imu-calibration-cyd.md), sans modification firmware, wire, records, DAG ni fixtures v4. Ce document ne gèle pas à lui seul DEV-02 et n'autorise aucun FLASH, ARM, RUN, FFB, essai de banc ou action matérielle. Qualification des seuils et du montage en DEV-21 ; audit DEV-22 et portes humaines conservés.

## 1. Provenance et conventions

- Source capteur consultée : ST [LSM6DSOX, DS12814 Rev 4, juin 2024](https://www.st.com/resource/en/datasheet/lsm6dsox.pdf), §6.1 p.26 (ODR accel/gyro indépendantes), §9.15 tableau 51 p.54 et §9.16 tableau 55 p.55 : ODR `0101` = 208 Hz pour chacun. Configurer/vérifier les deux flux et leur association ; une ODR commune ne prouve pas leur synchronisme. Les plages ±16 g / ±2000 °/s restent celles de [force-feedback.md §1–2](force-feedback.md). Aucun seuil de stabilité, de face ou de mouvement du véhicule ne découle de DS12814.
- Tous les nouveaux seuils ci-dessous sont des choix de conception prudents, pas des performances mesurées ni des valeurs constructeur. Pas de tolérance automatiquement élargie, d'apprentissage du montage, de gain d'échelle ou de réestimation pour faire réussir une capture.
- Calculs et future implémentation en SI : accélération m/s², gyro rad/s, angle rad, temps s monotones locaux d'acquisition. Les degrés sont employés ici pour la lisibilité opérateur : convertir une fois par `rad = deg*pi/180`, taux de même. `g = 9,80665 m/s²`. Norme = norme euclidienne 3D ; moyenne = moyenne arithmétique des échantillons distincts de la fenêtre. Aucune compensation gravité ni filtre FFB dans les mesures de calibration.
- `a_i`, `w_i` : mesures brutes SI ; `R` : permutation signée capteur → véhicule X avant/Y gauche/Z haut, orthonormale et det+1 ; `b_a`, `b_w` : biais candidats en repère brut. Mesures corrigées `f_i = R*(a_i-b_a)` et `omega_i = R*(w_i-b_w)`. Ne jamais soustraire la gravité pour reconnaître une face. Biais anciens non requis et non réutilisés pour masquer une capture invalide.

## 2. Gardes communes et temps

Pendant toutes les phases, y compris mouvement de lacet : identité/montage attestés, données finies, accel/gyro appariés, FIFO sans perte/overflow, I2C sain, acquisition distincte et consécutive à 208 Hz nominal vérifiée. Rejeter doublon, réordonnancement, horodatage non monotone, donnée absente, non finie ou périmée ; aucune interpolation de trou, répétition, extrapolation ni décimation cachée. Chaque intervalle satisfait `0,003 <= dt < 0,015 s`, mais cette garde seule ne prouve pas la continuité : un échantillon manquant détecté par le suivi FIFO/cadence invalide même si dt <15 ms. Cadence réelle non conforme → refus et diagnostic, jamais adaptation silencieuse.

Conserver les protections de force-feedback.md : rail sur n'importe quel axe brut `abs(a) >= 0,98*16*g` ou `abs(w) >= 0,98*(2000*pi/180)` → rejet ; absence de nouveau sample `>=15 ms` → défaut local ; âge IMU transmis `>=30 ms` → invalide ; warm-up sain `>=200 ms` après réinitialisation, sans réarmement. Les timers de liaison, interlocks et annulations du document parent restent prioritaires, y compris pendant une fenêtre ou un calcul.

Une fenêtre de 3 s est un bloc continu de nouveaux échantillons avec `t_dernier - t_premier >=3 s`, clôturé au premier échantillon qui atteint cette durée. À ODR idéale : 624 intervalles, 625 échantillons, et non 624 copies représentant prétendument 3 s. Ne pas compter le temps d'attente, le warm-up ni une fenêtre interrompue. Horloge interne étendue monotone avec wrap matériel géré ; saut/reset ou ambiguïté temporelle → rejet/annulation selon la garde existante. Pas de succès sur une durée raccourcie par arrondi.

Rejet de capture → progression zéro, motif et nouvelle tentative par Enter frais à la même étape ; conserver les faces antérieures saines. Échec de revue finale biais/orientation/identité → abandon du brouillon complet. Défaut nouveau/perte/STOP → annulation selon le parent, pas simple retry. Inactivité `>=60 s` et durée transaction `>=300 s` restent inclusives ; aucune sous-phase, retry ou retransmission ne prolonge ces délais.

## 3. Immobilité et faces (étapes 2–7)

Pour chaque fenêtre statique, appliquer simultanément :

| Mesure | Acceptation (égalité admise sauf mention stricte) |
|---|---|
| Chaque gyro brut | `norm(w_i) <=5*pi/180 rad/s` |
| Chaque accélération brute | `g-0,5 <=norm(a_i) <=g+0,5 m/s²` |
| Stabilité accel | `max_i norm(a_i-mean(a)) <=0,25 m/s²` |
| Stabilité gyro | `max_i norm(w_i-mean(w)) <=1*pi/180 rad/s` |
| Durée, continuité et santé | §2, 3 s sans trou |

Il s'agit d'écarts vectoriels maximaux à la moyenne, ni RMS, ni écart-type, ni trois tolérances indépendantes par axe. Un seul sample hors limite rejette la fenêtre. Les bornes brutes 5 °/s et g±0,5 s'appliquent aux fenêtres statiques, pas au mouvement manuel de lacet (§5).

Direction attendue à partir du montage mécanique attesté, jamais choisie pour convenir aux données : les étiquettes du parcours sont des directions de force spécifique `d` : +Z, −Z, +X, −X, +Y, −Y dans cet ordre. Après transformation, exiger `dot(normalize(R*mean(a)), d) >=cos(10*pi/180)` : demi-angle maximal 10°, égalité admise ; moyenne nulle/non finie → refus. Ce premier contrôle sans biais est volontairement conservateur ; une capture qui le rate n'est pas sauvée par le biais calculé ensuite. Refaire le même contrôle avec `R*(mean(a)-b_a)` en revue finale.

Appariement bijectif : énumérer les permutations signées de det+1 compatibles avec les six moyennes brutes et leurs étiquettes ; exiger une seule solution et son égalité avec le montage attesté. Chaque axe brut est utilisé une seule fois ; les deux faces opposées d'un axe véhicule doivent désigner le même axe brut et des signes opposés. Les directions brutes normalisées des deux faces d'une paire sont séparées d'au moins 160° ; celles de deux axes différents d'au moins 70° (bornes inclusives, conséquences des cônes de 10°). Appliquer aussi ces séparations aux directions corrigées en revue. Les cônes ne se recouvrent pas. Refuser face répétée, mauvaise face, axe dupliqué, ambiguïté, réflexion det−1 ou conflit avec le montage ; ne jamais corriger silencieusement le manifeste ou réordonner les étapes.

Les calculs acquis restent inchangés : par axe brut associé, `b_a[j] = (mean_plus[j]+mean_minus[j])/2`, les signes plus/moins étant ceux de cet axe brut ; demi-différence positive dans `[g-0,5; g+0,5]` ; résidu transversal corrigé en norme `<=0,5 m/s²` pour chaque face. Aucun gain d'échelle. Les gardes sont cumulatives : le cône de 10° ne dispense pas de la borne transverse plus serrée. Enregistrer et relire le record kind4 v1 avec la convention biais brut avant R déjà acquise, sans nouveau champ.

## 4. Biais gyro et contrôle indépendant (étape 8)

1. À plat +Z, acquérir un bloc d'estimation de 3 s avec toutes les gardes statiques du §3 et de direction +Z, puis fixer `b_w = mean(w)` ; `b_a` et R restent ceux des six faces validées.
2. Après la fin de ce bloc, acquérir un second bloc de 3 s, strictement disjoint : premier timestamp supérieur au dernier de l'estimation, aucun sample partagé. Pas de nouveau Enter ni d'étape UI ajoutée entre les deux blocs ; cette sous-phase est une vérification automatique, pas une capture suivante.
3. Même santé, continuité, immobilité, direction +Z et stabilité du §3, plus norme accel corrigée dans `[g-0,5; g+0,5]` sur chaque sample des deux blocs. Dans le contrôle indépendant, chaque sample satisfait `norm(R*(w_i-b_w)) <1*pi/180 rad/s` STRICT : égalité rejetée. Vérifier seulement la moyenne résiduelle serait insuffisant et ne constitue pas cette baseline. Aucun recentrage du biais, retrait de tendance ni nouvelle estimation sur le bloc de contrôle. Une dérive résiduelle invalide entraîne refus, pas un biais opportunément remplacé.

L'étape 8 dure donc au minimum 6 s, pas une unique fenêtre de 3 s. Le temps statique hors lacet devient 24 s (six faces + estimation + contrôle), au lieu des 21 s historiques. La durée totale 300 s reste inchangée. À la progression UI, compter les deux blocs réellement acceptés ; jamais afficher succès après l'estimation seule.

## 5. Lacet positif manuel (étape 9)

Choix de conception : 30–90° intégrés, mouvement 0,5–4 s, et deux bornes transverses simultanées. Ce contrôle vérifie le signe et la cohérence du geste, pas un cap absolu, une mesure de trajectoire ou un essai véhicule. Pas de retour en orientation azimutale de départ demandé : « repose à plat » signifie +Z, pas rotation inverse.

- Enter frais lance l'attente de départ ; acquérir une immobilité initiale +Z continue de 3 s avec §§2–4 (y compris résiduel corrigé strict <1°/s, sans réestimation). Les biais restent figés pour tout le geste. Afficher ensuite l'instruction de pivoter à gauche ; cette qualification initiale ne déclenche aucun actionneur.
- Déclenchement : premier sample avec `norm(omega_i) >5*pi/180 rad/s` après le bloc initial. Il doit satisfaire `omega_z >5*pi/180` (positif gauche), sinon rejeter le geste (sens ou axe incorrect). À égalité 5, attendre ; les gardes statiques restent nécessaires jusqu'au déclenchement. Prendre `t0` au sample immédiatement précédent pour inclure l'intervalle de franchissement. Aucun mouvement précoce avant immobilité initiale validée ne peut être retenu.
- La fin `t1` est le premier sample d'un bloc final +Z de 3 s entièrement accepté avec les mêmes gardes statiques, direction et résiduel strict que le bloc initial. Un candidat final commence quand ces gardes ponctuelles sont satisfaites ; la stabilité vectorielle est vérifiée sur le bloc complet. Si un candidat final échoue, il ne constitue pas une fin : poursuivre seulement tant qu'une fin valide peut encore commencer à `t1-t0 <=4 s`, sinon refuser. Aucun timeout n'est suspendu pendant cette confirmation. Ne pas relancer silencieusement un geste après rejet.
- Durée du mouvement `T=t1-t0` dans `[0,5;4] s`, égalités admises. Les 3 s de confirmation finale ne sont pas incluses dans T mais leurs échantillons restent soumis aux gardes communes. À 4 s, seul un début de bloc final situé à temps peut encore être confirmé ; sans candidat recevable, refuser dès dépassement de 4 s. Aucun succès avant confirmation finale complète. Sans déclenchement, rester en attente sous les délais 60/300 s, sans inventer une rotation.
- Sur `[t0;t1]`, intégrer les gyro corrigés avec dt réels et quadrature trapézoïdale. `theta_z = integral(omega_z dt)` doit appartenir à `[30*pi/180;90*pi/180] rad`. Pas de clamp au seuil, pas de valeur absolue pour masquer un signe négatif.
- Transverse : `theta_perp = integral(norm((omega_x,omega_y)) dt)` ; exiger `theta_perp <=10*pi/180 rad` ET `theta_perp <=0,25*theta_z`. Intégrer la norme instantanée, pas la norme du vecteur intégré : des roulis/tangages opposés ne doivent pas s'annuler. Utiliser trapèzes sur la norme aux extrémités de chaque intervalle.
- Inversion significative : refuser dès `omega_z <=-1*pi/180 rad/s` sur un sample, OU si `theta_reverse = integral(max(0,-omega_z) dt) >=1*pi/180 rad`. Les deux égalités sont rejetées. Le second contrôle empêche de masquer une longue inversion faible par une forte rotation positive. Intégrer les parties négatives par trapèzes, sans annulation par le mouvement positif. Ces seuils d'inversion sont eux aussi des choix de conception non qualifiés.

Pendant le mouvement, NE PAS appliquer gyro brut <=5°/s, g±0,5, cône +Z ni stabilité statique ; ce serait incompatible avec le geste demandé. Maintenir intégralement santé/rails/FIFO/horodatages/fraîcheur, toutes les sécurités et délais du §2 et du parent. Réappliquer toutes les gardes statiques aux immobilités initiale/finale. Les durées proposées impliquent des vitesses moyennes de lacet bien supérieures à 5°/s : cette borne brute n'est pas un plafond de rotation. Minimum statique complet incluant départ/arrêt lacet : 30 s, plus mouvement et manipulations, sans allonger la transaction.

## 6. Preuves, portée et suite

Exécuter depuis la racine `python tools/reference/imu_calibration_baseline_v1.py` (bibliothèque standard, sans réseau ni matériel). Contrôles synthétiques ciblés de la baseline : métriques vectorielles/bornes statiques, cônes et bijection, fenêtre indépendante, intégrales/durée/transverse/inversion et données invalides. Ces calculs sont hors produit, sans driver, transport, NVS ni sorties matérielles. Ils ne constituent pas une implémentation firmware ni une preuve N/I/H de la matrice IMUC ; les familles IMUC-04/05/06/07 ne passent pas globalement sur ce script.

DEV-10/20 devront éprouver les composants de production, bruits/biais, quantification SI du record, cadences/horloges réelles, pertes et machine de capture complète. DEV-21 devra mesurer et qualifier ces critères sur montage identifié (incertitude des faces/gabarit, stabilité, dérive thermique, mouvement indépendant et signe, vibrations), avec données brutes/instruments/opérateur/SHA/configuration et décision propriétaire. Critère impossible à tenir → diagnostic et arbitrage documenté, jamais élargissement automatique. Aucune qualification physique n'est revendiquée, aucune porte ni interlock n'est levé.
