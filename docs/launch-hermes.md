# Lancement Hermes — dossier de passation v1

Date : 11/12/2026. **Préparation documentaire terminée, développement non démarré par cette revue.** L'orchestrateur doit appliquer AGENTS.md et vérifier la version réelle d'Hermes, ses profils, accès Git et fonctions Kanban. Aucun appel Hermes effectué ; aucun ID externe ou agent fictif. Le propriétaire peut autoriser DEV-01 après préflight Node v4 réel. Les trois liens supplémentaires sont approuvés et appliqués ; aucun agent lancé.

## Sources et procédure

1. Lire README.md, AGENTS.md, decisions.md, ROADMAP.md, dev-tasks.json (canonique pour IDs/DAG/critères), [dispatch-plan.json](dispatch-plan.json) (complément de carte par ID), [audit](reviews/preparation-audit-v4.json). Les références de chaque carte sont vérifiées présentes ; les livrables futurs ne sont pas supposés exister.
2. Enregistrer SHA de main effectivement lu, statut Git et état Kanban existant. Découvrir profils réels et commandes de la version installée ; ne pas supposer que le JSON est importable. Si aucun profil compétent, signaler plutôt qu'inventer un nom ou masquer un risque.
3. Rechercher les 24 IDs dans le projet Kanban, réutiliser les cartes uniques, mettre à jour le corps complet avec goal, deliverables, acceptance, role, difficulty, phase, priority, read_first, write_scope, required_evidence et handoff. Préserver historique, preuves et blocages existants. Doublon ou conflit -> arbitrage manuel, ne pas supprimer automatiquement. Conserver mapping DEV-ID -> ID Hermes et état de synchronisation ; pas de secret dans Git.
4. Créer uniquement les liens depends_on canoniques, dans l'ordre topologique. Les trois liens approuvés sont actifs ; vérifier DEV-04 avant DEV-08/17 et DEV-14 avant DEV-13. Les parents doivent être intégrés à un SHA accessible, pas simplement « code écrit ». Vérifier les dépendances externes de preuve avant de déclarer prêt.
5. Le premier dispatch réel est DEV-01 seulement. DEV-02 après acceptation de DEV-01. DEV-02 gèle interfaces, schémas, responsabilités et décisions transverses avant ouverture de S1. Les autres cartes sont PENDING/BLOCKED selon preuves réelles, pas toutes assignées en cours. Aucun build, CI, revue ni HIL déclaré réussi sur les fixtures préparatoires.
6. Dispatch sur front de cartes prêtes, selon capacité et profils disponibles (pas nombre d'agents arbitraire). Une branche dev/DEV-XX-description par carte, base avec parents intégrés. Travaux concurrents sur domaines disjoints ; accès exclusif aux fichiers partagés sous contrôle intégrateur. PR ciblée, tests réellement exécutés et revue ; auteur ne valide pas ses propres changements critiques. Jamais de merge automatique critique. Correction dans carte/PR existante si possible ; nouveau ticket ou changement DAG après accord propriétaire. Une carte ne peut être DONE avant fusion/intégration et preuves applicables.
7. Si blocage, geler seulement le chemin dépendant ; conserver informations et poursuivre branches indépendantes prêtes. Un écart critique exige correction et revalidation, pas assouplissement d'un test. Réviser contrats, manifeste, roadmap et fixtures ensemble si arbitrage approuvé. Les portes humaines restent bloquées jusqu'à décision écrite et preuves matérielles.

## Exécution sans intervention physique

Objectif de l’orchestration actuelle : atteindre le [jalon logiciel DEV-20](ROADMAP.md#jalon-logiciel-sans-matériel) avec builds, tests natifs et virtuels, CI et revues, sans demander de manipulation au propriétaire. Après un préflight vert et DEV-01 intégré, DEV-02 doit geler et faire revoir le contrat actif v5 strict ; les références v4 sont historiques. Attendre les seuls parents canoniques des cartes logicielles ; ne pas attendre G1 pour DEV-20. Laisser DEV-08 et DEV-21 à DEV-24 non validés en l’absence des preuves et accords requis. Aucun changement de DAG, de limites de sécurité ou de conditions de publication.

## Graphe et capacité

24 tickets, 49 liens directs, 10 vagues topologiques (pas des durées). Maximum théorique de 8 cartes dans une vague ; l'exécution réelle peut chevaucher les vagues si dépendances satisfaites. Ne pas attendre DEV-08 pour implémenter la station ou la voiture : G1 est exigée avant G2, pas avant la simulation.

| Vague | Cartes |
|---:|---|
| 1 | DEV-01 |
| 2 | DEV-02 |
| 3 | DEV-03, 04, 05, 06, 09, 10, 14, 16 |
| 4 | DEV-07, 11, 12, 15, 17, 19 |
| 5 | DEV-08 (G1), 13, 18 |
| 6 | DEV-20 |
| 7 | DEV-21 (G2) |
| 8 | DEV-22 (G3 audit indépendant) |
| 9 | DEV-23 (G4) |
| 10 | DEV-24 |

Priorité de planification indicative en parallèle : sécurité, USB/FFB et contrats, car ils conditionnent intégration et preuves. Ne pas confondre priorité avec droit de commencer avant parent. Les cartes de difficulté 5 exigent expert + revue indépendante ; si un seul agent disponible, propriétaire doit organiser une revue indépendante avant acceptation critique.

### Trois dépendances approuvées et appliquées

| Parent -> enfant | Justification |
|---|---|
| DEV-04 -> DEV-08 | G1 consomme le lease de sécurité qualifié avant tout effet FFB actif ; éviter un second mécanisme de banc. |
| DEV-14 -> DEV-13 | Intégration voiture consomme le codec commun des cinq kinds et persistance calibration ; éviter une implémentation divergente. |
| DEV-04 -> DEV-17 | Console CYD consomme le parseur/autorisation communs définis par DEV-04 sous contrat DEV-02 ; aucune seconde logique de permission. |

Le graphe approuvé a 49 liens, reste acyclique, mêmes 10 vagues et 8 cartes au front maximal. Les ajouts sont dans dev-tasks.json et ROADMAP.md ; synchroniser les cartes Hermes sans doublon. Aucun nouvel ID, aucun changement de porte humaine.

## Preuves et décisions encore ouvertes

- DEV-01 : versions exactes ESP-IDF/composants/licences et trois builds minimaux, aucune preuve actuelle. Les exemples externes ne sont pas une autorisation de copier du code sous licence incompatible.
- DEV-02 : revoir cohérence des contrats v4 et oracles, interface de stockage commune, autorisation service/lease, ownership, politique ACK/recovery et statut FFB OFF, résoudre OPEN du registre. Les règles matérielles non mesurées restent provisoires ; ne pas inventer HID/PWM.
- DEV-05/06/07/08 : carte clone et VBUS OTG, descripteurs/mappage du DFGT, plage/expiration des effets/arrêt 24 V, preuve maintien.
- DEV-10/11/13/21 : IMU réellement disponible, orientation, cadence, ESC/servo exacts, neutre, perte PWM/5 V et protection indépendante si nécessaire, alimentation et fusible.
- DEV-16/17/21 : révision réelle CYD, driver et broches, rendu, luminosité lisible.
- DEV-08/21 : M8/M9 mécanique V0.7, intégrité, dégagement, température, RF. DEV-22 et DEV-23 restent bloquées jusqu'aux preuves G1/G2 et audit.
- Les fixtures précédentes et nouvelles v4 ne sont pas toutes exécutées en natif : 69 oracles sécurité, 27 cas comportementaux des paramètres, 38 calibration et 18 diagnostic restent à exécuter dans le futur code, ainsi que négatifs wire et tests de transport. Les modèles JS sont des références et peuvent contenir des simplifications ; pas source normative de sécurité.

## Reporting Hermes

À chaque fin de carte ou blocage, produire : ID, assigné réel, état, branche, SHA/PR, parents intégrés, fichiers, commandes et résultats PASS/FAIL/SKIP, preuves, risques et prochaine action. Aucun résultat de test sans trace. Rapport global : cartes prêtes, en cours, en revue, terminées, bloquées (motif et propriétaire), prochain front et portes. Séparer « préparation 11/11 » de « développement 0/24 vérifié dans cette revue ». Le propriétaire décide des manipulations physiques, changement de matériel/périmètre/limites, publication release. Aucun appel actif à des périphériques par agent ou CI.

## Prompt prêt à copier

> Tu es l'orchestrateur du projet boidinaudition-code/RC-Car-FFB-Controller. Ton rôle est de coordonner les agents, pas de réimplémenter seul leurs tâches.
>
> Récupère main, identifie son SHA et lis AGENTS.md, docs/launch-hermes.md, docs/HERMES.md, docs/decisions.md, docs/ROADMAP.md, docs/dev-tasks.json et docs/dispatch-plan.json. Les 24 IDs, critères et depends_on du manifeste sont canoniques. Le plan de dispatch est un complément à joindre au corps de chaque carte.
>
> Découvre les fonctions Kanban et les profils réellement disponibles dans ta version d'Hermes. Inspecte les cartes existantes, synchronise une carte unique par ID sans doublon et préserve l'historique. N'invente ni API ni noms d'agents. Vérifie les dépendances, crée uniquement les liens approuvés et conserve les mappings d'IDs. Les trois liens supplémentaires approuvés sont déjà dans le manifeste : synchronise-les. Aucun autre lien sans accord.
>
> Présente le plan de dispatch et démarre DEV-01 seulement si l'utilisateur a autorisé le lancement. Après ses trois builds et tests natifs vérifiés, DEV-02 doit revoir/geler les contrats, propriétaires des modules et arbitrages avant S1. Puis distribue les cartes prêtes aux profils adaptés ; branches isolées, parents intégrés, PR et revue indépendante critique, aucun merge automatique critique. Réutilise les composants C++ de production dans les tests natifs. Compare aux fixtures historiques et aux oracles sans assimiler références JS à firmware.
>
> Respecte strictement l'architecture autonome ESP32, le périmètre MVP et la matrice de sécurité. Aucun ARM/RUN automatique, aucun changement de plafond ou protocole sans arbitrage, aucun essai physique par agent. DEV-08, DEV-21 et DEV-23 sont des portes humaines ; DEV-22 est une revue indépendante, DEV-24 exige accord de publication. Les informations inconnues restent inconnues. N'invente jamais une preuve ni un test réussi. En cas de blocage, documente la cause, suspends les dépendants et poursuis les tâches indépendantes. Rends compte par ID et SHA avec tests réels, limites et prochaine action.

**Décision propriétaire conservée :** supprimer le deadman de conduite, préserver les règles de conduite et régressions du socle v4 dans la cible v5 ; aucune palette ne conditionne ARM/RUN/FFB. Revoir DEV-02/04/06/08/12/15/17/18/20/21/22. Les leases de banc indépendants restent obligatoires ; pas de remappage vers un bouton maintenu en conduite. Les audits précédents sont historiques ; lire audit v4.

## Validation QCM et préflight avant lancement

Lire impérativement [driving-v4.md](driving-v4.md), [registre](../config/parameters.json), [oracles v4](../tests/fixtures/v4/behavior-v1.json) et LICENSE. Les 15 réponses et sept arbitrages de conduite sont approuvés ; DEV-02 conserve ces règles et les références v4 historiques, puis gèle le v5 strict avec les extensions IMU CYD, sans rouvrir les arbitrages sans cause documentée. Ne pas lancer Hermes tant que propriétaire n'a pas donné instruction explicite ET préflight Node sur SHA choisi PASS. Exécuter node tools/reference/verify_preparation.mjs, node tools/reference/qcm_curves_reference.mjs et node tools/reference/v4_policy_reference.mjs et node tools/reference/wire_v4_reference.mjs ; conserver preuve. Identifier matériel en parallèle. Le mode dégradé et réglages live demeurent verrouillés jusqu'à qualification, aucun ajout physique sans accord. Prompt ci-dessus complété par cette section ; aucune intervention Kanban réalisée.

Correctifs audit : lire [interfaces et couverture](audit-corrections-v4.md). Exécuter également `node tools/reference/audit_consistency.mjs`. CI PR et main au SHA choisi ; revue indépendante DEV-02 avant S1 ; inventaire des oracles non exécutés n'est pas PASS. Aucun agent sans autorisation explicite.

Exécuter aussi `node tools/reference/system_v4_reference.mjs` (sessions/politique abstraites). Les fixtures v4 restent à leurs chemins pour le préflight et les régressions historiques. Après gel et revue DEV-02, le seul protocole radio/UART d’implémentation est v5 strict, sans repli v4.

Complément audit 12/12 : les lectures et preuves du manifeste couvrent RV2–RV7. DEV-21/22 contrôlent les prérequis de roulage, DEV-23 termine les mesures dynamiques et RV7 avec propriétaire, DEV-24 archive. Le préflight reste une préparation, pas un GO matériel. Lire [correctifs du 12/12](audit-corrections-2026-12-12.md).
