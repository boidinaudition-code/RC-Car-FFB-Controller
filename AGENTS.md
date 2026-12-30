# Contribuer au Rustler

Lis le [guide du montage](README.md) et les [contrats techniques](docs/technique.md). La référence est le kit autonome du dépôt sur `main`. Les firmwares, la documentation et les tests évoluent ensemble.

- La station S3 gère le G29, le retour de force, les profils et le pilotage. Le D1 mini Pro gère les PWM, le STOP local et le LSM6DSOX. Le CYD confirme le rendu et affiche les données. Les paramètres de la liaison UART ne définissent pas les limites de conduite.
- Vérifie les deux consommateurs avant de modifier un contrat radio ou série. Les fichiers communs sont contrôlés par [les tests de cohérence](tests/test_coherence.py). Respecte les secteurs réservés de l’appairage et les contrôles d’intégrité.
- Garde le fichier d’appairage, les dumps de flash, les chemins locaux, les ports et les captures privées hors Git. Les quatre images de distribution sont les seuls binaires de firmware suivis. N’enregistre jamais de données personnelles dans ces images.
- Exécute `sh tests/verify.sh`, compile les cibles concernées et consigne les résultats. Lors du renouvellement des images, synchronise les empreintes, le lanceur et ses tests. N’écrase pas une paire existante.
- Distingue les mesures sur le véhicule, les tests simulés et les hypothèses. Aucun flash, mouvement de véhicule ou essai de couple ne doit démarrer depuis la CI.
- Respecte les essais déjà réalisés et les travaux mécaniques propres au projet. N’ajoute pas de branche de maintenance permanente ou de seconde variante du kit.
