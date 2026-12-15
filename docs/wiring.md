# Schémas de montage — révision C — v0.6

Schémas de principe et liste de connexions, pas PCB validé. Toutes les tensions sont à mesurer avant connexion. Débrancher l'accu et retirer le pignon moteur ou déconnecter le moteur durant le montage. Ne pas ouvrir les blocs secteur.

## Poste autonome (USB natif)
Les pédales restent raccordées au DFGT, bloc secteur d'origine accessible.

```mermaid
flowchart LR
  A[Bloc Logitech 24 V origine] --> W[DFGT]
  P[Pédales] --> W
  B[Alim 5 V USB stable] --> H[S3 N16R8 USB natif]
  H <-->|D+ D- GND| W
  H -->|VBUS 5 V protégé| W
  H <-->|ESP-NOW| R[ESP32-S3 N16R8 véhicule]
```

Station : alimenter par USB-UART ; utiliser l'adaptateur USB-C mâle vers USB-A femelle possédé sur le port USB natif. D- GPIO19, D+ GPIO20 ; ne pas doubler les lignes sur les headers. Vérifier 5 V VBUS sous charge, protection, rôle USB-C et absence de retour de tension avant de connecter le DFGT. Si nécessaire interface host externe protégée et isolée contre le retour. Voir [BOARD_PROFILE.md](../hardware/BOARD_PROFILE.md). Ne pas relier les 24 V Logitech à VBUS. Pas de câble USB A-A.

## Véhicule — alimentation / câblage réversible

Hypothèse : ESC avec BEC et prise servo 3 fils. Sur modèle différent adapter avant alimentation. Connecteur batterie en Y de même famille que l'original, sans couper les fils d'origine. Batterie confirmée NiMH 6 cellules 7,2 V nominal. Module MP1584EN LYMISPIYA, entrée annoncée 4,5–28 V, sortie réglable. Ajuster à 5,00 V au multimètre avant branchement de l'ESP32. Convertisseur abaisseur uniquement, vérifier marge Vin/Vout, température, ondulation et stabilité en charge, notamment à 6 V d'entrée ; pas de garantie 5 V à 4,5 V ni 3 A continu. Fusible logique 1 A DC près de la dérivation positive, avant interrupteur et MP1584EN, calibre à confirmer sur mesures. Ne protège pas la traction. Voir calcul et conditions dans BOARD_PROFILE.md.

```mermaid
flowchart TD
  BAT[NiMH 6 cellules 7,2 V] --> Y[Adaptateur Y]
  Y --> ESC[ESC original]
  ESC --> M[Moteur original]
  Y --> F[Fusible branche électronique 1 A à adapter]
  F --> SW[Interrupteur électronique]
  SW --> BUCK[MP1584EN réglé 5 V]
  BUCK -->|5 V et GND| ESP[ESP32-S3 N16R8]
  BUCK --> CAP[470 uF et 100 nF sur 5 V]
  ESP -->|3V3 GND SDA SCL| IMU[LSM6DSOX]
  ESP -->|GPIO4 signal PWM| SERVO[Servo original]
  ESP -->|GPIO5 signal PWM| ESC
  ESC -->|BEC positif et GND via faisceau| SERVO
  ESC ---|GND commun uniquement côté ESP| ESP
  STOP[Interrupteur NC arrêt local] -->|GPIO6 et GND| ESP
```

Le positif BEC du câble ESC est **isolé du 5 V ESP32**. Il alimente le servo via une petite distribution dédiée. Les masses ESC, servo, buck, IMU et ESP32 sont communes ; éviter de faire circuler le courant moteur/servo dans les pistes ESP32. Aucun fil BEC positif ne va sur l'ESP32. Couper la branche logique et l'ESC à la fin ; couper seulement l'ESP32 n'est pas un arrêt traction garanti. Conserver un moyen physique de couper la traction (connecteur accessible, ESC selon manuel ; pour arrêt indépendant ajouter dispositif homologué dimensionné au courant moteur, pas le petit interrupteur logique). Ne jamais alimenter simultanément le DevKitC par USB et broche 5 V sans isolation de sources ; programmer avec accu débranché.

### Netlist véhicule (ESP32-S3 N16R8)

| Broche | Destination | Détail |
|---|---|---|
| 5V | OUT+ MP1584EN | régler 5,00 V à vide puis vérifier sous charge avant branchement |
| GND | OUT− MP1584EN, GND IMU, GND ESC/servo | masse commune |
| 3V3 | VIN du breakout Adafruit #4438 | alimentation logique 3,3 V |
| GPIO8 | SDA | I2C, câble court |
| GPIO9 | SCL | I2C, 100 kHz au départ, 400 kHz après validation |
| GPIO4 | Signal servo | résistance série 220 Ω |
| GPIO5 | Signal ESC | résistance série 220 Ω |
| GPIO6 | Stop local NC | résistance pull-up 10 kΩ à 3V3 ; fermé vers GND = autorisation |
| GPIO7 | LED d'état externe | résistance 330 Ω vers LED puis GND |
| GPIO10 | Activation buffer optionnel | via NPN, défaut désactivé |
| GND | connecteurs de signaux | ne jamais omettre |

