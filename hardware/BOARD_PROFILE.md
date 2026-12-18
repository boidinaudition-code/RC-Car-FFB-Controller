# Profil matériel de référence v0.6 — S3 N16R8 x2

**Migration G29 (18/12/2026) :** le G29 est la cible unique ; les mappings, qualifications et références DFGT ci-dessous sont historiques et ne font pas foi pour le G29. Voir [spécification prioritaire](../docs/g27-migration.md). Aucun ARM/FFB avant qualification G29.


Décision du 11 décembre 2026 : lot de cartes ESP32-S3 N16R8 à deux ports USB-C commandé par le propriétaire. Deux exemplaires utilisés, quantité totale du lot et prix non communiqués. Carte générique de type DevKitC-1, identification du vendeur et révision non établies ; la photo de brochage fournie ne constitue pas un schéma électrique. Les deux cartes ont le même profil MCU et des firmwares différents. Le CYD ESP32-2432S028 reste inchangé. Batterie Rustler confirmée : NiMH 6 cellules, 7,2 V nominal.

## Cibles de compilation
| Firmware | IDF_TARGET | Mémoire attendue |
|---|---|---|
| station-s3 | esp32s3 | 16 MiB flash, 8 MiB PSRAM octale |
| car | esp32s3 | 16 MiB flash, 8 MiB PSRAM octale |
| dashboard-cyd | esp32 | selon la révision réelle du CYD |

DEV-01 doit vérifier le marquage, mode flash et PSRAM (boot logs / esptool, test mémoire), partitionnement et tailles, construire deux applications S3 indépendantes et une application ESP32 classique. Utiliser UART0 via pont USB-UART pour flash/logs des S3 ; ne pas dépendre de l'USB Serial/JTAG natif du poste pendant USB Host. Ne pas coder en dur une fréquence flash non vérifiée. Aucune allocation PSRAM pour ISR, buffers USB DMA ou données devant rester accessibles cache désactivé sans preuve de compatibilité IDF ; respecter les capacités mémoire de chaque périphérique, garder chemins critiques en RAM interne. Aucun code n'est livré ici.

## Netlist de référence (voir aussi docs/wiring.md)
| Signal | Station S3 | Véhicule S3 | CYD |
|---|---|---|---|
| USB D- / D+ | GPIO19 / GPIO20, port natif | réservés USB, non utilisés par application | — |
| UART TX / RX | GPIO17 / GPIO18 | — | GPIO27 / GPIO22 proposés (révision à confirmer) |
| IMU SDA / SCL | — | GPIO8 / GPIO9 | — |
| PWM servo / ESC | — | GPIO4 / GPIO5 | — |
| Arrêt NC | — | GPIO6 | — |
| LED externe | — | GPIO7 | — |
| Activation buffer optionnel | — | GPIO10 | — |
| Alimentation | 5 V USB-UART | 5 V MP1584EN, pas simultanément USB | 5 V USB |
| Masse | GND commun UART et USB | GND commun IMU, ESC et servo | GND commun UART |

Ne pas utiliser GPIO35/36/37 (PSRAM octale R8), ni les lignes internes de mémoire GPIO26–34. Éviter les broches de strapping GPIO0/3/45/46 et les GPIO43/44 UART0. Ne pas se fier aux labels LED RGB intégrés de la photo : utiliser LED externe véhicule. Tous les GPIO de signaux sont en 3,3 V. Confirmer le brochage et l'absence de conflits sur les cartes reçues.

## Porte USB Host avant branchement du G29
Le propriétaire possède un adaptateur USB-C mâle vers USB-A femelle OTG. C'est l'option prioritaire, pas une preuve de VBUS disponible. USB natif GPIO19/20, second connecteur USB-UART pour alimentation/diagnostic. Aucun réglage de mux/BOOST/DEV_VBUS_EN spécifique à l'ancienne carte Espressif USB-OTG n'est applicable.
1. Identifier les deux connecteurs d'après sérigraphie, continuité et énumération ; inspecter schéma réel si disponible.
2. Alimenter par USB-UART avec source 5 V stable. Sans volant, mesurer VBUS/GND côté USB-A via testeur/breakout, vérifier polarité, tension sous charge d'essai appropriée et circuit de protection/limite de courant. Un 5 V à vide ne suffit pas.
3. Vérifier rôle USB-C/CC et l'absence de retour vers alimentation/PC ; ne pas relier plusieurs sources VBUS. Ne pas utiliser d'adaptateur Y passif d'injection non vérifié. Si VBUS absent ou protection non démontrée, utiliser une interface host dédiée avec source 5 V protégée, limitation de courant et isolation anti-retour adaptée à la carte, puis revalider. Pas d'achat imposé avant diagnostic.
4. Seulement après validation, connecter G29 (alimentation originale séparée), vérifier descripteurs/énumération, puis suivre DEV-08. Aucun mouvement de force par défaut.

