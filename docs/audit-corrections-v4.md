# Correctifs audit v4 — 11/12/2026

Base audit : d93afd2bcc261a04557711b2eb96b88333a1aba5. Pas de changement des décisions propriétaire, des 24 cartes, des 49 dépendances, de la CAO V0.7 ni des portes humaines. Aucun dispatch.

## Contrats de responsabilité à geler DEV-02

| Module | Propriétaire | Interface / responsabilité |
|---|---|---|
| Sécurité | DEV-04 | Décision ARM/RUN/FFB et mode ; priorités atomiques ; santé, active/latched/blocking masks ; ne jamais écrire NVS directement |
| Settings | DEV-14 | Validation de grille, valeurs par profil, commit A/B, état busy/dirty, résultat relu, marqueur et préférence ; jamais autoriser actionneur |
| Modèle FFB | DEV-09 | Blend 500 ms, rampes/clamps avant quantification, zéro prioritaire ; reçoit autorisation volatile et états de transition |
| Menu | DEV-15 | Geste PS/START et propositions d'édition ; demande à la sécurité, pas de décision concurrente |
| Station | DEV-18 | Composition, courbes pures i64 (axes pré-courbe pour sécurité/FFB), adaptateur indicateur, coordination asynchrone commit/arrêts ; aucune deuxième machine sécurité |
| CYD | DEV-16/17 | Rendu des valeurs confirmées, aucune demande ARM ou réglage depuis CYD |
| QA | DEV-20/22 | Vérification indépendante et traçabilité PASS/FAIL/SKIP de chaque oracle, tests natifs et HIL séparés |
| Banc | DEV-21 | Qualification physique avec propriétaire ; pas d'activation avant preuves |

Le changement de profil ne change pas les paramètres globaux. Le gain est celui du profil actif. PS : chaque rupture de neutralité, de santé, de confirmation distante ou de disponibilité de l'indicateur annule le geste ; relâchement puis nouveau front. Les événements simultanés sont traités atomiquement, STOP/fautes puis SELECT puis Carré avant toute édition/ARM. Aucune reprise implicite après un commit.

Persistance : distinguer demande, écriture, relecture vérifiée, réussite/échec et coupure. Avant ARM avec FFB, marqueur durable relu ; après sortie normale confirmée et préférence committée, clôture vérifiée ; après défaut, acquittement explicite désarmé et commit vérifié avant nouveau FFB. Une écriture ambiguë maintient le verrou. Les tests de référence restent abstraits : un booléen verified ne prouve pas l'atomicité physique NVS.

## Indicateur indépendant station — non qualifié

Candidat à étudier, pas une commande d'achat : indicateur visible du poste, indépendant électriquement et logiquement du CYD ; distinguer non prêt/armable/armé confirmé/défaut et état distant inconnu. GPIO à déterminer sur la carte reçue, après vérification strapping, USB, UART, mémoire. Prévoir retour de santé indépendant (par exemple courant surveillé et contrôle de visibilité) ; une écriture GPIO seule ne prouve pas l'indication. Étudier alimentation, défaut ouvert/court-circuit, perte du feedback, soleil, montage hors débattement des mains, puis soumettre composant et implantation au propriétaire. Ne pas modifier CAO ni BOM d'achat définitive avant accord. Sans preuve : mode dégradé interdit.

## Couverture et portes

Préflight sur PR et main ; résultat lié au SHA dans GitHub Actions. Les 41 vecteurs de base restent inchangés, tests négatifs supplémentaires dérivés avec CRC/COBS valides. Les oracles de paramètres sont séparés en 89 numériques et 27 comportementaux abstraits. Les 69 oracles de sécurité de base et 24 oracles natifs/HIL v4 restent à exécuter contre composants de production (DEV-04/20/21). La référence système historique v3 n'est pas une simulation intégrée v4. Ne pas déclarer ces essais PASS sur la seule base de l'inventaire. Les anciens fixtures et maquettes sont conservés à leur chemin pour reproductibilité ; les distinguer explicitement des contrats actifs.

La CI doit être verte au SHA retenu, et la revue indépendante DEV-02 doit être achevée avant S1. Aucun résultat matériel revendiqué.

## Références supplémentaires

La [passation DEV-02](reviews/DEV-02-interfaces-s0.md) distingue les oracles v4 historiques du contrat de production v5 et précise les frontières entre codec, stockage, sécurité, console et adaptateurs. La [matrice IMUC par niveau](reviews/DEV-02-matrice-imuc.md) suit séparément les nouvelles preuves ; une référence hors produit ou une lecture documentaire ne vaut pas PASS natif, intégration ou HIL.

`tools/reference/system_v4_reference.mjs` éprouve conjointement la politique v4 et un modèle abstrait de séquence/ACK/échéance radio, y compris priorité de l'expiration, tuple ancien, ACK répété, STOP sans ACK et retour CYD. Il ne couvre pas le transport complet, l'entropie, les callbacks ou le handshake réel. Le scénario de clôture du marqueur sépare commit de préférence et effacement relu ; une coupure intermédiaire laisse le verrou.
