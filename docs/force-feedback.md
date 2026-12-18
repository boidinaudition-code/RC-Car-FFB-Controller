# Modèle de retour de force FFB v1.0 — MVP

**Migration G27 (18/12/2026) :** le G27 est la cible unique ; les mappings, qualifications et références DFGT ci-dessous sont historiques et ne font pas foi pour le G27. Voir [spécification prioritaire](g27-migration.md). Aucun ARM/FFB avant qualification G27.


Spécification de conception compatible [contrats v4](contracts.md), [matrice de sécurité](safety-matrix.md) et [registre](../config/parameters.json), section ffb_model. Paramètres techniques non éditables depuis le CYD. Le modèle synthétise une sensation, pas une mesure de couple, vitesse, adhérence ou sous-virage. Aucun effet ne pilote le servo. Les résultats synthétiques ci-dessous ne prouvent ni stabilité mécanique du DFGT, ni latence physique, ni qualité du ressenti. DEV-02/09/10/22 revoient la référence, DEV-08/21 qualifient le matériel avant roulage.

## 1. Chaîne et cadences

```mermaid
flowchart LR
 I[IMU 208 Hz] --> C[Repère, biais, gravité]
 C --> A[Anti-alias 12 Hz ordre 4]
 A --> T[Télémétrie 50 Hz]
 T --> F[Filtres effets station 100 Hz]
 W[Volant HID] --> V[Position et dérivée]
 V --> M[Recentrage et amortissement]
 F --> D[Latéral, lacet, texture et activité]
 M --> S[Somme, protections, plafond, quantification]
 D --> S
 S --> H[Writer HID unique]
 K[Sécurité] --> S
 K --> H
```

Voiture : acquisition IMU nominale 208 Hz (±16 g, ±2000 °/s), échantillons synchrones accel/gyro, compensation gravité et anti-alias **avant** émission 50 Hz. Station : calcul cible 100 Hz (10 ms), horloge locale u32, x issu du volant normalisé après calibration, +gauche ; maintien de dernière valeur valide (ZOH) entre rapports et paquets. Pas d'interpolation à partir du futur, pas d'intégration pour vitesse. Émettre dernier échantillon filtré disponible, imu_age_ms = âge du dernier échantillon effectivement traité au moment de TX, pas âge incluant le groupe de retard du filtre. FFB recalculé indépendamment du rendu CYD. Writer USB cadence à qualifier DEV-08, coalescer dernière force, jamais accumuler des commandes ; STOP hors file, purger anciennes forces, pas de réactivation à la reconnexion.

## 2. Véhicule — traitement IMU

Repère droit X avant, Y gauche, Z haut. Appliquer permutation signée orthonormale de déterminant +1, calibration de biais en SI avant calcul. Au repos, accéléromètre spécifique corrigé de biais f ~ (0,0,+g), g=9,80665 m/s². Gyro omega en rad/s, +lacet gauche ; soustraire biais mesuré immobile. Calibration initiale opérateur à plat, moteur déconnecté, 3 s continues ; rejeter si norme gyro >5°/s, norme accélération hors g±0,5 m/s², mouvement/saturation ou orientation non prouvée. Accumuler moyenne gyro et direction de gravité ; ne pas confondre biais accel avec gravité. Calibration multi-orientations et validation point 8. Ne pas recalibrer automatiquement en mouvement.

Estimation d'un vecteur unitaire n représentant la verticale **vers le haut dans le repère véhicule**. Initialiser n = normalize(mean(f)) après calibration immobile. Pour chaque échantillon consécutif, dt en secondes (horodatage acquisition) :

```text
n_pred = normalize(n - dt * cross(omega, n))
residual = f - g*n_pred
if abs(norm(f)-g) <= 0.35 and norm(omega) <= 0.35
   and norm(residual) <= 0.6:
    a = 1-exp(-dt/2.0)
    n = normalize((1-a)*n_pred + a*normalize(f))
else:
    n = n_pred
a_vehicle = f - g*n
```

