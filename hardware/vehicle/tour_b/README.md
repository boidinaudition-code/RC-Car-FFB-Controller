# Tour B du Rustler 4×4

> **Ancienne version.** Pour le pont encastré entre les longerons, utiliser le [guide B2 Mini](../b2_mini/README.md). Seul le socle 07 est commun. La numérotation des autres pièces et la visserie de cette page s’appliquent à la tour B.

[Kit STEP et STL](Rustler-Tour-B-M2.zip) · [Guide illustré de 5 pages](Rustler-Guide-B.pdf) · [Socle 07 en STL](../socle/pieces/07_Socle_M2.stl) · [Socle 07 en STEP](../socle/pieces/07_Socle_M2.step) · [Modèle paramétrique](modele.py)

**Pour corriger le premier tirage de la tour B, remplacer le socle par la pièce 07.** Les quatre anciens avant-trous de 2,5 mm étaient trop petits pour les inserts retenus. Les pièces 01 à 06 restent compatibles. Commencer par l’éprouvette 00 avant de poser les inserts au fer.

![Socle, tour assemblée, vue éclatée et détail des supports du Moonlight et des antennes](Rustler-Tour-B.png)

## Sens du montage

Les deux oreilles du socle se fixent **de gauche à droite**, avec un entraxe de **44 mm** et des passages de Ø 3,4 mm. Présenter le [gabarit](../socle/pieces/01_gabarit_interface_44.stl) sur le châssis hors tension. La référence est le support de récepteur déporté. La photo du premier étage confirme l’orientation. Les cotes sont celles du modèle.

Les flèches gravées pointent vers le **BEC 5 V à l’avant**. L’**IMU à l’arrière** reste rigide sur le socle. Le plateau du D1 vient au-dessus, puis le Moonlight ventilé et le pont démontable du GM3 V2.

| Direction physique | Repère STEP de la tour | Repère attendu par le D1 pour le LSM6DSOX |
|---|---|---|
| Avant | −Y | +X |
| Gauche dans le sens de marche | +X | +Y |
| Haut | +Z | +Z |

Le D1 utilise les axes du capteur dans leur ordre natif. Contrôler les flèches de la carte et les signes avant d’activer le retour de force. Le zéro au démarrage ne corrige pas une inversion d’axes. Les [mesures du support RX](../socle/measurements.json) gardent leur repère source. Pour passer au STEP de la tour, appliquer une rotation de −90° autour de Z, soit **(x, y) → (y, −x)**.

## Choisir les pièces

L’archive contient les pièces individuelles à plat dans `STL/` et `STEP/`. Pour une pose nominale de Ø 3,2 mm, imprimer **soit** les deux lots de `Impression_groupee/` **soit** les onze pièces du tableau. Les deux lots contiennent déjà le socle, les quatre tubes et les deux supports souples.

| N° | Pièce | Quantité | Cotes et montage en mm |
|---|---|---:|---|
| 07 | Socle BEC et IMU | 1 | 51,8 × 57,4 × 19,5. Quatre plots sur 25,6 × 48. Deux avant-trous IMU Ø 1,7 sur 20,32. |
| 01 | Plateau D1 mini Pro | 1 | Épaisseur 3. Carte en travers sur appuis isolants, USB à droite. Deux liens de 3,6. Vérifier la révision de la carte. |
| 02 | Entretoises | 4 | Longueur 18, Ø extérieur 8, passage Ø 2,6. Axes sur 56 × 36. |
| 03 | Platine Moonlight | 1 | Quatre passages Ø 2,4 sur 20 × 20 pour le VTX. Colonnes intégrées de 35. |
| 05 | Berceaux des deux Avatar V2 | 2 | À l’arrière, entraxe 49. TPU 95A conseillé. Maintenir chaque tige rigide dans le V avec deux colliers de 2,5. Laisser le coaxial fin libre. |
| 06 | Patte SMA ou RP-SMA de l’ESP | 1 | À l’avant gauche, Ø 6,6, portée 2,4, lamage Ø 12,4. Contrôler la longueur filetée et le parcours du câble. |
| 04 | Pont GM3 V2 | 1 | Patins de 3, quatre passages Ø 2,4 sur 41 × 8,5. Conserver les amortisseurs d’origine. |

### Inserts et visserie

- Utiliser des **inserts M2 de Ø extérieur 3,5 × 4 mm**. Les logements nominaux ont un diamètre de **3,2 mm** et une profondeur de **5,2 mm**. Tester le trou central de l’éprouvette 00 dans les conditions d’impression finales. Depuis le coin coupé, les cinq diamètres vont de 3,0 à 3,4 par pas de 0,1. Vérifier la tenue après refroidissement.
- Pour un autre diamètre, choisir les pièces individuelles des dossiers `Variantes_03/` et `Variantes_07/`. Le suffixe `D3p1` désigne Ø 3,1 mm. Les ouvertures de 03 côté plateau d’impression peuvent différer de celles du dessus.
- Poser **18 inserts à fleur** avant l’électronique. Le socle 07 en reçoit quatre par le haut, dans les têtes renforcées à Ø 6,6. La platine 03 en reçoit quatorze, soit un à chaque extrémité des quatre colonnes et deux par support d’antenne. Laisser libres les trous de passage et les deux petits avant-trous de l’IMU.

