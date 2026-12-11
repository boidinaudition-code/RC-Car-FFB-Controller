# Architecture et décisions — v0.3

## Périmètre
Entrées : direction, accélérateur, frein, boutons du Logitech DFGT ; télémétrie : accélérations et vitesse angulaire du Rustler ; sorties : servo, ESC, couple volant. Pas de modification mécanique du volant, pas de contrôle du VTX, pas de pilotage autonome.

## A — référence Linux
Raspberry Pi OS Lite (Pi 3 si disponible), USB direct DFGT, alimentation d'origine du volant 24 V / 0,75 A (vérifier étiquette et polarité), alimentation Pi 5 V / 2,5 A. Un ESP32 DevKitC relié à un autre port USB du Pi assure la radio ESP-NOW. Côté véhicule un second ESP32 identique. Un PC Linux peut remplacer le Pi pour les premiers tests.
Logiciel : Python 3 + python-evdev + pyserial, pilote noyau hid-logitech/lg4ff et CONFIG_LOGITECH_FF ; vérifier EV_FF et FF_CONSTANT avec evtest/fftest. new-lg4ff seulement si nécessaire et compatible avec le noyau exact (DKMS, sauvegarde). Ne pas supposer que tous les effets sont disponibles.
Rechercher le périphérique stable /dev/input/by-id/*event-joystick, inspecter lsusb (DFGT natif 046d:c29a attendu), evtest et dmesg ; les codes ABS et leur sens doivent être mesurés. Pas d'accès root permanent ; groupe/udev limité au volant et au port série.
Le Pi n'est pas le récepteur et n'est pas nécessaire pour la vidéo.

## B — version autonome
ESP32-S3-USB-OTG (carte Espressif avec USB-A host alimentable) ; ou S3 DevKitC-1 + adaptateur host à injection VBUS protégée. Ne pas confondre port USB-UART et USB natif. USB D- GPIO19, D+ GPIO20 sur S3 nu ; 5 V VBUS protégé, jamais 24 V ; ne pas relier deux sources 5 V.
Bibliothèque [LogiWheelHost](https://github.com/botsofcog/LogiWheelHost) basée sur EspUsbHost : prise en charge DFGT annoncée, mais audit v0.3 : parseur générique et aucune branche de bascule native DFGT dédiée au commit inspecté ; ne pas utiliser en l'état sans validation. Elle ne fournit pas un moteur de force constante DFGT prêt à l'emploi. Les commandes de sortie propriétaire et leur transport (HID SET_REPORT ou endpoint OUT suivant descripteur) sont un jalon de développement. Le DFGT n'est pas assimilable à un périphérique USB PID générique.
Référence de comportement : [pilote Linux](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-lg4ff.c), [new-lg4ff](https://github.com/berarma/new-lg4ff). Relever captures USB sous Linux (usbmon/Wireshark) : identification, initialisation, plage, désactivation autocenter, force positive/négative, stop. Vérifier longueur de rapport, report ID, réénumération et timing. Ne pas copier le pilote GPL dans un projet sous une licence incompatible ; documenter les comportements, choisir une licence avant réutilisation de code.
Fixer la version Arduino ESP32 / EspUsbHost / LogiWheelHost après compilation et essai réel. Si le host Arduino ne permet pas la sortie voulue, ESP-IDF USB Host + HID bas niveau. Pas d'achat S3 obligatoire pour A. DFGT Control (MIT) devient une référence pour les rapports de sortie et les tests. S3 seul sur banc peut être évalué en parallèle du Pi avant intégration véhicule ; voir prior-art.md.

## Radio
ESP-NOW unicast chiffré, même canal 2,4 GHz, clés propres au couple, MAC autorisées, séquences/session et ACK applicatifs de santé. La confirmation MAC ne prouve pas l'exécution. Wi-Fi local sur un canal fixe choisi par mesure, pas de cloud, pas de vidéo. Portée non garantie, essais sur terrain privé et à vue ; ne pas se fier au flux vidéo pour confirmer le contrôle. Si une liaison plus robuste est nécessaire, étudier un système RC conventionnel homologué avec entrée trainer et télémétrie indépendante plutôt qu'augmenter la puissance. Respecter les limites RF locales.

## Véhicule
Conserver servo, ESC, BEC, batterie et faisceaux existants. Débrancher le récepteur Traxxas pour le prototype direct ; ne pas mettre deux sorties en parallèle. Le récepteur original reste disponible pour remise à l'origine. Une reprise par radio classique nécessitera un vrai multiplexeur de sécurité (hors V1). Le gyro interne du TSM ne remplace pas l'IMU accessible au firmware. Identifier le Rustler exact, ESC et batterie avant branchement ; PWM standard présumé mais à mesurer.
IMU LSM6DSOX I2C montée près du centre du châssis, axes repérés. Mesures envoyées au poste, pas de correction active de direction en V1. Capteur de vitesse de roue optionnel V3, éventuellement mesure de courant servo (proxy non calibré de charge). Un IMU seul ne mesure ni adhérence, ni couple au pivot, ni vitesse absolue.

## Ordonnancement cible (non mesuré)
IMU 208 Hz ; fusion/filtrage 100–200 Hz ; radio commandes 50 Hz et télémétrie 50 Hz ; FFB local 50 Hz, interpolation/limitation de pente ; PWM initial 50 Hz. Latence radio aller-retour p95 cible < 50 ms ; délai capteur→FFB p95 < 100 ms. Mesurer avec timestamps/écho, pas extrapoler à partir d'une fiche technique. Utiliser une file profondeur 1 (dernière donnée) plutôt qu'une accumulation de paquets anciens.

## Dossiers firmware futurs
- firmware/car : ESP32, IMU, PWM, watchdog, états.
- firmware/gateway : USB série encadré et radio.
- host/linux : calibration, contrôle, FFB, logs.
- firmware/station-s3 : backend USB natif, modèle FFB partagé.
- firmware/dashboard-cyd : interface graphique et lien UART (voir dashboard.md).
- tests : simulateur de télémétrie et tests sans matériel.
Aucun firmware livré ni test exécuté à cette étape.

## Tableau de bord intégré
Le CYD possédé est une IHM câblée indépendante (USB-série Linux, UART remappé en autonome). Les événements des boutons Logitech sont interprétés par le maître ; le CYD affiche les états confirmés. Le maître conserve les plafonds de couple, la sécurité, les profils et les boucles critiques. Voir [dashboard.md](dashboard.md) et [boîtier](../hardware/enclosure/README.md).

## Ajout v0.3 — abstraction et preuve de faisabilité
Séparer transport USB, parseur DFGT validé sur captures, calcul FFB et backend sortie. Un seul writer USB ; entrée invalide pendant toute réénumération. L'état connecté ne suffit pas à autoriser les commandes. Conserver un simulateur hors ligne du modèle FFB, avec replay de traces. Pas de changement de radio ou de matériel à ce stade.