Les seuils sont des propositions prudentes, pas preuve de détection de mouvement. Ce filtre complémentaire corrige lentement l'attitude seulement lorsque mesures compatibles avec gravité ; une accélération soutenue peut encore biaiser l'estimation, et le gyro dérive. Rejeter normalisation dégénérée, données non finies, saturation, erreur I2C, identité incorrecte, FIFO overflow ou échantillon manquant détecté ; IMU_INVALID, aucune sortie active. Ne pas fabriquer des données manquantes. La validation de la disponibilité et du repère est distincte de l'activité. Rail rejet >=98 % de la plage brute capteur sur un axe. Horodatage ms (ou µs interne) intervalle attendu 3 à <15 ms ; FIFO doit garantir échantillons consécutifs à ODR nominale, pas de calcul filtre à 208 Hz sur des données décimées accidentellement. Pas de nouvelle donnée >=15 ms -> défaut local. Retour sain exige >=200 ms continus de samples corrects après réinitialisation filtres et attitude correctement initialisée (recalibration immobile si attitude perdue), sans réarmement automatique. Attitude calculée ici seulement, pas une seconde compensation au poste.

### Anti-alias avant 50 Hz

Filtre Butterworth numérique passe-bas d'ordre 4, fc=12 Hz à fs=208 Hz, deux biquads en cascade Q=0,541196100146197 puis 1,306562964876377, sur chacun des six canaux corrigés (ax,ay,az,gx,gy,gz), états indépendants. Coefficients fixes pour ODR nominal vérifiée ; si cadence réelle non conforme, bloquer validation et recalculer/qualifier, ne pas adapter silencieusement. Réinitialiser états à zéro et respecter warm-up. Notation w=2*pi*fc/fs, alpha=sin(w)/(2Q), a0=1+alpha, c=cos(w) :

```text
b0=b2=(1-c)/(2*a0); b1=(1-c)/a0
a1=-2*c/a0; a2=(1-alpha)/a0
y=b0*x+z1
z1=b1*x-a1*y+z2
z2=b2*x-a2*y
```

Réponse calculée du filtre seul : -0,158 dB à 8 Hz, -3,010 dB à 12 Hz, -26,835 dB à 25 Hz, -46,076 dB à 40 Hz, -67,434 dB à 60 Hz. Atténuation finie, pas suppression totale des alias ; texture haute fréquence volontairement limitée par radio 50 Hz. Le filtre introduit un retard (à mesurer avec le système complet). Éviter les filtres supplémentaires non spécifiés au véhicule. Sérialiser SI selon contrat v4 (centi-m/s², dixièmes °/s), arrondi au plus proche ties away from zero, bornes vérifiées avant conversion ; si saturation représentable impossible, IMU invalide, pas de clamp silencieux. imu_age_ms >=30 ou invalide -> défaut ; station ne peut pas extrapoler une donnée absente. Maintenir délais radio existants.

## 3. Station — algorithme déterministe

Référence exécutable [ffb_reference.mjs](../tools/reference/ffb_reference.mjs), calcul offline indépendant du firmware. Entrées : x [-1,1], ax/ay/az m/s² corrigés, r=gz rad/s, âge RX local et âge IMU transmis, validités, allowed (autorisation du module sécurité), cap et gain. Les angles absolus ne sont pas requis. Toute configuration/cap invalide, NaN, input/IMU invalide, imu_age>=30 ms, RX_age>=150 ms ou dt hors [1,30] ms -> sortie 0 + stop_requested, valid=false, réinitialiser état ; le module sécurité retire allowed et latch le défaut (IMU_INVALID si IMU, USB_INVALID si HID, CONFIG_INVALID si config, INTERNAL_FAULT si dt) ; jamais réarmer le modèle seul après une faute. Lorsque allowed=false, zéro et arrêt immédiat, réinitialisation même si horloge invalide. La santé USB indépendante de l'activité reste à qualifier DEV-05/08 ; ne pas imposer un timeout de rapports immobiles inventé. Une erreur de transport FFB est bloquante même si l'effet est désactivé.

Premier tick autorisé : initialiser prev_x=x, v/ax_f/ay_f/r_f/road/gate/u=0, base_z=az, compteurs=0, émettre 0. Ticks suivants dt modulo u32. LPF(y,x,fc,dt)=y+(1-exp(-2*pi*fc*dt))*(x-y). Tous les filtres station évoluent à chaque tick (ZOH des entrées), pas de second filtre attitude.

