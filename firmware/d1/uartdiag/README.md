# UARTDIAG V3 · Réception série du D1 mini Pro

Le diagnostic observe le démarrage sans accepter de commande. Les images V1 et V2 sont accessibles dans l’historique Git. Les [douze journaux et leur interprétation](../../../docs/evidence/DEV-18-D1-2026-12-30.md) distinguent le diagnostic et les captures STOP.

## Reproduction sous Linux

Depuis `firmware/d1`, avec PlatformIO Core 6.1.18, ESP8266 4.2.1, Arduino 3.1.2 et Xtensa 10.3.0, les commandes suivantes ne programment aucune carte.

```sh
travail="$(mktemp -d)"
python3 -B uartdiag/tests/run.py "$travail"
pio run -c platformio.uartdiag.ini -e uart_diag_v3_d1
python3 tools/controle_image.py .pio/build/uart_diag_v3_d1/firmware.bin
```

## Format et méthode

Le rapport applicatif commence par D1 UARTDIAG V3 BOOT, enchaîne sept
mesures et finit par D1 UARTDIAG V3 END pre_mask=..... . UART0 à 115200,
8N1, lignes terminées par LF, un seul rapport par démarrage. Un rapport
absent ou incomplet reste non concluant.

PINS_IN    Avant la boucle de configuration des broches de la V3.
PINS_OUT   Juste après cette boucle.
FIRST      Début de setup(), avant les trois pinMode de l’application.
PRE        Après réglage de D5, D6 et D7 en entrée, avant Serial.begin().
POST       Dès le retour de Serial.begin().
LATE30     Au moins 30 ms après POST.
LATE250    Au moins 250 ms après POST, dans un autre passage de loop().

Dans ce profil uniquement, resetPins() reproduit la sélection des broches
du cœur ESP8266 Arduino 3.1.2 avec une exception. Il laisse RX (GPIO3) dans
l’état hérité du démarrage, sans forcer le multiplexage ni le rappel haut.
Sur ESP8266, les GPIO 0, 1, 2, 4, 5 et 12 à 16 passent en INPUT. Les
broches de la flash restent exclues via isFlashInterfacePin. La fonction
ne touche ni aux drapeaux de réception ni à la FIFO. La suite de setup()
et les relevés restent ceux de la V2, dont Serial.begin() en mode normal.

Le premier relevé est postérieur au réglage du débit réalisé par user_init
et à la désactivation des interruptions dans initPins. Ces observations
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

Comparaison avec la V2

Dans la capture V2, RXD est à 1 en PINS_IN. À PINS_OUT le multiplexeur
passe de 0 à 3, le rappel de 1 à 0, RXD tombe à 0 et les deux lectures
GPIO3 valent 1. La FIFO est encore vide. FIRST, 1 008 µs plus tard,
montre fifo=1 et break=1, qui persistent à PRE. Au relevé POST, mux=0,
pullup=1, rxd=1, fifo=0 et break=0. Le masque UART de PRE vaut 00006.

En V3, vérifier si mux=0, pullup=1, swap=0, inv=0 et rxd=1 se maintiennent
de PINS_IN à PRE. Une FIFO vide et l’absence de BREAK pendant ces relevés,
associées au masque 00000, renforceraient l’hypothèse que la mise en entrée
générique de GPIO3 provoquait ce défaut. Le test conserve le routage et
le rappel simultanément. Il ne permet pas de départager ces deux effets.

Un état différent dès PINS_IN peut provenir d’une étape de boot antérieure.
En cas de masque non nul, examiner la première apparition du drapeau et
la cohérence avec le routage, avant toute modification du firmware STOP.

Les lectures de GPIO et de l’UART ne sont pas deux mesures électriques
indépendantes. Éviter d’interpréter gpio3=0 quand mux=0 comme la preuve
d’une tension basse. La V3 ne valide ni le fonctionnement du profil STOP
ni le branchement des actionneurs.