| Liaison | Vis sous tête | Prise nominale |
|---|---|---|
| 01 sur les quatre plots de 07 | 4 × M2 × 6 par le dessus | 3 mm |
| 01 et les quatre tubes 02 vers 03 | 4 × M2 × 25 par dessous | 4 mm |
| 04 sur les colonnes de 03 | 4 × M2 × 8 avec rondelles de 0,5 | 4 mm |
| Deux supports 05 et patte 06 sur 03 | 6 × M2 × 8 avec rondelles de 0,5 | 4 mm |

Ajouter quatre vis par appareil pour le Moonlight et le GM3. Mesurer la prise admissible dans chaque appareil. Il y a **6,5 mm de plastique à traverser** dans les deux cas, avant rondelles et amortisseurs. Une M2 × 8 sans rondelle dépasse de 1,5 mm. Vérifier la longueur avant serrage.

### Ordre d’assemblage

1. Débrancher la 2S et la 3S. Imprimer le socle plots en haut, avec appui amovible sous les oreilles si nécessaire. Dégager les passages des colliers et essayer les quatre fixations de 01 à blanc.
2. Installer le BEC et l’IMU sur 07. Fixer le D1 sur 01. Monter séparément le VTX sur 03 et le GM3 sur 04 par dessous.
3. Hors du châssis, réunir 01, les tubes 02 et 03 avec les M2 × 25. Avec des têtes de vis VTX de 2 mm, il reste 11,5 mm depuis les appuis du D1 jusqu’aux têtes. Contrôler les composants et les soudures.
4. Traverser les quatre encoches de 03 avec un tournevis fin pour visser 01 sur 07. Installer les supports 05 et 06 **avant de fermer le pont 04**. Laisser une boucle libre au coaxial de la nacelle. Le pont peut ensuite être déposé seul.

## Alimentation et refroidissement

La [LiPo 2S du schéma de commande](../../../docs/brochage.pdf) alimente le XL-5 et le MP1584EN. Le servo utilise le BEC 6 V du XL-5. Le D1 utilise le 5 V externe et l’IMU le 3,3 V du D1.

La **LiPo 3S dédiée à la vidéo** alimente le [Moonlight](https://en.caddxfpv.com.cn/support/hd-moonlight-kit.html) et le [GM3 V2-20](https://www.caddxfpv.com.cn/upload/20261104/e7a40e8bf0bf5e.pdf) en parallèle. Le schéma de commande couvre uniquement la 2S. Garder les positifs séparés. Vérifier la tension requise par le ventilateur avant de le raccorder. Le D1 ne surveille pas la 3S et le STOP ne coupe aucune batterie. Les deux [antennes Avatar V2](https://www.caddxfpv.com/products/walksnail-vtx-v2-antenna) doivent être raccordées avant la mise sous tension du VTX. Prévoir une fixation basse de la 3S adaptée à ses dimensions, hors de la tour.

| Encombrement | Valeur nominale |
|---|---|
| Trois plateaux | 66 × 58 mm chacun |
| Socle et tour imprimés, supports compris | 85,6 × 71 × 85,5 mm hors équipements |
| VTX et ventilateur | Moonlight 34,5 × 34,5 × 15,3 mm avec ventilateur **25 × 25 × 9 mm centré** |
| Jeu sous le pont | 35 − 3 − 15,3 − 9 = **7,7 mm**. L’ouverture de 29,6 × 34 mm dégage la projection du ventilateur. |
| Hauteur statique depuis les appuis du châssis | 85,5 + 61,5 − 7 = **140 mm** avec l’enveloppe retenue pour le GM3 V2-20 |

Ne pas découper la coque sur la seule cote statique. Valider les courses du GM3, les fils, la bride d’accu, le braquage, les suspensions comprimées, la température à l’arrêt et la portée radio avec la vidéo allumée. Le ventilateur est supposé déjà fixé au VTX. Les vis saillantes, câbles et mouvements peuvent réduire les jeux. [Essais à consigner](../../../docs/validation.md).

## Contrôles et régénération

Dans `Assemblages/`, ouvrir `Tour_B.step` pour les onze pièces, `Tour_B_eclatee.step` pour l’ordre des étages ou `Tour_B_implantation.step` pour les volumes indicatifs et la visserie. Le dossier `Controles/` contient les résultats géométriques de l’export nominal. Aucun essai de roulage, de portée, de tenue aux chocs ou de refroidissement ne découle de ces contrôles.

Depuis la racine du dépôt, avec Python 3.12 et [les dépendances CAO](../../requirements.txt), générer les solides et les deux assemblages imprimables dans un dossier de travail. Utiliser le point décimal en ligne de commande.

```sh
python hardware/vehicle/tour_b/modele.py --alesage 3.2 --profondeur 5.2 --sortie build/tour_b
python hardware/vehicle/tour_b/verifier.py
```

Le générateur recrée une configuration à la fois. Le ZIP contient aussi les autres diamètres, les lots, la notice et l’implantation avec équipements. Pour publier une nouvelle révision, mettre à jour ensemble les exports, les copies du socle, le générateur et la notice. Les tests comparent les fichiers communs du dépôt et du ZIP.