```text
v = LPF(v, clamp((x-prev_x)/dt, -4, 4), 12, dt)
ax_f = LPF(ax_f, ax, 10, dt)
ay_f = LPF(ay_f, ay, 10, dt)
r_f  = LPF(r_f, r, 10, dt)
base_z = LPF(base_z, az, 5, dt)
road_f = LPF(road_f, az-base_z, 12, dt)
```

Dérivée bornée avant filtrage ; si aucune nouvelle position mais USB saine, x constant, v décroît. Le dt utilisé est celui du modèle (et non un intervalle nominal supposé), éviter dérivée brute entre deux rapports événementiels. La texture est une bande utile approximative 5–12 Hz, pas un choc haute fréquence reproduit exactement. Sa polarité est arbitraire (vertical converti en commande signée), pas un couple direction mesuré.

### Activité et vieillissement

age_proxy = RX_age_ms + imu_age_ms, **borne indicative** : ne comprend ni transport aller ni retard filtre, ne pas l'appeler latence bout-en-bout. freshness = clamp((100-age_proxy)/60,0,1). Plein effet dynamique jusqu'à 40 ms, atténuation linéaire jusqu'à 100 ms. À >=150 ms RX ou IMU invalide, arrêt FFB total et sécurité, pas seulement baisse des effets. Avant cette échéance, si données valides mais vieillissantes, recentrage/amortissement locaux peuvent subsister ; ce n'est pas une autorisation de dépasser le délai. Timers ACK et autres interverrouillages indépendants restent prioritaires.

Activité m=hypot(ax_f,ay_f), |r_f|. Si age_proxy<=40 : activer après >=60 ms consécutives avec m>=0,65 m/s² OU |r_f|>=0,22 rad/s ; désactiver après >=300 ms consécutives avec m<=0,35 ET |r_f|<=0,12. Sinon réinitialiser compteurs et état actif. g_motion (0..1) monte linéairement en 150 ms vers 1 quand actif, redescend en 350 ms sinon, utilisant dt réel. Une bosse verticale seule à l'arrêt ne doit pas activer les effets dynamiques. Un mouvement rectiligne à vitesse constante n'est pas observable ; cette heuristique n'est ni vitesse ni détecteur fiable de déplacement. Pas d'affichage de vitesse/adhérence déduite.

### Cinq contributions et protections

Coefficients appliqués = anciennes pleines échelles × réglage effet /100 ; SOFT v1 ajusté au point 7 : Kc=0,020, Kd=0,008, Ka=0,009, Kr=0,003, Kb=0,0045, selon parameters.json et [driving-profiles.md](driving-profiles.md). Les traces historiques du point 6 utilisent les coefficients SOFT antérieurs 0,040/0,012/0,024/0,009/0,003. L_i=floor(cap_permille*gain_pct/100), L=L_i/1000. Gain agit sur le plafond, pas directement sur les coefficients.

```text
center = -Kc*x*(0.6+0.4*abs(x))*(0.65+0.35*g_motion*freshness)
damp   = -Kd*clamp(v/4,-1,1)
lateral= -Ka*clamp(ay_f/5,-1,1)
yaw    = -Kr*clamp(r_f/3,-1,1)
road   = clamp(Kb*clamp(road_f/5,-1,1),-0.25*L,+0.25*L)
dyn    = clamp(g_motion*freshness*(lateral+yaw+road),-0.60*L,+0.60*L)
if dyn*v > 0:
    dyn *= 1-clamp((abs(v)-0.5)/1.5,0,1)
raw    = center+damp+dyn
target = clamp(raw,-L,+L)
```

Rappel progressif plus souple autour du neutre, échelle idle 65 % même à l'arrêt ; la modulation d'activité n'est pas un recentrage dépendant de la vitesse. Amortissement oppose la dérivée filtrée. Latéral et lacet opposent la direction du virage (ay/r positifs gauche => force droite), pas de contre-braquage autonome. Garde d'assistance dynamique : si dyn accompagne la rotation filtrée, atténuer entre 0,5 et 2 s^-1, annuler au-delà ; ne pas toucher aux termes dissipatifs. C'est une heuristique anti-amplification, pas une preuve de passivité/stabilité. Cap dynamique 60 % L, texture seule 25 % L avant gate. Normalisateur vertical ramené de 10 à 5 m/s² suite au premier essai synthétique (résolution trop faible) ; aucun relèvement du plafond.

