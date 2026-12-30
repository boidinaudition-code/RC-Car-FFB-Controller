# RUSTLER • UARTDIAG V2  /  Note technique

Version expérimentale autonome dérivée des sources V1 df08d864.
Le code STOP et les autres profils restent inchangés. Cette image observe
la liaison série. Elle n’émet aucun PWM et n’accepte aucune commande.

Lecture des neuf lignes

Le rapport applicatif commence par D1 UARTDIAG V2 BOOT, enchaîne sept
mesures et finit par D1 UARTDIAG V2 END pre_mask=..... . UART0 à 115200,
8N1, lignes terminées par LF, un seul rapport par démarrage. Un rapport
absent ou incomplet reste non concluant.

PINS_IN    Juste avant __resetPins() du cœur Arduino.
PINS_OUT   Dès le retour de cette fonction.
FIRST      Début de setup(), avant les trois pinMode de l’application.
PRE        Après réglage de D5, D6 et D7 en entrée, avant Serial.begin().
POST       Dès le retour de Serial.begin().
LATE30     Au moins 30 ms après POST.
LATE250    Au moins 250 ms après POST, dans un autre passage de loop().

Le point d’entrée faible resetPins() du cœur 3.1.2 est redéfini pour
observer l’appel standard __resetPins() sans en modifier le corps. Le
programme ne prépare le rapport que si cet appel a été observé une fois.
Le premier relevé est postérieur au réglage du débit réalisé par user_init
et à la désactivation des interruptions dans initPins. Les mesures
supplémentaires modifient légèrement la chronologie de démarrage.

À chaque étape, les accès se succèdent dans l’ordre U0S, U0IR, GPI, GPF3,
IOSWAP, U0C0, U0C1, GPI, micros(). Les deux lectures du GPIO suivent celle
de RXD. Elles ne sont pas simultanées. Les mesures gpio3 et gpio3_end
indiquent le bit 3 du registre d’entrée numérique, sans donner la tension
électrique ni détecter toutes les transitions.

- rxd est le niveau vu par le périphérique UART0.
- mux donne la fonction de GPIO3. Sur ce profil, 3 désigne le GPIO et 0 la
  fonction UART RX habituelle.
- pullup indique le rappel haut interne configuré dans le multiplexeur.
- swap et inv indiquent la permutation des broches UART0 et l’inversion de RX.
- fifo compte les octets RX présents. L’application ne lit pas leur contenu.
- raw donne les drapeaux matériels bruts. timeout, frame, parity, break et
  overflow correspondent aux bits 8, 3, 2, 7 et 4.
- to_en et to_thr donnent l’activation et le seuil du délai RX.
- avail, overrun et rxerr proviennent du pilote à partir de POST. Un tiret
  signifie que l’appel n’a pas été effectué. Les deux drapeaux du pilote
  sont consommés à la lecture.
- pre_mask est calculé uniquement à partir de PRE. FIFO non vide donne le
  bit 0x02 et au moins un des cinq drapeaux surveillés donne 0x04.

Interprétation

Si la broche est lue haute aux deux lectures alors que RXD vaut zéro en
fonction GPIO, sans permutation ni inversion, l’hypothèse d’une divergence
liée au routage interne se renforce. Examiner le changement entre PINS_IN,
PINS_OUT et FIRST. Un BREAK peut être signalé avec retard.

Si le BREAK existe déjà à PINS_IN, l’événement peut être antérieur au
premier relevé. Si la broche est lue basse en mode GPIO, ou si les deux
lectures diffèrent, une observation indépendante de RX au démarrage
permettrait de préciser la cause. Après Serial.begin(), le routage,
le rappel haut, les FIFO et les drapeaux ont pu changer ensemble.

Ne pas déduire une cause électrique certaine, une preuve d’absence de
trafic antérieur ou une validation du profil STOP de ces seuls relevés.

Reproduction sous Linux

Depuis ce dossier, utiliser PlatformIO Core 6.1.18 avec Espressif8266
4.2.1, Arduino 3.1.2 et la chaîne Xtensa 10.3.0. Les tests natifs
nécessitent g++ C++17 et UBSan.

travail="$(mktemp -d)"
python3 -B uartdiag/tests/run.py "$travail"
pio run -c platformio.uartdiag.ini -e uart_diag_v2_d1
python3 tools/controle_image.py .pio/build/uart_diag_v2_d1/firmware.bin

Image livrée de 260 848 octets en DIO 40 MHz à l’adresse 0. Fin arrondie
0x40000 exclue. Le premier secteur réservé commence à 0x49000.

SHA-256 du binaire
90f40731c26bccd5f29005e386d12e428e8f70b9603b91d77cceb94e7fba9c3c
