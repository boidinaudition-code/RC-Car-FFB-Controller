# Schémas de montage — révision A

Schémas de principe et liste de connexions, pas PCB validé. Toutes les tensions sont à mesurer avant connexion. Débrancher l'accu et retirer le pignon moteur ou déconnecter le moteur durant le montage. Ne pas ouvrir les blocs secteur.

## Poste A (Linux)

```mermaid
flowchart LR
  AC[Bloc Logitech 24 V 0,75 A] --> W[Driving Force GT]
  PED[Pédalier d origine] -->|Connecteur origine| W
  PSU[Bloc Pi 5 V 2,5 A] --> PI[Raspberry Pi 3]
  W <-->|USB A données et VBUS 5 V| PI
  PI <-->|USB UART données et alimentation| TX[ESP32 DevKitC V4]
  TX <-->|Radio ESP-NOW| RX[ESP32 Rustler]
```

Pas de GPIO du Pi nécessaire. Les deux pédales se branchent au volant, pas à l'ESP32. Le volant utilise son alimentation moteur propre. Fixer le volant sur support stable, conserver le bloc 24 V accessible pour couper le couple. Pour arrêt pilote, affecter un bouton maintenu (deadman) et un bouton stop distinct ; ajouter bouton physique à l'entrée de la passerelle si souhaité, mais il dépend encore de la radio.

## Poste B (USB natif)

```mermaid
flowchart LR
  A[Bloc Logitech 24 V origine] --> W[DFGT]
  P[Pédales] --> W
  B[Alim 5 V USB stable] --> H[S3 USB OTG carte host]
  H <-->|D+ D- GND| W
  H -->|VBUS 5 V protégé| W
  H <-->|ESP-NOW| R[ESP32 véhicule]
```

Sur ESP32-S3-USB-OTG, suivre le guide Espressif : sélectionner source 5 V et USB HOST, commutateur USB/mux en mode host, activer VBUS selon révision, contrôler 5 V au port USB-A avant insertion du volant. Avec DevKitC-1 ordinaire, utiliser adaptateur host avec injection VBUS, sans retour vers le port de programmation. Ne pas relier les 24 V Logitech à VBUS. Ne pas brancher un câble USB A-A.

## Véhicule — alimentation / câblage réversible

