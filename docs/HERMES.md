# Handoff Hermes

**Évolution demandée le 12/12/2026 :** [assistant IMU guidé sur CYD](imu-calibration-cyd.md), 10 étapes, sans PC en usage normal. Socle v4 inchangé pour reproductibilité ; extension v5 à geler/revoir avant S1. Aucun lancement d'agents ni validation matérielle.


Lire en premier [AGENTS.md](../AGENTS.md), applicable à tous les agents et relecteurs, puis [decisions.md](decisions.md), ROADMAP.md, dev-tasks.json, architecture.md, [contracts.md](contracts.md), protocol.md, dashboard.md, force-feedback.md et test-plan.md. Le manifeste est une description neutre des cartes, pas une API d'import. Découvrir les profils installés, mapper role/difficulty, créer une fois par ID avec le corps complet (objectif, livrables, acceptation, liens, contraintes), lier selon depends_on, conserver les IDs Hermes. Les cartes human_gate sont bloquées jusqu'à validation humaine documentée. Ne pas créer de tâche de développement Raspberry Pi, ni importer du code GPL sans décision de licence. Pas de secrets, pas de tests physiques simulés comme réels. Utiliser une branche par ticket et intégrer par PR revues ; orchestrateur coordonne contrats, branches et tests. Préparer les cartes et affectations, ne pas les exécuter lui-même. Consulter la documentation Kanban de la version installée avant les appels.

**Prompt définitif et procédure de lancement : [launch-hermes.md](launch-hermes.md).** Compléter chaque carte avec [dispatch-plan.json](dispatch-plan.json) et consulter [audit de préparation](reviews/preparation-audit-v4.json). Les 49 liens canoniques incluent les trois ajouts approuvés. Aucun Kanban créé ni agent lancé dans cette préparation.

## Dispatch du jalon logiciel hors matériel

