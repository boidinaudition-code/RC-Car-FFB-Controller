# Rustler 4×4 · Stack B2 Mini

[Kit STEP et STL](Rustler-B2-Mini-STEP-STL.zip) · [Notice illustrée, 5 pages](Rustler-B2-Mini.pdf) · [Instructions hors ligne](LIRE-MOI.txt) · [Câblage de la voiture](../../../README.md#branchement) · [Contrôles](../../../docs/validation.md#b2-mini)

Le pont amovible place la **GM3 V2-20** entre les bras du renfort Traxxas 6719. L’axe vidéo recule de **20 mm** par rapport au centre des quatre inserts du socle. Le VTX CADDX Moonlight, son ventilateur et les trois antennes restent sous la carrosserie dans la maquette.

**Premier essai à Z41 avec deux cales de 5 mm**, ou plus haut si les mesures l’imposent. Le passage réel sous les coins de la GM3 détermine si tu peux descendre à Z36. Le renfort et le pare-brise ont été reconstitués à partir des vues éclatées et des photos. Les cotes ci-dessous sont en millimètres.

| Pont retiré du berceau | Nacelle entre les longerons |
|:---:|:---:|
| ![Le pont orange clair, le ventilateur et les deux guides du berceau](eclate.jpg) | ![Passage sous le pare-brise translucide et entre les bras du renfort vert](longerons.jpg) |

[Mesures](#mesures-avant-impression) · [Cales](#choix-des-cales) · [Pièces](#pièces-à-imprimer) · [Visserie](#inserts-et-visserie) · [Ouverture](#ouverture-du-pare-brise) · [Montage](#ordre-de-montage) · [Dépose](#dépose-du-pont-et-de-la-carrosserie)

## Sens du montage

Réutilise le **socle 07** de la [tour B](../tour_b/README.md) si les quatre inserts sont sains. Les anciennes entretoises, le pont et les supports d’antenne sont remplacés. Les numéros ci-dessous désignent les pièces de la B2 Mini.

- Les deux vis d’origine du châssis sont sur une ligne **gauche-droite**, entraxe 44, passages Ø 3,4. Vérifie le [gabarit de fixation](../socle/pieces/01_gabarit_interface_44.stl) en cas de doute.
- Place le **BEC 5 V à l’avant** et l’**IMU à l’arrière**. Les flèches du socle pointent vers l’avant. L’IMU reste fixée rigidement, entraxe 20,32. Le D1 mini Pro se place en travers à l’avant de 01.
- Dans les STEP d’assemblage, l’origine est au centre du rectangle de 25,6 × 48 des quatre plots du socle. Z0 correspond à leur face supérieure. Les inserts sont en X = ±12,8 et Y = ±24. Droite et gauche se lisent dans le sens de marche.

| Direction | Assemblage STEP | Axes de l’IMU attendus par le D1 |
|---|---|---|
| Avant | −Y | +X |
| Gauche | +X | +Y |
| Haut | +Z | +Z |

## Mesures avant impression

Débranche la 2S et la 3S. Imprime d’abord ces trois outils à 100 %, enlève les bordures et contrôle les dimensions au pied à coulisse.

| Outil | Utilisation |
|---|---|
| Éprouvette · [STL](Reglage/STL/00_Eprouvette.stl) · [STEP](Reglage/STEP/00_Eprouvette.step) | Du méplat au bout arrondi, les cinq trous vont de Ø 3,0 à 3,4 par pas de 0,1. Essaie d’abord le trou central avec ton insert et le matériau retenu. Vérifie la tenue à froid. |
| Jauge · [STL](Reglage/STL/00_Jauge_47_48.stl) · [STEP](Reglage/STEP/00_Jauge_47_48.step) | Coque déposée, passe le côté à un trou (47), puis à deux trous (48) entre les faces droites sur toute la longueur du GM3. Avec 48 de passage et un gabarit centré de 47, il reste 0,5 de chaque côté. Si 47 coince, arrête et revois le centrage et le passage. |
| Peigne · [STL](Reglage/STL/00_Peigne_1a5.stl) · [STEP](Reglage/STEP/00_Peigne_1a5.step) | Sur un plan, glisse les lames sous chaque coin avant de la GM3, au droit des plots, sans soulever les pieds ni comprimer les silentblocs. Le nombre de trous indique l’épaisseur de 1 à 5. Retiens le plus petit dégagement **d** entre les deux côtés. |

Les deux plots avant du 6719 rétrécissent le passage localement. **Mesure P**, la hauteur du plus haut de ces deux plots au-dessus de Z0, coque verrouillée. Si la platine masque les inserts, reporte leur hauteur sur un repère fixe du châssis avant de fermer la coque. Compare les deux niveaux depuis ce même repère. Le modèle prend P = 40,45.

## Choix des cales

**Z** est la hauteur du plan d’appui des pieds, au-dessus de Z0. Le pont seul donne Z36. Une cale sous chaque pied relève les deux appuis de la même valeur. Les deux épaisseurs ne s’additionnent pas.

Pour garder 0,55 de marge verticale sur les plots, calcule **h minimum = max(0, P + 0,55 − d − 36)**. Arrondis vers le haut à la première épaisseur disponible. Si d est inconnu, compte 0. Si la valeur dépasse 10, reprends les mesures et l’implantation avant de monter. Cette formule couvre seulement les deux plots avant.

| d pour P = 40,45 | Épaisseur par pied | Hauteur | Fichier à imprimer deux fois |
|---|---:|---:|---|
| Inconnu ou 0 | 5 | Z41 | [5 mm](Reglage/STL/04_Cale_05mm_x2.stl) |
| 1 | 4 | Z40 | [4 mm](Reglage/STL/04_Cale_04mm_x2.stl) |
| 2 | 3 | Z39 | [3 mm](Reglage/STL/04_Cale_03mm_x2.stl) |
| 3 | 2 | Z38 | [2 mm](Reglage/STL/04_Cale_02mm_x2.stl) |
| 4 | 1 | Z37 | [1 mm](Reglage/STL/04_Cale_01mm_x2.stl) |
| 5 ou plus | 0 | Z36 | Aucune cale |
| Besoin de plus de jeu | 7 ou 10 | Z43 ou Z46 | [7 mm](Reglage/STL/04_Cale_07mm_x2.stl) ou [10 mm](Reglage/STL/04_Cale_10mm_x2.stl) |

**Exemple.** Pour P = 41 et d = 3, le calcul donne 2,55. Choisis deux cales de 3 et adapte les quatre vis de la GM3. Descends progressivement après l’essai initial. Si une pièce mobile, un câble ou un silentbloc touche, remonte d’un cran et contrôle à nouveau.

| Maquette de contrôle à l’échelle 1 | Enveloppe au repos | Sommet au-dessus de la pente prolongée du pare-brise | Ventilateur → dessous du GM3 |
|---|---|---:|---:|
| [Z41 avec deux cales de 5](Assemblages/Rustler-B2-Z41.step) | Volume plein de 47 × 46 × 61,5 | ≈ 54,1 | 10,7 |
| [Z36 sans cale](Assemblages/Rustler-B2-Z36.step) | Coins avant dégagés sur les 5 premiers millimètres | ≈ 49,1 | 5,7 |

À Z36, un bloc plein de 47 × 46 × 61,5 **traverse les plots du renfort**. La maquette suppose un corps central de largeur 34 et deux pieds de 7 × 15,4 centrés en X = ±20 et Y = 20 sous Z41. Vérifie ce volume sur la nacelle réelle ainsi que le moteur central, les silentblocs et les bras en mouvement. Les hauteurs annoncées concernent le sommet du gabarit au repos. La position de l’objectif dépend de l’orientation de la caméra.

## Pièces à imprimer

Les [STL](STL/) et [STEP](STEP/) individuels sont orientés pour l’impression. Les assemblages complets servent à inspecter la disposition des composants. Toutes les [cales et jauges sont aussi disponibles en STEP](Reglage/STEP/).

| N° | Pièce | Quantité | Fichiers |
|---|---|---:|---|
| 07 | Socle BEC et IMU, si nécessaire | 1 | [STL](STL/07_Socle_M2.stl) · [STEP](STEP/07_Socle_M2.step) |
| 01 | Plateau D1 avec patte SMA à droite | 1 | [STL](STL/01_Plateau_ESP.stl) · [STEP](STEP/01_Plateau_ESP.step) |
| 02 | Berceau Moonlight avec glissières | 1 | [STL](STL/02_Berceau_Moonlight.stl) · [STEP](STEP/02_Berceau_Moonlight.step) |
| 03 | Pont GM3 amovible | 1 | [STL](STL/03_Pont_GM3.stl) · [STEP](STEP/03_Pont_GM3.step) |
| 04 | Cales identiques selon la hauteur | 2 ou 0 | [STL](Reglage/STL/) · [STEP](Reglage/STEP/) |
| 05 D | Clip Avatar droit, TPU conseillé | 1 | [STL](STL/05_Clip_Avatar_D.stl) · [STEP](STEP/05_Clip_Avatar_D.step) |
| 05 G | Clip Avatar gauche, TPU conseillé | 1 | [STL](STL/05_Clip_Avatar_G.stl) · [STEP](STEP/05_Clip_Avatar_G.step) |

Chaque fichier marqué **x2 contient une seule cale**. À Z41, compte huit pièces imprimées avec le socle, hors outillage. Le pont 03 est déjà retourné pour imprimer les crochets vers le haut. Au montage ils pointent vers le bas et l’avant.

Pour les pièces rigides, choisis un matériau adapté à la température du VTX et aux efforts. Vérifie les surplombs des retours et des bras dans le trancheur. Dégage les passages de liens, les trous et les glissières. Essaie 02 et 03 à vide avant de poser l’électronique. Chaque crochet de 3 doit coulisser dans une rainure de 3,8 sans forcer.

## Inserts et visserie

**Dix inserts M2 de Ø extérieur 3,5 × 4**, dont six neufs si les quatre de 07 sont en place. Les logements font Ø 3,2 sur 5,2 de profondeur. Si l’essai sur l’éprouvette échoue, ajuste le perçage ou l’impression avant de continuer. Pose les inserts au fer par le haut, à fleur et d’équerre, hors électronique. Laisse refroidir avant vissage.

| Pièce | Inserts | Position |
|---|---:|---|
| 07 | 4 | Têtes des quatre plots |
| 01 | 4 | Appuis du berceau, rectangle de 44 × 32 |
| 02 | 2 | Extrémités arrière des glissières, entraxe 32,6. Il reste 0,8 de fond sous les logements. Évite de surchauffer ou d’enfoncer l’insert. |

Les passages courants des vis M2 font Ø 2,4. Prépare les dix vis de structure ci-dessous et les huit vis des équipements. Conserve les fixations d’origine du châssis. Vérifie la prise de filet et l’absence de butée au fond avant serrage.

| Liaison | Vis | Particularité |
|---|---|---|
| 01 sur 07 | 4 × M2 × 6 | Tête fraisée à 90° affleurante, longueur totale tête comprise |
| 02 sur 01 à l’avant | 2 × M2 × 8 | Par le dessus |
| 02 sur 01 à l’arrière | 2 × M2 × 10 | Inclure la semelle de 3 des clips 05, vérifier la compression du TPU |
| 03 sur 02 à l’arrière | 2 × M2 × 8 | Accessibles par le dessus, les deux crochets retiennent l’avant |
| VTX sur 02 | 4 × M2, entraxes 20 × 20 | Longueur sous tête = 3 + engagement admissible mesuré dans le VTX |
| GM3 sur 03 | 4 × M2, entraxes 41 × 8,5 | Longueur sous tête = 1,9 + h + engagement admissible mesuré dans le GM3 |

Le pont reçoit des têtes Ø 3,8 × 2 dans des lamages Ø 4,2 × 2,1. Contrôle qu’elles restent en retrait. **Quand tu réduis les cales, raccourcis les quatre vis de la nacelle d’autant** à engagement identique. Ne compense pas une vis trop longue en écrasant les silentblocs.

## Ouverture du pare-brise

La [planche 2](Rustler-B2-Mini.pdf) donne une **projection horizontale**. La longueur sur le pare-brise incliné est différente. Ne découpe pas en suivant une impression du dessin.

1. Coque verrouillée, relève l’axe du véhicule, la position du pont et le contour de l’ouverture existante. Repère les rondelles, les pattes et les bras du 6719. Vérifie aussi le passage du pont décalé de 4 vers l’arrière.
2. La photo suggère une ouverture de 52 × 36. Le modèle vise au maximum **52 × 62,5**, soit environ 21 de plus vers le toit et jusqu’à 5,5 vers l’avant au centre. Contrôle ces écarts sur la coque réelle.
3. Dans le repère du socle, le bord avant est à Y = −2,5 entre X = ±17,5. Les pans rejoignent X = ±26 à Y = +1. Le bord arrière est à Y = +60. Les angles ont un rayon de 2,4 en plan.
4. Dépose la carrosserie et dégage le renfort de la zone de coupe. Agrandis le polycarbonate par petites passes, ébavure et remonte pour contrôler. **Garde intacts le 6719, ses appuis et les fixations.** Si le passage reste insuffisant, relève la nacelle et vérifie de nouveau le montage.

## Ordre de montage

1. **Socle et plateau.** Batteries retirées, monte 07, immobilise le BEC et l’IMU puis fixe 01 avec les quatre vis fraisées. Attache le D1 avec des liens dans les fentes. Vérifie l’isolation des soudures, l’accès USB et le sens des axes.
2. **Antenne ESP.** Passe le SMA ou RP-SMA dans le trou Ø 6,6 de la patte droite de 2,4. Bloque l’écrou sans vriller le coaxial. Couche le fouet vers l’arrière sous le flanc droit. La maquette réserve 110 depuis l’écrou et suppose Ø 10. Vérifie la place avec le servo et les deux batteries.
3. **VTX et ventilateur.** Glisse le Moonlight dans 02 par l’arrière, ventilateur centré de 25 × 25 × 9 vers le haut. Visse le VTX par dessous **avant** de réunir 02 et 01. Les têtes doivent entrer dans les dégagements de 01. Garde libre la fenêtre de 27 × 26 du pont.
4. **Berceau et antennes vidéo.** Visse 02 sur 01 en prenant chaque clip 05 sous sa vis arrière. Oriente les deux Avatar d’origine en V vers l’arrière, sous la coque. Engage latéralement la tige rigide dans chaque gorge Ø 4,3 à ouverture de 3,65, après contrôle du diamètre supposé de 4. Vérifie que les clips ne pivotent pas. Ne tire pas sur les IPEX et garde les coaxiaux hors des pales et des glissières.
5. **Nacelle.** À part, fixe la GM3 par dessous sur 03, avec les deux cales choisies et les silentblocs d’origine. Vérifie la longueur des vis. Présente le pont à blanc, vérifie le passage puis dépose-le avant de fermer la carrosserie.
6. **Pont.** Une fois la coque verrouillée, laisse du mou au câble caméra et aux fils du GM3. Présente 03 décalé de **4 mm vers l’arrière**, descends-le puis avance-le de **4 mm vers le BEC** pour engager les deux crochets. Pose les deux M2 × 8 arrière par le dessus. Vérifie les deux appuis et la liberté du câble sur toute la course.
7. **Alimentation.** Fixe la 3S vidéo indépendamment de la 2S de traction. La 3S alimente le VTX et le GM3 en parallèle. Vérifie la tension admise par le ventilateur avant de le raccorder. Contrôle la polarité et raccorde les deux antennes vidéo avant d’alimenter le VTX. Le [schéma du véhicule](../../../docs/brochage.pdf) couvre la commande sur 2S.

## Contrôles avant roulage

- [ ] Hors tension, vérifier le jeu des deux côtés et au droit des plots, la flexion de la coque et la liberté du bras arrière et du coaxial, y compris aux angles combinés. Ne pas forcer les moteurs.
- [ ] Vérifier le verrouillage de la coque, les attaches 6720, le braquage, la suspension comprimée et le maintien des batteries. Aucun appui permanent sur le renfort.
- [ ] Traction débranchée, contrôler l’autotest du GM3, le champ de vision, le débit d’air et la température du Moonlight à l’arrêt. Couper si la nacelle bute ou si le ventilateur est bloqué.
- [ ] Avant de rouler, vérifier la portée vidéo et celle de l’ESP coque fermée, puis comparer la liaison de commande avec et sans vidéo. Contrôler à nouveau les fixations après le premier essai court.

## Dépose du pont et de la carrosserie

Débranche **les deux batteries**. Libère les câbles qui limitent le mouvement. Retire seulement les deux M2 arrière du pont 03, recule-le de **4 mm** pour dégager les crochets, puis soulève-le avec la GM3. Déconnecte les liaisons nécessaires en prenant les fiches. Déverrouille ensuite la carrosserie. Le recul de 12 mm essayé en CAO concerne la coque seule après retrait du pont. Suis la course réelle de tes attaches.

Les [résultats numériques et relevés à compléter](../../../docs/validation.md#b2-mini) permettent de distinguer les jeux du modèle des mesures sur la voiture. La [notice hors ligne](LIRE-MOI.txt) accompagne les pièces dans le ZIP.
