# Veille technique et projets comparables — 11 décembre 2026

Objectif : réutiliser ce qui est démontré pour notre DFGT + ESP32-S3 + CYD + Rustler, sans remplacer la vidéo Caddx. Les affirmations d'essais sont celles des auteurs ; aucun essai sur notre matériel n'a été exécuté. Aucun code tiers importé.

## 1. Sources prioritaires, inspectées au niveau du code

### LogiWheelHost (MIT) — candidat USB, pas un pilote DFGT validé
- [Dépôt](https://github.com/botsofcog/LogiWheelHost) ; [snapshot inspecté](https://github.com/botsofcog/LogiWheelHost/tree/28d2190460b131bddb1d0fa534affceef7bedc3e) ; [LogiWheelHost.h](https://github.com/botsofcog/LogiWheelHost/blob/28d2190460b131bddb1d0fa534affceef7bedc3e/src/LogiWheelHost.h).
- Abstraction EspUsbHost, callback de réception et état partagé protégé ; utile pour ne pas bloquer les boucles critiques.
- **Écart critique README/code** : le PID C29A est reconnu, mais le décodage par défaut utilise des offsets génériques (direction 4/5, pédales 6/7/8), et les masques de boutons sont indiqués comme vérifiés sur G923. Le code de connexion ne comporte pas de branche de bascule native DFGT dédiée : G29 et G923 seulement, sinon lecture du rapport courant. Le DFGT est mentionné dans un commentaire de commande native, ce qui ne constitue pas une implémentation.
- La reconnaissance d'un PID ne garantit ni le bon format ni la fraîcheur des commandes. Le callback de déconnexion remet l'adresse à zéro ; ne pas continuer à utiliser l'ancien snapshot. Notre adaptateur DFGT doit invalider ses entrées à toute déconnexion/réénumération.
- Retenir le transport USB ou directement EspUsbHost/ESP-IDF HID, mais écrire un parseur explicitement DFGT et vérifier chaque axe. Ne pas utiliser les masques G923 ou supposer 16 bits pour la direction DFGT. Ne pas transmettre de commandes au véhicule tant que la calibration n'est pas validée.

### DFGT Control (MIT) — référence prioritaire du protocole de sortie
- [Dépôt](https://github.com/tears-mysthrala/dfgt-control) ; [snapshot inspecté](https://github.com/tears-mysthrala/dfgt-control/tree/426d7007a1d40e4d2de5c5873959620f9066ec1c).
- [INPUT-MAPPING](https://github.com/tears-mysthrala/dfgt-control/blob/426d7007a1d40e4d2de5c5873959620f9066ec1c/INPUT-MAPPING.md) : capture physique du 29 juillet 2026, HID natif 046D:C29A. Attention aux différences entre le format Windows avec/sans filtre, le préfixe report ID et le buffer USB effectif. Direction logique 14 bits ; pédales indépendantes actives bas.
- [PROTOCOL-SOURCES](https://github.com/tears-mysthrala/dfgt-control/blob/426d7007a1d40e4d2de5c5873959620f9066ec1c/PROTOCOL-SOURCES.md) ; [DfgtReports.h](https://github.com/tears-mysthrala/dfgt-control/blob/426d7007a1d40e4d2de5c5873959620f9066ec1c/ffb-driver/shared/DfgtReports.h) ; [ProtocolTests.cpp](https://github.com/tears-mysthrala/dfgt-control/blob/426d7007a1d40e4d2de5c5873959620f9066ec1c/ffb-driver/tests/ProtocolTests.cpp).
- Format de sortie Windows : report ID nul et charge de 7 octets ; les générateurs testés concernent notamment force constante, plage, arrêt de tous les effets, autocenter et effets conditionnels. Le transport EspUsbHost peut vouloir le report ID séparé : ne pas concaténer aveuglément le buffer Windows.
- Générer des tests unitaires locaux des rapports (stop, zéro, valeurs bornées, signe, plage) en comparant avec les références. Un seul writer USB, état FFB explicite, aucun effet conservé après réinitialisation. Si transfert USB bloqué ou impossible, arrêt logiciel non garanti ; coupure du bloc Logitech accessible.
- Licence MIT autorise une réutilisation avec conservation des notices ; le pilote Windows complet n'est pas portable et ne doit pas être copié tel quel.

### g29emu et lgff_wheel_adapter — précédents microcontrôleurs
- [g29emu](https://github.com/alesimoes/g29emu) : auteur rapporte mode natif et FFB sur DFGT avec ATmega32U4 + MAX3421E. Molette et Enter figurent cependant dans ses boutons restant à implémenter. Pas de preuve d'une solution autonome S3 prête à flasher.
- [lgff_wheel_adapter](https://github.com/sonik-br/lgff_wheel_adapter) (GPL-3.0) : adaptateur RP2040, PIO USB, DFGT pris en charge en entrée/sortie. Référence alternative si le port S3 échoue ; ne pas changer de matériel avant essais. [GIMX](https://gimx.fr/wiki/index.php?title=Force_Feedback) et [new-lg4ff](https://github.com/berarma/new-lg4ff/blob/master/hid-lg4ff.c) complètent les références ; code GPL, aucune copie dans notre repo.
- [Logitech Open Source](https://opensource.logitech.com/) et la référence communautaire [Force Feedback Protocol V1.6](https://manuals.plus/m/f7fd33210f25909cf998d3dadb8942c7a689936fefb80a50d7fc41a62c5599ca.pdf) sont des pistes documentaires ; PDF non inspecté page à page ici. Ne pas utiliser le protocole TrueForce des volants récents pour DFGT.

## 2. Projets RC et télémétrie

| Projet | Apport | Décision |
|---|---|---|
| [ESP32-S3 RC Race Car](https://github.com/Kamalbura/esp32-rc-race-car), MIT | Architecture radio bidirectionnelle avec ACK, CRC, timeout 120 ms, calibration, séparation écran/contrôle ; cadence 100 Hz annoncée | Confirme l'intérêt de notre architecture. Comparer 50 et 100 Hz sur banc seulement après instrumentation ; ne pas reprendre les gains ou l'assistance de direction |
| [Open RC Spotter](https://github.com/jwachlin/open-rc-spotter), MIT | Plateforme de journalisation ESP32, IMU LSM6DS, repère de montage configurable, calibration 6 orientations, diagnostics | Retenir repère configurable, données brutes et corrigées, export de sessions pour rejouer le FFB. Pas besoin de GPS, EKF ou carte SD véhicule pour le MVP |
| [OpenDriftRC](https://github.com/doublej380-pixel/OpenDriftRC) / [site](https://opendriftrc.com/) | Profils terrain et journalisation des comportements | Inspiration pour réglage des profils et comparaison des enregistrements ; pas d'algorithme de contre-braquage embarqué pour notre V1 |
| [Sim-RC-Controller](https://github.com/bitsbits-exe/Sim-RC-Controller) | Pont Python/Arduino, volant et pédales, courbes d'entrée | Inspiration ergonomique et abstraction entrées ; pas d'ABS ni d'automatisme ajouté |
| [TLR-OpenRC](https://github.com/YoungstownRcClub/TLR-OpenRC) | Application Traxxas Slash, Pi, télémétrie et commandes depuis périphériques de jeu | Référence de projet RC complet, pas de FFB IMU démontré dans le README |
| [xTRAP](https://github.com/michauMiau/xTRAP), GPL-3.0 | ESP32 et IMU BMI270 | Le FFB est dans la liste des fonctions futures, pas une implémentation disponible |
| [Tether Rally](https://github.com/roman01la/tether-rally) | Capteur Hall, RPM et distance | Option vitesse V3 ; ne pas déduire une vitesse du seul accéléromètre |
| [Fablab Orléanais](https://www.fablab-orleanais.fr/projets/sim-racing-rc-car/) | Simulateur physique et données inertielles | Inspiration pour télémétrie, siège dynamique hors périmètre |

Les indications de fonctionnalités de ce tableau proviennent des README/pages publiques, pas d'un audit exhaustif de leurs implémentations.

## 3. Produits et prototypes proches

- [Sim2RC](https://www.sim2rc.com/) et [manuel 2.1 du 10/12/2026](https://www.sim2rc.com/manual) : adaptateur autonome volant USB vers PPM radio, réglages accessibles au volant, verrouillage des paramètres, visualisation des canaux. Le fabricant précise que son autocenter n'est pas un FFB fondé sur la télémétrie du véhicule. Retenir UX verrouillage, calibration et aperçu des axes ; compatibilité DFGT à vérifier avant achat, aucun achat recommandé pour le projet.
- [ApexRelay](https://apexrelay.eu/) : prototype PC + téléphone Android + interface ESP32 ; décrit un couple d'alignement synthétique à partir de l'accélération latérale et du lacet. Confirme la pertinence conceptuelle de notre modèle mais les algorithmes et applications ne sont pas publiquement disponibles selon le site. Les performances affichées sont déclaratives, pas extrapolables à notre système.
- [RCSIM](https://store.steampowered.com/app/5383000/RCSIM_Radio_Control_SimRacing_Bridge/) / [démonstration](https://www.youtube.com/watch?v=d9cAZi6Yc2I) : logiciel Windows expérimental pour sim rig et voiture réelle. Firmware [RCSIM_Arduino_ESP32](https://github.com/RCSIM-Git/RCSIM_Arduino_ESP32) signalé par l'index, mais page non accessible durant cette recherche. Ne pas présenter le FFB comme code libre réutilisable.
- [rc.rclub](https://www.instagram.com/rc.rclub/) reste l'inspiration initiale ; publication exacte et électronique non confirmées.

## 4. Améliorations retenues et ordre des essais

**P0 — preuve USB autonome, avant tout roulage.** Réunir le DFGT et la carte S3 sur banc, sans voiture. Capturer des rapports bruts au repos et pour chaque commande, comparer au DFGT Control. Tester identification native, report length, déconnexion/reconnexion. Valider le parseur sur captures fixes. Comparer transport de sortie avec le Linux de référence. Désactiver autocenter et valider à faible couple force constante et arrêt de tous les effets. Mesurer les temps de retour au zéro, y compris blocage/hôte tué ; aucun essai automatique de couple. Si échec, bloquer et corriger le backend S3 ; aucun repli Raspberry Pi.

**P1 — modèle de FFB découplé et reproductible.** Injecter des séries d'IMU fictives (immobile, virage gauche/droite, bosse, donnée périmée), puis enregistrer des séquences réelles à faible vitesse. Prévoir un outil hors ligne rejouant les données avec coefficients différents ; comparer la sortie bornée, les changements de signe et les saturations. Pas de hausse du plafond couple. Profil terrain et effet dynamique calibrés séparément.

**P2 — CYD utile au banc.** Page calibration des entrées avec valeurs brutes/normalisées, affichage de connexion USB et IMU, gain verrouillé en roulant, visualisation des saturations et des défauts, profils conservés par maître. Mappage HID provisoire dans dashboard.md, validation physique obligatoire.

**P3 — intégration radio.** Garder matériel/BOM et protocole actuels, vérifier les mesures de latence et pertes à la cadence initiale, aucun changement de fréquence sans résultats. Toujours séparer Caddx. Aucun changement de comportement véhicule, de portée ou d'autonomie.

**P4 — évolutions après validation.** Mesure vitesse Hall, mesure de charge de direction (courant servo ou capteur mécanique, non équivalent au couple réel sans calibration), éventuelle sensation d'allègement fondée sur un modèle validé. Pas d'assistance active, pas de pilotage autonome.

Aucun nouvel achat imposé par cette veille. Les références d'achat existantes restent inchangées.

## 5. Règles de réutilisation
Pour chaque dépendance, consigner version/commit, licence, modifications et tests. MIT : conserver la notice et le texte de licence en cas de copie. GPL : ne pas importer de code sans décision explicite de licence et respect des obligations de redistribution. Projet sans licence claire : inspiration et observations uniquement. Les liens ne constituent pas une validation. Notre dépôt ne prétend pas disposer d'un firmware fonctionnel à ce stade.

Décision v0.4 : les références Linux restent documentaires, aucun Raspberry Pi dans le MVP. Voir ROADMAP.md.

Mise à jour v0.5 : mêmes références USB/FFB et radio, carte N16R8 double USB-C aux deux extrémités, voir ../hardware/BOARD_PROFILE.md. La BOM évolue suite aux achats, aucun changement de protocole.