Limiter **uniquement la montée de magnitude** : prev=clamp(u_prev,-L,L), si prev*target<=0 partir de 0, sinon si |prev|>|target| prendre target immédiatement ; u=clamp(prev+clamp(target-prev,-1,5*dt,+1,5*dt),-L,L). Changement de signe part de zéro dans le même tick, sans persistance de force opposée ; pas nécessairement un tick entier à zéro. Réduction limite/force et STOP immédiats, jamais lissés à la baisse. Sortie i16 millièmes = clamp(trunc_toward_zero(1000*u),-L_i,L_i). État continu u conservé, ne pas réinjecter la valeur quantifiée dans slew. saturated = |raw|>L ; journaliser contributions et taux de saturation. Un effet réglé à zéro produit contribution exactement zéro. Aucun mouvement de servo déclenché par le modèle.

## 4. Prévention des oscillations et qualification

Amortissement local, garde d'assistance, bande passante bornée, limite dynamique, rappel progressif et hausse limitée constituent une première protection. Un modèle testé en boucle ouverte ne démontre pas la stabilité avec volant/mains/USB/retards mécaniques. Ne pas chercher à exciter une résonance ni augmenter un plafond pour compenser saturation. DEV-08 : vérifier signe à faible force, autocenter natif désactivé, arrêt d'effet, délai HID, expiration réelle d'effet, coupure 24 V accessible, aucun enfant à proximité, support rigide ; si oscillation, effet inattendu ou arrêt non garanti, interrompre, réduire gains/coefficients et refaire preuves. DEV-21 moteur déconnecté : vérifier filtres et latence instrumentée, EMI, fonctionnement intégré. Si cible capteur->FFB p95 <100 ms non atteinte, documenter répartition délai/retard filtre et réduire/ajuster effets après revue, jamais assouplir les protections radio. Les réglages 180–900° et cap >50 restent conditionnés par validation. Banc actif distinct selon safety-matrix.md, aucune activation implicite.

## 5. Simulation de référence effectuée