GPIO4/5 : pull-down 10 kΩ au niveau de chaque sortie pour limiter les états flottants au boot ; n'empêche pas tout transitoire, vérifier à l'oscilloscope. Le PWM 3,3 V peut être accepté, mais n'est pas garanti sur chaque ESC/servo. Si besoin, buffer SN74AHCT125 alimenté en 5 V (100 nF local, entrées compatibles 3,3 V, sorties 5 V ; vérifier que le périphérique accepte 5 V). Pour un buffer à activation maîtrisée, /OE tiré au +5 V via 10 kΩ, NPN 2N3904 collecteur /OE, émetteur GND, base GPIO10 via 4,7 kΩ + 10 kΩ base-GND ; /OE bas autorise les sorties seulement après initialisation. Entrées inutilisées à GND, /OE inutilisés à +5 V, sorties inutilisées libres. Pull-down 10 kΩ après buffer. Ce circuit n'est pas un arrêt traction indépendant ; valider comportement ESC sans PWM.
Sur Adafruit #4438 adresse 0x6A par défaut ; tester WHO_AM_I et données, éviter d'ajouter des pull-ups si le breakout en dispose. Vérifier couleur/ordre des fils (servo généralement rouge +, brun/noir GND, blanc/orange signal, mais ne pas s'y fier).

## Montage mécanique / EMI
[Platine commande V0.5](../hardware/vehicle/README.md) en PETG non chargé : IMU et MP1584EN au niveau inférieur, ESP32 au-dessus sur plateau démontable. IMU fixée rigidement au socle, sans suspension souple; repérer X avant, Y gauche, Z haut (repère droit), mesurer orientation et tenir compte du bras de levier. La position exacte sur le véhicule n'est pas validée. Fixer et isoler les faisceaux et condensateurs sans traction sur les pattes; accès arrêt NC/LED et coupure traction à contrôler. Pas près du moteur ou sur carrosserie souple. Antenne ESP32 dégagée, éloignée ESC, moteur, câbles puissance, batterie et VTX. Ne pas enfermer antenne sous métal. Vérifier température et humidité ; prototype non étanche. Ne jamais bloquer la ventilation ESC. La platine vidéo V0.4 conserve le Moonlight indépendant : rail 7,4–25,2 V annoncé, NiMH 7,2 V nominal en dessous de la limite; ne jamais le raccorder au buck logique 5 V. Tester les deux gabarits simultanément avant montage.

## Tableau de bord v0.5

### Architecture générale bidirectionnelle

UART 115200 8N1 : S3 GPIO17 TX → CYD GPIO22 RX, S3 GPIO18 RX ← CYD GPIO27 TX, GND commun. Vérifier CN1/P3 selon révision CYD. Alimentation 5 V séparée, aucun 5 V sur GPIO. Ne pas relier les rails 3V3. Pas de GPIO35/36/37 ni lignes mémoire internes GPIO26–34. Réserver GPIO19/20 à l'USB natif, éviter strapping. Voir [dashboard.md](dashboard.md) et [profil matériel](../hardware/BOARD_PROFILE.md).

### Banc : repérage passif des deux fils

Sur ce banc, seule la direction **station → CYD** est prévue. Le tableau décrit le montage visé, pas un câblage vérifié. Utiliser uniquement le connecteur d’extension du CYD portant les marquages `GND`, `IO22`, `IO27` et `3.3V`. Cette liste ne donne **ni l’ordre physique des contacts ni la couleur des fils**. Ne pas utiliser le connecteur `VIN/TX/RX/GND`.

| Station ESP32-S3 | CYD | Couleur du fil relevée par continuité sur cet exemplaire |
|---|---|---|
| GND | GND (masse commune) | À noter : ______ |
| GPIO17 (TXD1, sortie) | IO22 (RX prévu, entrée) | À noter : ______ |

Aucune autre liaison : laisser IO27 et GPIO18 libres (pas de retour CYD → station). Ne relier ni VIN, ni 5 V, ni 3V3 entre les cartes. Les **3,3 V** désignent le niveau logique prévu du signal, pas un fil d’alimentation.

**Repérage avant tout raccordement à la station :**

1. Retirer les deux câbles USB et toute autre alimentation. Laisser la station et les actionneurs déconnectés. Brancher le faisceau uniquement sur l’extension du CYD ; garder ses extrémités libres et séparées.
2. Régler le multimètre en continuité. Poser une pointe sur la pastille identifiée **GND** du CYD et sonder chaque fil libre avec l’autre pointe. Noter dans le tableau la couleur du seul fil en continuité.
3. Refaire la mesure depuis la pastille identifiée **IO22**. Noter la couleur du seul fil en continuité : il doit être distinct du fil GND. Laisser les autres fils isolés.

Si une pastille n’est pas accessible ou identifiable, si aucun fil ou plusieurs fils répondent, ou si un doute subsiste, **s’arrêter sans rien raccorder à la station**. Le repérage s’arrête au relevé des deux fils, sans mise sous tension ni essai d’actionneur.

La spécification série est **115200 bit/s, 8N1** (8 bits de données, sans parité, 1 bit d’arrêt), en logique 3,3 V. Ni la continuité, ni les niveaux, ni le débit n’ont été mesurés ici. Romain a observé la mire avec le profil ST7789/BGR sur le CYD seul. Ce firmware de mire n’utilise pas la liaison station–CYD : l’image ne valide ni le routage externe ni la référence exacte du contrôleur d’écran.
