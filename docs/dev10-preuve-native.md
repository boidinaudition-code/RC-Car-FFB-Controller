# DEV-10 — contrat local figé avant implémentation (#556, décision PM)

Seul le propriétaire exclusif de la vraie Pipeline observe et vérifie par valeur, dans son tour sérialisé. Sans tour disponible, ne pas accéder à l'objet : résultat indisponible, jamais un dernier positif. Pas de TTL, allocation, horloge, verrou, attente, rappel ou I/O d'observation.

Un succès versionné décrit exactement le kind IMU et le schéma v1 (type ImuCalibrationV1), la révision fournie, zéro compris, les 32 octets, les neuf signes, les triplets entiers µm/s² et µrad/s et le contexte accepté à l'installation. Le même payload fournit les coefficients. Tout essai retire d'abord la preuve, même refus ou succès numérique historique sans enveloppe. Ni candidat, ni statut, ni readback ne sont des installations.

Chaque succès qualifiable reçoit un numéro unique dans la vie du processus, tous propriétaires confondus. Pas de copie/déplacement de Pipeline. Numéro non persistant, jamais exporté ni accepté d'un autre processus/boot ; destruction et reconstruction ne remettent pas le compteur à zéro. Saturation définitive sans wrap, ou attribution indisponible : installation numérique inchangée, pas de preuve. Un check n'atteste que ce point sérialisé, jamais la durée suivante.

Le propriétaire retire explicitement le témoin dès perte de continuité matérielle, de repère ou de contexte, avant toute nouvelle observation. Retour à l'ancien contexte sans installation : aucun positif. Silence, configure de flux, invalidation de mesure, récupération du plat et warmup ne remplacent ni ne retirent à eux seuls les coefficients ou le témoin. Aucune actualité physique attestée. API compilée uniquement dans les tests natifs IMU ; aucune publication, origine store, transaction, sécurité, cible ou actionneur.
