# Synthèse du retour de force

Le volant ne reçoit pas directement un couple de direction mesuré. Une IMU mesure lacet, roulis, tangage et accélérations spécifiques ; on en déduit des indices de comportement. Un gyro seul ne peut pas mesurer le sous-virage, la vitesse absolue, la force au volant ou l'angle réel des roues. La V1 synthétise une sensation, pas une simulation mécanique exacte.

## Référence physique
Repère véhicule X avant, Y gauche, Z haut. Lacet r positif vers gauche (rad/s), ay positif vers gauche (m/s²), az corrigé gravité. Angle volant x positif gauche (-1..1), vitesse du volant dx/dt en s^-1. Couple normalisé u positif vers gauche. Convertir axes et unités du driver (certaines API donnent deg/s, d'autres rad/s). Vérifier signes sur banc avant d'activer. Unité u = fraction de l'échelle de commande et non N·m.
Au démarrage, 3 s immobile et à plat : moyenne gyro, estimation orientation par gravité. Éviter les recalibrages pendant le mouvement. Filtre complémentaire roll/pitch utilisant gyro et accéléro quand norme proche de g, rejet des chocs ; retirer la gravité projetée avant d'utiliser ay. Pas d'intégration gyro longue durée pour position. IMU réglage de départ ±16 g, ±2000 deg/s, 208 Hz. Filtre passe-bas à 8–12 Hz pour r, ay ; passe-haut vertical autour de 8 Hz pour texture, limite de bande selon débit radio. Calcul alpha = 1-exp(-2*pi*fc*dt), dt réel ; éliminer saturations et NaN.

## Modèle initial (à régler expérimentalement)
```text
u_center = -Kc * x
u_damp   = -Kd * clamp(dxdt / 4, -1, 1)
u_lateral= -Ka * clamp(ay_filtered / 5, -1, 1)
u_yaw    = -Kr * clamp(r_filtered / 3, -1, 1)
u_road   = Kb * clamp(az_highpass / 10, -1, 1)
u_raw    = u_center + u_damp + motion_gate*(u_lateral + u_yaw + u_road)
u_out    = slew_limit(clamp(u_raw, -Umax, Umax), 1.5 * dt)
```
Paramètres initiaux prudents : Kc=0.08, Kd=0.04, Ka=0.06, Kr=0.03, Kb=0.015, Umax=0.15 ; démarrer à 0.05 sur banc, n'augmenter qu'après essai. Les normalisateurs 5 m/s², 3 rad/s, 10 m/s² et 4 s^-1 sont des choix de conception. Motion_gate (0..1) est une heuristique avec hystérésis basée sur activité gyro/accélération, pas sur position pédale ni vitesse mesurée ; mouvement rectiligne constant non détectable, inclinaison/choc pouvant fausser le retour. En cas d'incertitude réduire les effets dynamiques. Déphasage et oscillations : réduire Ka/Kr, filtrer, limiter pente, désactiver effets si nécessaire. Pour la marche arrière garder seulement centrage/amortissement dans la V1.

| Effet | Signal | V1 |
|---|---|---|
| Recentrage | angle volant | actif |
| Amortissement | vitesse volant | actif |
| Résistance en virage | ay | gain faible, à valider |
| Réaction au lacet | r | gain faible, pas de contre-braquage autonome |
| Texture / bosses | az filtré | faible et optionnel |
| Perte d'adhérence | vitesse roue + modèle | V3, non déduite du gyro seul |
| Couple réel direction | mesure de force au pivot | option future |

V3 : capteur Hall roue (ou télémétrie ESC de vitesse disponible), angle servo calibré et géométrie empattement L. Estimer r_ref=v*tan(delta)/L seulement si vitesse valide ; comparer r mesuré avec r_ref à vitesse suffisante. Un résidu ne prouve pas un dérapage ; limiter le retour de force et valider sur surfaces différentes. Ne pas agir sur le servo via FFB en V1.

## Backend Linux
Ouvrir event device en lecture/écriture ; inspecter EV_FF pour FF_CONSTANT. Désactiver autocenter si supporté (éviter double ressort), limiter FF_GAIN si disponible. Avec python-evdev utiliser ff.Effect type FF_CONSTANT, direction fixe calibrée, level signé mappé sur +/-32767, durée courte (100–200 ms à vérifier). Uploader un seul effet, garder son ID, actualiser l'effet à 50 Hz, le réarmer selon comportement pilote. Ne pas créer un effet par paquet. Tester expiration effective en arrêtant brutalement le processus ; selon driver, arrêt logiciel peut ne pas suffire. Effacer l'effet et écrire arrêt sur sortie normale ; sur déconnexion, stop local si possible, couper bloc 24 V si couple persistant. Utiliser fftest à faible gain. Détecter saturation/file USB ; envoyer dernière valeur et non toutes les valeurs accumulées. Si direction inversée, corriger une seule fois au backend.
Backend S3 : même API setTorque(u), stop(), connected(), readInputs(). Capturer rapports natifs Linux via usbmon pour valider transport HID, mode natif, plage, stop et force constante. Ne pas supposer que les effets expirent en matériel. Watchdog firmware et bloc 24 V accessible. Aucun octet de commande USB n'est présenté comme validé sans test DFGT.

## Calibration et sécurité
Plage volant proposée 360° au total, réglable 180–900° selon sensation et support du driver. Aucune valeur PWM automatique tant que les limites mécaniques ne sont pas mesurées. Détecter périphérique reconnecté = désarmement, torque=0 avant tout réarmement. Perte télémétrie >150 ms, défaut IMU, stop, désarmement ou sortie de l'application = couple 0 immédiat et arrêt effet (contourner slew limiter pour arrêt). Ne pas rechercher un couple maximal. Ne jamais tenir fermement le volant au moment de l'auto-calibration. Tests sans enfant à proximité, support rigide, arrêt secteur accessible.

## Ajout v0.3 — références et replay
Voir [veille](prior-art.md) : DFGT Control fournit des générateurs de rapports et tests MIT ; référence prioritaire avec le pilote Linux pour force constante et stop. La sortie Windows inclut un report ID nul ; vérifier si le transport S3 le sépare. Ne pas importer les API Windows. Ajouter des tests de sérialisation et un mode replay hors ligne de traces IMU horodatées, avec les axes bruts/corrigés, sortie par effet, limite et saturation. Tester à l'arrêt et à faible couple. Les modèles synthétiques de projets comparables ne démontrent pas de mesure d'adhérence réelle ; conserver le plafond initial et les effets bornés.
