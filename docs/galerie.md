# Les 47 écrans du Rustler V11

[Accueil](../README.md) · [Commandes et dépannage](ecran.md) · [Reproduire les rendus](../station/components/cyd_ui/atlas-source/README.md)

Les images proviennent du même code C++ que la dalle du CYD. Les valeurs sont simulées. Les numéros identifient les cas de test. L’ordre ci-dessous suit les gestes du pilote.

[Départ](#départ) · [Conduite](#conduite) · [Palettes](#palettes) · [Profils](#profils) · [Diagnostic et alertes](#diagnostic-et-alertes)

## Départ

La station attend la voiture et le volant. Le premier appui long prépare les effets. Le second arme la conduite.

| 23 · Connexion du volant | 24 · Centrage automatique | 25 · Centrage incomplet |
|:---:|:---:|:---:|
| ![Connexion du volant](cyd/23-attente-g29.png) | ![Centrage automatique](cyd/24-centrage.png) | ![Centrage incomplet](cyd/25-centre-incomplet.png) |

| 26 · Connexion de la voiture | 27 · Préparation de l’IMU | 28 · Retour au neutre |
|:---:|:---:|:---:|
| ![Connexion de la voiture](cyd/26-attente-voiture.png) | ![Préparation de l’IMU](cyd/27-imu.png) | ![Retour au neutre](cyd/28-neutre.png) |

| 29 · Choix du pilote | 30 · Maintien de R3 | 31 · Relâcher R3 |
|:---:|:---:|:---:|
| ![Choix du pilote](cyd/29-pret.png) | ![Maintien de R3](cyd/30-r3.png) | ![Relâcher R3](cyd/31-r3-ok.png) |

| 32 · FFB prêt | 33 · Maintien de ☰ | 34 · Relâcher ☰ |
|:---:|:---:|:---:|
| ![FFB prêt](cyd/32-ffb-pret.png) | ![Maintien de ☰](cyd/33-menu.png) | ![Relâcher ☰](cyd/34-menu-ok.png) |

| 35 · Armement en cours | 46 · Préparation | 05 · Armement confirmé |
|:---:|:---:|:---:|
| ![Armement en cours](cyd/35-armement.png) | ![Préparation](cyd/46-preparation.png) | ![Armement confirmé](cyd/05-arme-neutre.png) |

## Conduite

Le sens sélectionné, le profil et le gain restent visibles au-dessus des jauges.

| 01 · Marche avant | 02 · Marche arrière |
|:---:|:---:|
| ![Marche avant](cyd/01-avant.png) | ![Marche arrière](cyd/02-arriere.png) |

| 03 · Au freinage | 04 · Conduite sans FFB |
|:---:|:---:|
| ![Au freinage](cyd/03-frein.png) | ![Conduite sans FFB](cyd/04-sans-ffb.png) |

## Palettes

Le sens change après acquittement de la voiture. Après un refus, corrige la cause et appuie de nouveau.

| 08 · Demande en attente | 06 · Marche AR | 07 · Marche AV |
|:---:|:---:|:---:|
| ![Demande en attente](cyd/08-attente-ar.png) | ![Marche AR](cyd/06-confirmation-ar.png) | ![Marche AV](cyd/07-confirmation-av.png) |

| 09 · Pédales enfoncées | 10 · Neutre trop court |
|:---:|:---:|
| ![Pédales enfoncées](cyd/09-refus-pedales.png) | ![Neutre trop court](cyd/10-refus-neutre.png) |

| 42 · Mode Race | 43 · Deux palettes appuyées |
|:---:|:---:|
| ![Mode Race](cyd/42-race.png) | ![Deux palettes appuyées](cyd/43-deux-palettes.png) |

## Profils

L3 change de profil. Les boutons + et − modifient le gain. Une fois désarmé, ouvre les réglages pour ajuster les effets.

| 14 · L3 avant le départ | 11 · Passage à P2 | 12 · Passage à P3 |
|:---:|:---:|:---:|
| ![L3 avant le départ](cyd/14-profil-desarme.png) | ![Passage à P2](cyd/11-profil-p2.png) | ![Passage à P3](cyd/12-profil-p3.png) |

| 13 · Retour à P1 | 15 · Changement refusé | 16 · Hausse du gain |
|:---:|:---:|:---:|
| ![Retour à P1](cyd/13-profil-p1.png) | ![Changement refusé](cyd/15-refus-profil.png) | ![Hausse du gain](cyd/16-gain-plus.png) |

| 17 · Baisse du gain | 18 · Réglages FFB | 19 · Modification en cours |
|:---:|:---:|:---:|
| ![Baisse du gain](cyd/17-gain-moins.png) | ![Réglages FFB](cyd/18-reglages.png) | ![Modification en cours](cyd/19-edition.png) |

| 20 · Mémorisation | 45 · Échec de sauvegarde |
|:---:|:---:|
| ![Mémorisation](cyd/20-memorisation.png) | ![Échec de sauvegarde](cyd/45-echec-sauvegarde.png) |

## Diagnostic et alertes

Maintiens Triangle pendant une seconde depuis Conduite, voiture désarmée. Une alerte prioritaire peut interrompre les confirmations.

| 21 · Maintien de Triangle | 22 · Diagnostic | 00 · Station hors ligne |
|:---:|:---:|:---:|
| ![Maintien de Triangle](cyd/21-triangle.png) | ![Diagnostic](cyd/22-diagnostic.png) | ![Station hors ligne](cyd/00-hors-ligne.png) |

| 36 · Arrêt physique D5 | 37 · Liaison perdue | 38 · Perte du G29 |
|:---:|:---:|:---:|
| ![Arrêt physique D5](cyd/36-arret.png) | ![Liaison perdue](cyd/37-liaison.png) | ![Perte du G29](cyd/38-usb.png) |

| 39 · FFB interrompu seul | 40 · IMU indisponible |
|:---:|:---:|
| ![FFB interrompu seul](cyd/39-ffb-interrompu.png) | ![IMU indisponible](cyd/40-sans-imu.png) |

| 41 · Gain nul | 44 · Défaut |
|:---:|:---:|
| ![Gain nul](cyd/41-gain-nul.png) | ![Défaut](cyd/44-defaut.png) |
