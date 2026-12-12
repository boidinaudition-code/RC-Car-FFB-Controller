# Intégration mécanique véhicule — Rustler 4X4 6723

**Référence courante au 12 décembre 2026 : vidéo V0.6 GM3 sur platine V0.4 + commande V0.5, prototypes numériques.** Ne pas confondre avec la V0.7 du volant DFGT. Aucune cohabitation des platines, aucun firmware, ni essai mécanique, thermique ou RF sur véhicule n'est validé par cette publication.

| Révision | Rôle | Preuves |
|---|---|---|
| V0.3 | Supports universels historiques, pont commun abandonné pour l'implantation avant | Archive locale, non normative |
| [V0.4 vidéo](v0.4/README.md) | Platine quatre points, Moonlight 20 ou 25 mm, caméra H40 ou H55, supports TPU | [Mesures STL](v0.4/measurements.json), [126 contrôles numériques](v0.4/validation.json) |
| [V0.6 vidéo GM3](v0.6/README.md) | Adaptateur antivibratoire sur pad V0.4, remplace H40/H55 comme cible | Générateur paramétrique; exports remis hors Git, 34 contrôles locaux, montage non validé |
| [V0.5 commande](v0.5/README.md) | Socle IMU/buck et plateau supérieur ESP32 démontable | [148 contrôles numériques](v0.5/validation.json) |

## Interface et implantation retenues

- Éclatés Traxxas REV 190606-R11 fournis : Rustler 4X4, châssis 6723, boîtier RX 6724/3628, ESC 3018R, servo 2056, moteur 3785. Ces références décrivent l'éclaté brushed; vérifier les composants réellement installés. Ne pas substituer le châssis long 6723R.
- Vidéo V0.4 : empreinte de référence 68,96 × 60 mm, plaque 3 mm et bossages inférieurs 3 mm. Dans le repère local X transverse, Y arrière, Z haut : (-16,5;4), (16,5;4), (-22,35;43,5), (22,35;43,5), soit entraxes transversaux 33,00 / 44,70 mm et espacement longitudinal 39,50 mm. Trous nouveaux Ø3,35. Caméra H40/H55 : axe Z48/Z63 depuis le plan inférieur de platine, pas depuis le sol. VTX 34,5 × 34,5 × 15,3 mm sur bossages 5 mm. Choisir un seul entraxe et une seule hauteur après contrôle.
- Commande V0.5 : interface du boîtier **déporté** (0;±22), entraxe 44,00 mm, oreilles Z7..11, trous source Ø3,2 et nouveaux Ø3,4. Les deux trous Ø2,6 de l'OBJ à (-33,33;7,225) et (+33,33;-7,225), distance 68,208 mm, ne sont pas utilisés; leur fonction n'est pas confirmée. L'ancien entraxe estimé 71 mm est abandonné. L'entraxe d'origine du 6724 demeure inconnu. Aucun repère commun avec V0.4.
- Commande : encombrement nominal 86 × 51,8 × 42 mm hors câbles/vis/sangles, soit 35 mm au-dessus du plan d'appui M3. Socle 57,4 × 51,8 × 19,5; plateau 86 × 45 × 8,5. IMU Adafruit 4438, entraxe 20,32, vis M2; MP1584EN retenu par collier sur appuis isolants; ESP32-S3 clone sur butées pour longueur 63–76 mm, enveloppe max 76 × 33 × 14 mm. Le gyro est rigidement fixé au socle et ses axes doivent être identifiés et calibrés dans le véhicule (X avant, Y gauche, Z haut). Le bras de levier n'est pas supposé nul.
- Les modules vidéo et commande ne sont pas démontrés compatibles simultanément. Tester les deux gabarits en même temps, sans traction, vérifier direction/transmission, carrosserie, batterie et câbles. Ne pas percer le châssis ni partager une fixation structurelle sans contrôle.

## Alimentation et fabrication

Conserver le câblage normatif [profil matériel](../BOARD_PROFILE.md) et [schémas](../../docs/wiring.md). Vidéo existante indépendante, Moonlight annoncé 7,4–25,2 V : NiMH 7,2 V nominal insuffisant pour garantir le fonctionnement direct; qualifier le rail vidéo séparément, ne jamais le raccorder au buck logique 5 V. Aucun changement de rail vidéo imposé. Fusible logique 1 A initial près de la dérivation, BEC servo séparé, condensateurs et distribution protégés et retenus mécaniquement. Pas de cavité dédiée au 470 µF, à la distribution, ni au stop NC/LED : leur intégration physique et accessibilité restent à qualifier.

PETG non chargé pour commande, ASA pour vidéo sous réserve de qualification thermique, TPU pour patins antennes. Gabarits et coupons avant pièces finales; 0,2 mm, 5 parois, remplissage 40–50 % indicatif. Aucune simulation de résistance ni tranchage validé. Voir [BOM mécanique](BOM.csv), [portes de validation](ROADMAP.md).

## Provenance et archives

Les références tierces sont attribuées dans les notices V0.4/V0.5. Les maillages originaux, photos tierces et éclatés constructeur ne sont pas republiés. Les rapports JSON sont les preuves numériques des packs, non des essais physiques. Les noms de fichiers dans les notices décrivent les packs locaux; vérifier l'inventaire pour leur présence effective dans Git.

Archives complètes remises au propriétaire dans la conversation :
- RC_Rustler_Integration_V04.zip — SHA256 c1d7a0baca7ffbb53b745cfd820f9c10fd85b63e60e0ee30940721bc6822f944
- RC_Rustler_Integration_V05_Commande.zip — SHA256 1410f7841a6f4a3f636135ed0e7e4536ea7beb15805c99e572cd984d35ef9f19

Les packs contiennent les STEP, STL, scripts Python et rendus. Les références sources externes sont nécessaires pour reproduire les mesures V0.4 et le contrôle OBJ V0.5. Ne pas marquer les exports absents comme présents. Voir [inventaire](ARTIFACTS.md).

## Contrôle des archives récupérées
Les deux archives ont été récupérées avec leurs SHA256 d'origine ; [rapport de contrôle](../../docs/reviews/vehicle-archives-2026-12-12.json) et [manifeste](artifacts-manifest.json). Les 20 STEP et 16 STL ont été inspectés numériquement. Le manifeste est l'autorité pour la disponibilité effective dans Git. Les modèles source tiers nécessaires aux mesures et à la régénération ne sont pas inclus ; la CAO demeure un prototype.

### Publication des exports originaux
Les STEP individuels et STL se trouvent dans `pieces/`, les scripts et assemblages à la racine de la révision. Les fichiers d'origine ont été publiés sans modification ; les notices de Git restent actualisées. Les anciennes alternatives de V0.4 ne sont pas le montage V0.5 courant. Le manifeste et les contrôles d'intégrité ne remplacent pas les essais physiques.

## Évolution V0.6 — GM3
Le support caméra H40/H55 devient historique. Conserver la platine VTX V0.4 et ses ancrages, remplacer uniquement les oreilles par l'adaptateur et la platine flottante V0.6. Voir [notice GM3](v0.6/README.md) pour entraxe constructeur 41 × 8,5 mm, amortisseurs, version réelle à identifier, alimentation et gates. L'IMU FFB reste sur socle rigide V0.5. Le manifeste historique V0.4/V0.5 reste inchangé; aucune publication binaire V0.6 revendiquée.
