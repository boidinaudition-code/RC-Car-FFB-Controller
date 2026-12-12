# Inventaire de publication véhicule — V0.4 / V0.5

Les archives originales remises par le propriétaire ont été récupérées et contrôlées : leurs SHA256 correspondent aux références historiques. Le [manifeste contrôlé](artifacts-manifest.json) indique la présence effective des exports en Git, avec l'empreinte SHA256 de chacun. Les 39 exports manquants ont été ajoutés et comparés par identifiants de blobs Git aux octets originaux ; le manifeste indique complete_publication (46 fichiers hors notices). Ne pas confondre publication et qualification physique. Les notices Git actualisées restent en place, elles ne sont pas remplacées par celles des ZIP.

| Pack | Exports attendus | Scripts | Preuves |
|---|---|---|---|
| V0.4 | 2 STEP assemblages, 11 STEP pièces, 11 STL, 1 PNG | generate.py, measure.py, render.py | measurements.json, validation.json |
| V0.5 | 2 STEP assemblages, 5 STEP pièces, 5 STL, 1 PNG | generate.py, render.py | validation.json |

Le contrôle local indépendant de l'extraction a réimporté les 20 STEP et vérifié les 16 STL monoblocs et fermés, ainsi que les 5 scripts (syntaxe) et 2 PNG. Les rapports et assemblages déjà publiés correspondent aux octets originaux. Voir [rapport d'audit](../../docs/reviews/vehicle-archives-2026-12-12.json).

## Import exact des fichiers d'origine
Si une restauration est nécessaire, depuis la racine du dépôt, avec Python 3.10+ et les deux archives originales disponibles localement :

```bash
python tools/reference/import_vehicle_archives.py /chemin/vers/RC_Rustler_Integration_V04.zip /chemin/vers/RC_Rustler_Integration_V05_Commande.zip --apply
git add hardware/vehicle/v0.4 hardware/vehicle/v0.5 hardware/vehicle/artifacts-manifest.json
node tools/reference/audit_consistency.mjs
```

Sans --apply le script contrôle uniquement les archives et affiche le nombre d'exports manquants localement. Il ne régénère rien, ne remplace pas les notices et refuse toute divergence d'octets. Il conserve le dossier pieces/ exigé par les scripts originaux. Une fois les fichiers ajoutés à Git, le préflight vérifie présence et SHA256 et le statut du manifeste doit être complete_publication. Une publication partielle reste autorisée pour la préparation logicielle, pas pour un transfert de fabrication complet. Les pièces alternatives historiques V0.4 restent non normatives et ne remplacent pas V0.5.

## Reproductibilité et limites
L'environnement de contrôle est décrit dans [requirements-audit.txt](requirements-audit.txt), sans prétendre qu'il est celui de la création originale. Les sources tierces nécessaires à une régénération exhaustive ne figurent pas dans ces archives ; conserver les références, empreintes et attributions indiquées dans les notices. Aucune redistribution de fichiers source tiers n'est effectuée par l'import. Les attributions et restrictions des modèles d'origine continuent de s'appliquer ; pas de nouvelle assertion de licence tierce. Aucun essai physique, FEA ou tranchage n'est validé par ces contrôles.