Hypothèse : ESC avec BEC et prise servo 3 fils. Sur modèle différent adapter avant alimentation. Connecteur batterie en Y de même famille que l'original, sans couper les fils d'origine. Le buck doit accepter la tension maximale chargée et minimale en fonctionnement (2S 8,4 V max / 3S 12,6 V max si ces batteries sont autorisées par l'ESC ; NiMH possible selon modèle). Vérifier dropout du buck à la tension basse ; conserver protection décharge LiPo ESC active.

```mermaid
flowchart TD
  BAT[Accu traction] --> Y[Adaptateur Y]
  Y --> ESC[ESC original]
  ESC --> M[Moteur original]
  Y --> F[Fusible branche électronique 1 A à adapter]
  F --> SW[Interrupteur électronique]
  SW --> BUCK[Buck 5 V 1 A]
  BUCK -->|5 V et GND| ESP[ESP32 DevKitC V4]
  BUCK --> CAP[470 uF et 100 nF sur 5 V]
  ESP -->|3V3 GND SDA SCL| IMU[LSM6DSOX]
  ESP -->|GPIO25 signal PWM| SERVO[Servo original]
  ESP -->|GPIO26 signal PWM| ESC
  ESC -->|BEC positif et GND via faisceau| SERVO
  ESC ---|GND commun uniquement côté ESP| ESP
  STOP[Interrupteur NC arrêt local] -->|GPIO27 et GND| ESP
```

Le positif BEC du câble ESC est **isolé du 5 V ESP32**. Il alimente le servo via une petite distribution dédiée. Les masses ESC, servo, buck, IMU et ESP32 sont communes ; éviter de faire circuler le courant moteur/servo dans les pistes ESP32. Aucun fil BEC positif ne va sur l'ESP32. Couper la branche logique et l'ESC à la fin ; couper seulement l'ESP32 n'est pas un arrêt traction garanti. Conserver un moyen physique de couper la traction (connecteur accessible, ESC selon manuel ; pour arrêt indépendant ajouter dispositif homologué dimensionné au courant moteur, pas le petit interrupteur logique). Ne jamais alimenter simultanément le DevKitC par USB et broche 5 V sans isolation de sources ; programmer avec accu débranché.

### Netlist (ESP32 DevKitC V4 WROOM-32E)

| Broche | Destination | Détail |
|---|---|---|
| 5V | OUT+ buck | mesurer 5 V avant branchement |
| GND | OUT− buck, GND IMU, GND ESC/servo | masse commune |
| 3V3 | VIN du breakout Adafruit #4438 | alimentation logique 3,3 V |
| GPIO21 | SDA | I2C, câble court |
| GPIO22 | SCL | I2C, 100 kHz au départ, 400 kHz après validation |
| GPIO25 | Signal servo | résistance série 220 Ω |
| GPIO26 | Signal ESC | résistance série 220 Ω |
| GPIO27 | Stop local NC | résistance pull-up 10 kΩ à 3V3 ; fermé vers GND = autorisation |
| GPIO33 | LED d'état externe | résistance 330 Ω vers LED puis GND |
| GND | connecteurs de signaux | ne jamais omettre |

GPIO25/26 : pull-down 10 kΩ au niveau de chaque sortie pour limiter les états flottants au boot ; n'empêche pas tout transitoire, vérifier à l'oscilloscope. Le PWM 3,3 V peut être accepté, mais n'est pas garanti sur chaque ESC/servo. Si besoin, buffer SN74AHCT125 alimenté en 5 V (100 nF local, entrées compatibles 3,3 V, sorties 5 V ; vérifier que le périphérique accepte 5 V). Pour un buffer à activation maîtrisée, /OE tiré au +5 V via 10 kΩ, NPN 2N3904 collecteur /OE, émetteur GND, base GPIO32 via 4,7 kΩ + 10 kΩ base-GND ; /OE bas autorise les sorties seulement après initialisation. Entrées inutilisées à GND, /OE inutilisés à +5 V, sorties inutilisées libres. Pull-down 10 kΩ après buffer. Ce circuit n'est pas un arrêt traction indépendant ; valider comportement ESC sans PWM.
Sur Adafruit #4438 adresse 0x6A par défaut ; tester WHO_AM_I et données, éviter d'ajouter des pull-ups si le breakout en dispose. Vérifier couleur/ordre des fils (servo généralement rouge +, brun/noir GND, blanc/orange signal, mais ne pas s'y fier).

## Montage mécanique / EMI
Boîtier imprimé PETG avec passage de fils, entretoises, vis M2/M3, retenue de câble. IMU fixée rigidement sur support plan près du centre du châssis, mousse mince seulement si nécessaire pour vibration, repérer X avant, Y gauche, Z haut (repère droit). Pas près du moteur ou sur carrosserie souple. Antenne ESP32 dégagée, éloignée ESC, moteur, câbles puissance, batterie et VTX. Ne pas enfermer antenne sous métal. Vérifier température et humidité ; prototype non étanche. Ne jamais bloquer la ventilation ESC.

## Extension tableau de bord v0.2
Voir [dashboard.md](dashboard.md) pour le raccordement CYD. En particulier, S3-USB-OTG : alimentation USB_DEV pour alimenter VBUS host, USB_SEL=1, DEV_VBUS_EN=1, BOOST_EN=0, LIMIT_EN=1, batterie OFF ; le micro-USB de debug seul ne fournit pas VBUS host. Vérifier révision et tension avant branchement. GPIO26 et GPIO47 sont les broches étendues proposées, pas GPIO17/18 réservées au contrôle USB. Le CYD est alimenté en 5 V séparément et relié par UART 3,3 V croisé avec masse commune ; aucun 5 V sur GPIO. Voir schéma complet et variante Linux dans dashboard.md.