Suivre le [jalon logiciel](ROADMAP.md#jalon-logiciel-sans-matériel) : lancer sur préflight vert, intégrer DEV-01 puis faire geler et revoir le **v5 strict** en DEV-02, puis poursuivre les cartes logicielles jusqu’à DEV-20 sans solliciter de manipulation physique. La branche DEV-08/G1 reste en attente et ne bloque pas DEV-20. Pour les cartes logicielles, les demandes de capture, d’identification et de mesure matérielles sont des preuves reportées aux portes prévues, non des résultats de simulation. Ne clôturer ni G1–G4 ni DEV-24 sur la seule preuve logicielle.

## Révision matériel v0.5
Lire hardware/BOARD_PROFILE.md avant dispatch. Station et voiture sont toutes deux ESP32-S3 N16R8, CYD reste ESP32. Ne pas utiliser les anciens GPIO ni le pilotage VBUS de la carte USB-OTG dédiée. Les 24 IDs et dépendances sont inchangés ; actualiser les descriptions des cartes existantes à partir du manifeste plutôt que recréer des doublons. Si un agent a commencé sur les anciennes cibles, coordonner la migration et vérifier CI.

Révision v0.6 : MP1584EN LYMISPIYA remplace le Hobbywing. DEV-21 doit valider réglage, charge, marge Vin/Vout, ondulation, température et fusible. Aucun changement de cible, GPIO, contrat radio ou dépendance ; mettre à jour le ticket existant, pas de doublon.

Référence historique v4 : formats v1/v2/v3 supplantés. DEV-02 vérifie tests/fixtures/contracts/v4.json pour les régressions, gèle le v5 strict avec les extensions IMU CYD et publie les types communs avant S1. DAG 49 liens approuvés, portes humaines inchangées.

Matrice de sécurité v1.2 : lire [safety-matrix.md](safety-matrix.md) et [69 oracles](../tests/fixtures/safety/scenarios-v1.json) avant DEV-02/04 ; DEV-20 vérifie interactions, DEV-22 revue indépendante. Oracles spécifiés, non exécutés ; pas de modification des portes humaines ou du DAG.

Paramètres v2 : lire [config/parameters.json](../config/parameters.json), [parameters.md](parameters.md) et [116 oracles](../tests/fixtures/parameters/scenarios-v1.json). DEV-02/14 vérifient registre/types, DEV-09/11/13/15/16/17 consomment les mêmes valeurs ; pas de doublons, pas de nouveau ticket ; contrat v4. Valeurs initiales non validées physiquement.

Modèle FFB v1 : DEV-09/10/19 utilisent [force-feedback.md](force-feedback.md), config/parameters.json/ffb_model, tools/reference et tests/fixtures/ffb. 18 assertions FFB/filtre + 11 contrôles IMU idéaux effectués offline, aucun firmware ou matériel testé. Reproduire en C++ et vérifier intégration sécurité. Ne pas relever cap pour résoudre saturation ; point 7 affine profils.

Profils v1 : [driving-profiles.md](driving-profiles.md), config/parameters.json et fixtures profiles ; DEV-09/14/15/19/20 reproduisent 42 replays, 34 assertions et stress 9000 ticks. Les fixtures FFB historiques restent figées, modèle inchangé, courbes expo/progressivité intégrées v4, références historiques figées. Validation matérielle ouverte.

Calibration v1 : lire [calibration.md](calibration.md), config/parameters.json/calibration et tests/fixtures/calibration/v1.json ; DEV-06/10/11/14/15/16/20 implémentent et vérifient selon responsabilité ; pour l'IMU appliquer en plus l'extension cible v5 référencée ci-dessus. Service passif isolé pour premier boot, jamais ARM/RUN ; essais actifs localement seulement après qualification, lease borné. 43 calculs de référence, 10 vecteurs de records, 38 oracles comportementaux, aucune validation firmware ou physique.

Simulation système v1 : lire [simulation.md](simulation.md), tools/reference/system_reference.mjs et tests/fixtures/system/v1.json. 25 scénarios/56 assertions exécutés sur modèle abstrait, pas firmware. DEV-19/20 doivent réutiliser les composants C++ de production avec adaptateurs factices et exécuter les oracles complets ; ne pas porter le simulateur JS en firmware. Aucune porte humaine levée.

Diagnostic v1 : lire [diagnostics.md](diagnostics.md), [log-format.md](log-format.md), tests/fixtures/diagnostics/v1.json et modèle vierge evidence/diagnostic-template.md. Console locale uniquement, aucun ARM/RUN ni PWM brut, lease qualifié ; 66 cas abstraits exécutés, 18 oracles d'intégration non exécutés. DEV-19 possède format/rejeu, agents composants exposent diagnostic, DEV-04/20 vérifient sécurité et DEV-08/21 qualifient matériel. Aucune porte humaine levée.

Décision propriétaire : supprimer le deadman de conduite (palettes réservées), conserver START volontaire/SELECT/GT/NC, délais et toutes autres protections. Contrat radio/UART v4 strict ; réviser cartes existantes avant dispatch, aucune compatibilité v1/v2/v3. Lease d'essai de banc séparé, sans palette imposée.

QCM approuvé : [driving-v4.md](driving-v4.md), 14 paramètres, 41 vecteurs, cas de politique abstraite v4 + 24 oracles natifs/HIL à vérifier, trois dépendances appliquées, licence MIT. Vérifier préflight Node réel v4 avant dispatch ; ne pas lancer les agents sans autorisation explicite. Indicateur indépendant, FFB live, frein et plage 270° restent à qualifier. Les six modèles historiques ne sont pas preuve firmware.

Correctifs audit : [responsabilités et couverture](audit-corrections-v4.md), exécuter audit_consistency.mjs en plus du préflight ; conserver résultats par oracle et SHA.

Les portes véhicule RV2–RV7 complètent les portes humaines existantes, sans nouvelle carte ni arête. Voir [roadmap véhicule](../hardware/vehicle/ROADMAP.md) et critères DEV-21/22/23/24. RV7 clôture les preuves après les essais autorisés, pas avant ceux-ci.