## Alimentation véhicule
Module buck MP1584EN LYMISPIYA retenu par le propriétaire en remplacement du Hobbywing et du Pololu. Capture Amazon fournie : 4,5–28 V entrée, 0,8–20 V sortie réglable, 3 A annoncés, lot de dix à 8,99 € (0,899 €/module au prorata, prix affiché et non facture). Le courant de 3 A est une caractéristique annoncée, pas un courant continu validé sur ce mini-module. Il s'agit d'un abaisseur uniquement : une entrée de 4,5 V ne permet pas une sortie de 5 V. La marge de régulation réelle à 6 V ou lors des appels moteur doit être mesurée. Aucun maintien de 5 V garanti à basse tension. Le servo reste alimenté par BEC ESC, positifs séparés, masses communes.
Fusible de branche logique 1 A DC (32 V DC typique, pouvoir de coupure adapté à l'accu), placé près de la dérivation positive avant interrupteur et MP1584EN, fil 0,5 mm² proposé. Calibre initial, pas validation physique : à 5 V, charge estimée 0,575 A, Vin 6 V, rendement supposé 85 %, courant d'entrée estimé 0,56 A. Mesurer courant réel et courant d'appel, courbe de fusion, température et marge. Ne passer à 2 A que si mesures et capacité des fils/connecteurs/protection le justifient. Ne protège pas la traction. Condensateurs 470 µF/16 V + 100 nF sur 5 V, polarité et compatibilité et stabilité du MP1584EN à vérifier. Programmer accu débranché.

### Réglage et validation avant montage
- Accu débranché pendant câblage, identifier IN+/IN− et OUT+/OUT− selon sérigraphie réelle. Alimenter le module seul via source limitée en courant, ESP32 et IMU déconnectés ; ajuster le potentiomètre au multimètre à 5,00 V. Vérifier polarité, redémarrage et absence de surtension.
- Tester avec charge factice d'environ 0,6 A (par exemple résistance 8,2 Ω, puissance nominale 10 W, attention à la chaleur), puis charge réelle. Mesurer entrée et sortie avec alimentation représentative du NiMH, notamment 8,4 V, 7,2 V, 6,0 V et baisse progressive sous charge sans dépasser limites du module. Mesurer au scope ondulation/transitoires et température dans le boîtier. Critère initial : 4,75–5,25 V au rail 5 V, sans reset ni échauffement anormal, vérifier aussi tolérances de la carte réelle ; ne pas extrapoler aux 3 A annoncés. Fixer la tension minimale d'utilisation d'après mesures ; si marge insuffisante, revoir le régulateur (buck-boost) plutôt que contourner le failsafe.
- Installer le 470 µF/16 V et le 100 nF près de l'ESP32, vérifier stabilité et courant d'appel avec condensateurs présents. Isoler PCB et soudures des parties conductrices, fixer mécaniquement et protéger contre vibrations/projections en gardant la dissipation ; sécuriser le réglage sans produit conducteur et sans masquer les composants chauds. Essais de perturbations moteur seulement après portes de sécurité applicables.

Sources : [DevKitC-1 officiel (référence, pas schéma du clone)](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html), [MPS MP1584 (circuit intégré, pas certification du module)](https://www.monolithicpower.com/en/products/power-management/switching-converters-controllers/step-down-buck/converters/mp1584.html). Voir [BOM](BOM.csv), [câblage](../docs/wiring.md), [roadmap](../docs/ROADMAP.md). Aucun test matériel réalisé.

## Intégration mécanique véhicule — 12/12/2026
Voir [dossier véhicule](vehicle/README.md) : vidéo Moonlight V0.4 sur platine avant quatre points, commande V0.5 sur interface RX déportée 44 mm avec ESP32 au-dessus et IMU/buck sur socle. Le véhicule est une Rustler 4X4 6723 selon éclatés; 3018R/2056 sont les références illustrées, identification réelle toujours obligatoire. Le Moonlight est indépendant : 7,4–25,2 V annoncé, NiMH 7,2 V nominal ne garantit pas sa plage, ne pas alimenter par MP1584EN 5 V. Aucune modification du rail vidéo existant sans qualification. Les GPIO, netlist, fusible et portes électriques sont inchangés. Fixation conjointe, repère IMU, dégagements et température restent à valider.
