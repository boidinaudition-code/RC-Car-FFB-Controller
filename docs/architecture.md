# Architecture et décisions — v0.6

## Périmètre
Entrées : direction, accélérateur, frein, boutons du Logitech DFGT ; télémétrie : accélérations et vitesse angulaire du Rustler ; sorties : servo, ESC, couple volant. Pas de modification mécanique du volant, pas de contrôle du VTX, pas de pilotage autonome.

## Architecture autonome unique
Le Raspberry Pi et la passerelle sont abandonnés. PC de développement facultatif pour capture USB et tests, jamais requis en exploitation.
Deux ESP32-S3 N16R8 identiques à double USB-C (type DevKitC-1, lot commandé). Station : port USB natif et adaptateur OTG possédé ; D- GPIO19, D+ GPIO20. Vérifier rôle Host, VBUS protégé et isolation anti-retour avant volant ; interface externe conditionnelle. Véhicule : mêmes MCU et mémoire, brochage spécifique GPIO8/9 I2C, GPIO4/5 PWM, GPIO6 stop NC, GPIO7 LED, GPIO10 buffer optionnel. Ne jamais utiliser GPIO35/36/37 (PSRAM octale). Voir [profil matériel](../hardware/BOARD_PROFILE.md).
Bibliothèque [LogiWheelHost](https://github.com/botsofcog/LogiWheelHost) basée sur EspUsbHost : prise en charge DFGT annoncée, mais audit v0.3 : parseur générique et aucune branche de bascule native DFGT dédiée au commit inspecté ; ne pas utiliser en l'état sans validation. Elle ne fournit pas un moteur de force constante DFGT prêt à l'emploi. Les commandes de sortie propriétaire et leur transport (HID SET_REPORT ou endpoint OUT suivant descripteur) sont un jalon de développement. Le DFGT n'est pas assimilable à un périphérique USB PID générique.
Référence de comportement : [pilote Linux](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-lg4ff.c), [new-lg4ff](https://github.com/berarma/new-lg4ff). Relever captures USB sous Linux (usbmon/Wireshark) : identification, initialisation, plage, désactivation autocenter, force positive/négative, stop. Vérifier longueur de rapport, report ID, réénumération et timing. Ne pas copier le pilote GPL dans un projet sous une licence incompatible ; documenter les comportements, choisir une licence avant réutilisation de code.
Stack proposée : ESP-IDF natif USB Host + HID, C++17, versions à épingler après compilation (DEV-01). DFGT Control (MIT) devient une référence pour les rapports de sortie et les tests. S3 seul sur banc doit être évalué avant intégration véhicule ; voir prior-art.md.

## Radio
ESP-NOW unicast chiffré, même canal 2,4 GHz, clés propres au couple, MAC autorisées, séquences/session et ACK applicatifs de santé. La confirmation MAC ne prouve pas l'exécution. Wi-Fi local sur un canal fixe choisi par mesure, pas de cloud, pas de vidéo. Portée non garantie, essais sur terrain privé et à vue ; ne pas se fier au flux vidéo pour confirmer le contrôle. Si une liaison plus robuste est nécessaire, étudier un système RC conventionnel homologué avec entrée trainer et télémétrie indépendante plutôt qu'augmenter la puissance. Respecter les limites RF locales.

## Véhicule
Conserver servo, ESC, BEC, batterie et faisceaux existants. Débrancher le récepteur Traxxas pour le prototype direct ; ne pas mettre deux sorties en parallèle. Le récepteur original reste disponible pour remise à l'origine. Une reprise par radio classique nécessitera un vrai multiplexeur de sécurité (hors V1). Le gyro interne du TSM ne remplace pas l'IMU accessible au firmware. Batterie NiMH 6 cellules 7,2 V confirmée ; identifier le Rustler exact, ESC et connecteur avant branchement ; PWM standard présumé mais à mesurer.
IMU LSM6DSOX I2C montée près du centre du châssis, axes repérés. Mesures envoyées au poste, pas de correction active de direction en V1. Capteur de vitesse de roue optionnel V3, éventuellement mesure de courant servo (proxy non calibré de charge). Un IMU seul ne mesure ni adhérence, ni couple au pivot, ni vitesse absolue.

## Ordonnancement cible (non mesuré)
IMU 208 Hz ; fusion/filtrage 100–200 Hz ; radio commandes 50 Hz et télémétrie 50 Hz ; FFB local 50 Hz, interpolation/limitation de pente ; PWM initial 50 Hz. Latence radio aller-retour p95 cible < 50 ms ; délai capteur→FFB p95 < 100 ms. Mesurer avec timestamps/écho, pas extrapoler à partir d'une fiche technique. Utiliser une file profondeur 1 (dernière donnée) plutôt qu'une accumulation de paquets anciens.

## Dossiers firmware futurs
- firmware/car : ESP32-S3 N16R8 (esp32s3), IMU, PWM, watchdog, états.
- firmware/station-s3 : ESP32-S3 N16R8 (esp32s3), backend USB natif, modèle FFB partagé.
- firmware/dashboard-cyd : ESP32 classique (esp32), interface graphique et lien UART (voir dashboard.md).
- tests : simulateur de télémétrie et tests sans matériel.
Aucun firmware livré ni test exécuté à cette étape.

## Tableau de bord intégré
Le CYD possédé est une IHM câblée indépendante (UART remappé). Les événements des boutons Logitech sont interprétés par le maître ; le CYD affiche les états confirmés. Le maître conserve les plafonds de couple, la sécurité, les profils et les boucles critiques. Voir [dashboard.md](dashboard.md) et [boîtier](../hardware/enclosure/README.md).

## Ajout v0.4 — abstraction et preuve de faisabilité
Séparer transport USB, parseur DFGT validé sur captures, calcul FFB et backend sortie. Un seul writer USB ; entrée invalide pendant toute réénumération. L'état connecté ne suffit pas à autoriser les commandes. Conserver un simulateur hors ligne du modèle FFB, avec replay de traces. Radio ESP-NOW inchangée ; couche de transport abstraite, aucun nouveau mode radio dans le MVP.

Voir [roadmap](ROADMAP.md) pour le découpage du développement.

## Alimentation v0.6
MP1584EN LYMISPIYA ajusté à 5,00 V, fusible logique 1 A DC initial, NiMH 6 cellules. Module buck : vérifier marge de régulation à basse tension, ondulation, température et courant d'appel avant validation. Bloc 24 V Logitech indépendant et alimentation station 5 V. Voir wiring.md et BOARD_PROFILE.md.

V4 approuvée : la station possède aussi courbes globales, qualification live, préférence FFB et mode DEGRADED_CYD avec indicateur indépendant à qualifier ; CYD reste rendu passif, voiture autonome applique frein/limites localement. Pas de modification matérielle ni d'activation reverse sans validation. [Règles v4](driving-v4.md).
