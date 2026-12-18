# Migration Logitech G29 — 18/12/2026

Décision propriétaire : G29 unique cible de conduite. DFGT historique uniquement. Ne pas réutiliser ses qualifications, offsets, calibration NVS ou CAO sans nouvelle validation.

## USB et entrées (DEV-05/06/08)
- ESP-IDF 5.4.2, S3 USB natif, alimentation Logitech indépendante et VBUS protégé selon BOARD_PROFILE. Capture passive avant toute sortie.
- VID 046D, PID natif C24F attendu ; mode compatible C294 possible, à identifier par descripteurs et version. Ne jamais traiter C294 comme preuve d'un G29. Étudier la séquence de bascule native dans le pilote Linux, puis attendre la réénumération et renouveler l'epoch. Aucun ARM pendant cette phase.
- Capturer descripteur HID, interface, endpoints, report ID, longueur et rapports pour chaque commande. Direction nominale 14 bits, trois pédales indépendantes nominalement 8 bits ; vérifier offsets, polarités, hat, boutons et rapports sur le matériel. Refuser les rapports inconnus, tronqués ou périmés ; invalidation immédiate sur retrait, erreur ou changement de mode.
- Adapter le backend station-s3 avec profil G29 explicite, sans fallback DFGT. Conserver le contrat normalisé direction/accélérateur/frein et la sécurité. Embrayage, palettes et rapports de boîte en diagnostic seulement ; aucune marche arrière ni changement de rapport véhicule.
- Calibration G29 neuve obligatoire, liée à l'identité et au layout ; vérifier chaque pédale séparément et simultanément. Ne pas importer les anciennes valeurs DFGT.

## FFB (DEV-07/08)
- Références à examiner : https://github.com/berarma/new-lg4ff/blob/master/hid-lg4ff.c ; https://github.com/torvalds/linux/blob/master/drivers/hid/hid-lg4ff.c ; https://github.com/sonik-br/lgff_wheel_adapter ; https://github.com/botsofcog/LogiWheelHost . Vérifier révision, licence et prise en charge G29 avant réutilisation ; pas de copie GPL dans le projet MIT.
- Protocole Logitech legacy, pas TrueForce. Rapports de sortie de sept octets à confirmer avec descripteur et transport (report ID séparé si requis). Implémenter force constante signée, mise à jour, stop de tous les effets, désactivation autocenter et réglage de plage 270° initiale. Vérifier les vecteurs exacts contre une référence G29 avant émission ; aucun paquet DFGT présumé compatible.
- Writer USB unique, stop prioritaire, aucune file de forces périmées, aucun effet conservé après reconnexion. Modèle IMU, profils, gain et limites existants inchangés. Banc isolé sans voiture, Umax initial 0.05, coupure physique alimentation accessible. Vérifier signe, zéro, arrêt, latence, retrait USB et perte télémétrie ; si arrêt logiciel impossible couper l'alimentation. Pas d'activation avant qualification.

## CYD (DEV-06/14/15/16)
Proposition à valider par propriétaire : D-pad navigation, haut/bas sélection, gauche/droite ajustement en édition ; boutons physiques G29 à affecter après capture pour ARM maintenu, DISARM immédiat, STOP prioritaire, FFB OFF, valider, retour, accueil et mode dégradé. Le G29 possède une molette rouge crantée avec bouton central (correction 18/12/2026), mais pas de bouton GT central (PS en bas). STOP/DISARM indépendants des menus. Mode dégradé bloqué tant que remappage et indicateur indépendant non qualifiés. Vérifier accessibilité sur toute la plage ; pas d'ARM avant validation. UART et contrat radio inchangés.

## Recette et suivi
DEV-02 : revoir contrat logique des boutons et fixtures ; DEV-05/06 : capture et parseur avec tests de rapports réels, malformed, epoch et fraîcheur ; DEV-07 : encodeur FFB et tests octet par octet ; DEV-08 : preuves physiques ; DEV-14/15/16 : navigation ; DEV-19/20/21 : intégration et non-régression. Conserver les portes humaines et le DAG existants. CAO V0.7 DFGT historique : relever la base G29, dégagement, retenue et ventilation avant adaptation. Alimentation originale G29 à inventorier, aucun achat supposé.

Statut : transport passif existant retargeté vers C24F dans le chemin historique firmware/diag-g29 ; tests synthétiques adaptés mais non exécutés. C294 et C29A refusés. Manifeste et dispatch actualisés. Pilote de conduite, mapping exact, vecteurs FFB, compilation, tests et essais physiques non réalisés dans cette migration documentaire. Aucun firmware G29 livré.

## Modules candidats ajoutés
- `components/g27_raw/include/g27_raw.hpp` : extraction brute à layout explicite, aucun layout réel fourni, aucun lien runtime. Le hat 0..8 et les domaines sont des hypothèses à confirmer. Pas de décodage dédié du levier ni de gestion epoch/fraîcheur dans ce module pur.
- `components/g27_raw/include/g27_ffb.hpp` : encodeur de payloads 7 octets, sans transport. Référence Linux hid-lg4ff.c (blob 62f99a93210c9d28b91b64236874dfd7d3127f75), fonctions lg4ff_play, lg4ff_set_autocenter_default, lg4ff_set_range_g29 et mode ext09_g29 ; stop global F3 confirmé dans new-lg4ff, lg4ff_stop_effects. Seuls faits du protocole réimplémentés. Pas de copie du pilote GPL. La saturation du niveau protocolaire n'est pas une limite de sécurité ; appliquer le plafond du modèle en amont et une autorisation volatile avant toute émission.
- Deux tests CTest synthétiques g27_raw et g27_ffb ajoutés. Non exécutés dans cette intervention ; aucune preuve matérielle. Aucun writer USB, changement de mode automatique, ARM ni FFB actif. Les payloads de bascule ne sont utilisables qu'après preuve indépendante d'identité G29 en mode compatible.