[Traces JSON](../tests/fixtures/ffb/model-v1.json), 14 scénarios, 2 754 pas de 10 ms (un cas de saut d'horloge volontaire), 18 assertions ciblées plus vérification des bornes à chaque pas. Entrées station synthétiques déjà corrigées/anti-aliasées, filtre anti-alias testé séparément par sinusoïdes à 208 Hz ; pas simulation dynamique de la voiture ni test du driver. La compensation gravité est testée séparément sur vecteurs idéaux par [imu_reference.mjs](../tools/reference/imu_reference.mjs) : [11 contrôles](../tests/fixtures/ffb/imu-gravity-v1.json), six orientations, accélérations longitudinales/latérales, rotation pure (résidu max 0,000033 m/s² sur données parfaites), NaN et gap. Ne pas extrapoler cette précision au capteur réel. Le modèle offline seul se réinitialise après erreur ; l'intégration doit interdire toute reprise via le module sécurité. Référence JS sans dépendance de production, uniquement outil mathématique reproductible ; DEV-09 implémente C++17 et DEV-19 rejoue le même modèle natif. Aucun firmware compilé ici.

| Cas | Résultat simulé |
|---|---|
| Immobile centré, choc vertical seul | 0 millième |
| Virages gauche/droite | opposés exactement, pic 15 millièmes, 96 ticks saturés sur 241 par virage |
| Rotation volant gauche/droite | symétrique, pic 15 millièmes |
| Terrain 8 Hz en activité | pic 1 millième (texture faible à SOFT initial) |
| Freinage longitudinal seul, volant centré | zéro force direction, activité possible |
| Baisse gain 100->10 % (cap 50) | <=5 millièmes au tick de baisse |
| Télémétrie vieillissante | dynamique nulle à age_proxy>=100, arrêt à RX>=150 |
| STOP, IMU invalide, dt anormal | zéro immédiat logique |
| Wrap horloge, NaN, dt=0, age IMU=30 | wrap accepté ; autres invalides |

Limite importante de la référence historique du point 6 : la simulation indique une saturation fréquente en virage et en rotation rapide avec le plafond SOFT initial très bas. Elle a aussi montré l'effet route proche de la résolution de 1 millième. Ne pas augmenter le cap pour corriger ; les profils v1 ajustés au point 7 éliminent la saturation de somme dans le virage synthétique modéré, mais pas dans la rotation rapide. Compression douce non retenue, modèle inchangé. Voir driving-profiles.md pour les comparaisons et les limites. La quantification HID réelle reste DEV-07/08. Les résultats ne prouvent pas que le ressenti sera satisfaisant.

Reproduire hors ligne à la racine du dépôt (Node.js optionnel, pas requis pour compilation/firmware, aucun réseau) :
```sh
node --input-type=module -e 'import fs from "node:fs"; import {build} from "./tools/reference/ffb_reference.mjs"; const p=JSON.parse(fs.readFileSync("tests/fixtures/ffb/reference-config-v1.json","utf8")); console.log(JSON.stringify(build(p)))' > /tmp/ffb-model-v1.json
```
Le [registre figé de référence](../tests/fixtures/ffb/reference-config-v1.json) garantit la reproductibilité après évolution des profils. Conserver le registre correspondant à la trace : un changement de profil/coefficients implique nouvelle fixture versionnée et revue, pas remplacement silencieux. Comparer flottants à tolérance numérique (1e-6 normalisé), sortie entière ±1 millième aux frontières numériques uniquement ; zéro sécurité et plafonds exacts. Vérifier signes, effet nul, slew sur hausse, clamp et arrêt au tick, activité, anti-alias, invalidité, wrap. DEV-10 reproduire les 11 contrôles en C++ et ajouter tests biais/bruit, vecteur gravité et rotation (puis captures réelles), FIFO/gap/saturation et délai. DEV-19/20 vérifier intégration sécurité et replay, mesurer p95 réel, pas une simple extrapolation du filtre.

## 6. Backend et limites futures

Seul backend embarqué : HID natif S3 et encodeur DFGT spécifique, writer unique. [Veille](prior-art.md) : DFGT Control générateurs MIT et pilote Linux références documentaires, vérifier report ID nul et séparation par transport, pas de copie GPL ni portage Windows. Capture PC facultative, aucun ordinateur requis en exploitation. Ne pas supposer expiration d'effet matériel, arrêt physique indispensable. V3 éventuel : vitesse roue/ESC mesurée et géométrie calibrée pour r_ref=v*tan(delta)/empattement ; un résidu ne prouve pas une perte d'adhérence. Marche arrière, vitesse estimée, contrôle servo par FFB et modification vidéo hors MVP.

## Extension v4 — transition qualifiée
Modèle mathématique v1 et fixtures figées inchangés. Pour hausse gain armé NORMAL, 1 pas/250 ms maximum ; switch armé qualifié, interpolation linéaire des cinq coefficients sur 500 ms en conservant filtre/dérivée/activité. Plafond du gain cible, baisse de plafond immédiate ; limiter hausse de magnitude à 0,05/s avant quantification avec accumulateur fractionnaire, passage par zéro en inversion, clamp final, STOP/OFF bypass. Pas de second switch pendant transition. Édition effet désarmée invalide qualification live. Préférence persistée distincte de l'autorisation, marqueur de session avant ARM, FFB OFF en mode dégradé et après défaut/coupure jusqu'à acquittement. Voir [driving-v4.md](driving-v4.md). Les tests en boucle ouverte ne qualifient pas la stabilité mécanique.

## Implantation V0.5 : accélération au point IMU
La télémétrie est une accélération locale au capteur, corrigée de gravité, pas une mesure garantie au centre de gravité. Pour un point fixe du châssis de déport r, a_IMU = a_ref + alpha × r + omega × (omega × r). DEV-10/19/21 : relever repère et déport en mm avec incertitude, vérifier signes et bruit sur rotations contrôlées, puis rejouer les traces. Aucun changement de modèle, wire ou compensation par dérivation gyro sans revue DEV-02 et qualification ; conserver la fixation rigide.
