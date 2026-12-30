# UARTDIAG V1 — observation passive du démarrage

`uart_diag_d1` (`platformio.uartdiag.ini`) est une image distincte de STOP. Elle n'en modifie ni la logique ni les critères. Cible D1 mini Pro, CPU 80 MHz, flash DIO, ESP8266 PlatformIO 4.2.1 / Arduino 3.1.2, C++17, garde d'image de STOP inchangée. D5 est en `INPUT_PULLUP`, D6 et D7 en `INPUT` sans rappel. Aucune commande, aucun PWM ni usage avec charge. Une future réception passive nécessite une autorisation séparée ; ce document n'autorise aucun essai matériel ni ne donne de consigne de branchement. G1/G2 restent fermées.

Les options de diagnostic du cœur ne doivent pas être définies, même à `0`. En particulier, `DEBUG_ESP_HWDT` et `DEBUG_ESP_HWDT_NOEXTRA4K` peuvent ajouter des impressions ou changer le débit UART0 avant `setup`, indépendamment de `DEBUG_ESP_PORT`. Le garde refuse aussi les diagnostics MMU, mémoire et les traces directes du cœur (`DEBUG_ESP_MMU`, `DEV_DEBUG_PRINT`, `DEBUG_ESP_OOM`, `UMM_POISON`, `UMM_POISON_CHECK`, `UMM_POISON_CHECK_LITE`, `UMM_INTEGRITY_CHECK`, `DEBUG_SERIAL`, `DEBUG_WPA2_EAP_PATCH`), sans supprimer les éventuels messages du boot ou du SDK nominal.

## Grammaire exacte du rapport applicatif

UART0 standard, 115200 bauds, 8N1. Un seul rapport par démarrage, sept lignes ASCII dans cet ordre. Chaque `\n` représente un LF (0x0a), sans CR. Les espaces et noms de champs sont littéraux ; les chevrons désignent des valeurs et ne sont pas transmis.

```text
D1 UARTDIAG V1 BOOT\n
D1 UARTDIAG V1 FIRST us=<u> fifo=<f> raw=<h> timeout=<b> frame=<b> parity=<b> break=<b> overflow=<b> rxd=<b> to_en=<b> to_thr=<t> avail=- overrun=- rxerr=-\n
D1 UARTDIAG V1 PRE us=<u> fifo=<f> raw=<h> timeout=<b> frame=<b> parity=<b> break=<b> overflow=<b> rxd=<b> to_en=<b> to_thr=<t> avail=- overrun=- rxerr=-\n
D1 UARTDIAG V1 POST us=<u> fifo=<f> raw=<h> timeout=<b> frame=<b> parity=<b> break=<b> overflow=<b> rxd=<b> to_en=<b> to_thr=<t> avail=<a> overrun=<b> rxerr=<b>\n
D1 UARTDIAG V1 LATE30 us=<u> fifo=<f> raw=<h> timeout=<b> frame=<b> parity=<b> break=<b> overflow=<b> rxd=<b> to_en=<b> to_thr=<t> avail=<a> overrun=<b> rxerr=<b>\n
D1 UARTDIAG V1 LATE250 us=<u> fifo=<f> raw=<h> timeout=<b> frame=<b> parity=<b> break=<b> overflow=<b> rxd=<b> to_en=<b> to_thr=<t> avail=<a> overrun=<b> rxerr=<b>\n
D1 UARTDIAG V1 END pre_mask=<m>\n
```

- `<u>`, `<f>`, `<t>`, `<a>` : décimal non signé sans zéros initiaux (sauf `0`). `us` est `micros()` sur 32 bits (0…4294967295, modulo 2³²), lu après les trois accès matériels et avant les éventuels appels au pilote. `fifo` est le compte FIFO RX `USRXC` de `U0S` (0…255, largeur du champ), `to_thr` le champ brut `UCTOT` de `U0C1` (0…127), `avail` le nombre retourné par `Serial.available()`.
- `<h>` : exactement huit chiffres hexadécimaux minuscules sans `0x`, valeur intégrale de `U0IR` (INT_RAW). `<b>` : `0` ou `1`. `timeout`, `frame`, `parity`, `break`, `overflow` sont respectivement `UITO` (8), `UIFR` (3), `UIPE` (2), `UIBD` (7), `UIOF` (4). `rxd` est `USRXD` (15) dans `U0S`. `to_en` lit `UCTOE` (31) ; `to_thr` lit les bits 30:24 même si `to_en=0`.
- `<m>` : `00000`, `00002`, `00004` ou `00006`. Sur **PRE seulement**, `fifo != 0` ajoute `00002` (`BeforeReady`) ; un des cinq bits RX listés ajoute `00004` (`UartError`). Aucune autre cause ou phase STOP n'est représentée. Les autres bits de `raw` sont conservés sans effet sur le masque. Par exemple, `fifo>0` avec `timeout=1` peut indiquer de l'inactivité après des données et ne suffit pas à conclure à une trame corrompue.

## Chronologie et limites

- `FIRST` est la première action de `setup` ; le boot et le SDK ont déjà pu modifier l'état pré-setup. `PRE` suit la configuration des trois entrées et précède immédiatement `Serial.begin(115200, SERIAL_8N1)`. `POST` commence dès le retour. Chaque relevé matériel lit `U0S`, `U0IR`, puis `U0C1` ; ce sont des accès successifs non atomiques, en particulier face à l'ISR du SDK.
- `LATE30` et `LATE250` passent dans deux tours distincts de `loop` à au moins 30 et 250 ms de `POST` (différence non signée). Les dates sont celles des relevés effectifs, pas les échéances. Une pause peut retarder l'un ou les deux relevés.
- Le seul `Serial.begin` est l'initialisation standard. Dans le SDK 3.1.2, elle sélectionne l'UART0 et ses broches standard, reconfigure l'UART, réinitialise les FIFO et efface les interruptions avant de démarrer l'ISR du pilote. Le chemin standard de `uart_start_isr` configure le seuil FIFO RX, pas l'activation du timeout dans `U0C1`, bien qu'il autorise l'interruption UITO. L'application n'effectue ni purge ni reset ni effacement manuel des registres, et n'accède à aucun contenu RX. L'ISR du SDK peut déplacer les octets et effacer des bits avant le relevé suivant. Une différence PRE/POST ne sépare donc pas à elle seule les effets de l'initialisation et les événements qui surviennent pendant celle-ci.
- `avail` combine tampon logiciel et FIFO matérielle à l'instant de l'appel, pas un pur compte logiciel ; ne pas le soustraire de `fifo`. `overrun` et `rxerr` sont les valeurs conservées de `hasOverrun()` et `hasRxError()` (effacées à la lecture par le pilote). Ce sont des indicateurs distincts du brut, échantillonnés successivement après celui-ci, pas des événements nécessairement simultanés. `rxerr` du pilote peut notamment couvrir trame, parité ou timeout. `-` signifie « non lu avant begin », pas zéro.
- Aucun formatage ni émission applicative avant la fin des observations. Ensuite, le rapport est préparé en entier, avec un tampon fixe de 896 octets, puis envoyé dans `loop` par au plus 64 octets par passage, avec au moins une place FIFO de réserve. Aucun nouveau bloc à partir de 1 s après la date de `LATE250`. Un échec de formatage ou d'écriture met définitivement fin au rapport ; pas de reprise ni de ligne de remplacement. `END` n'est valide qu'avec son LF et les six lignes précédentes complètes dans l'ordre. Silence, troncature ou ligne sans LF : non concluants. Des octets du boot/SDK peuvent précéder le rapport ; ils n'en font pas partie.
- Le profil et la chronologie diffèrent de STOP ; un `pre_mask` égal ou différent ne reproduit ni n'invalide un résultat STOP antérieur. Ni le rapport, ni un `rxd` ponctuel, ni l'absence de bits ne constituent une preuve électrique, une cause certaine ou une autorisation d'usage.

## Essais natifs Linux

Depuis `firmware/d1` : `python3 -B uartdiag/tests/run.py <répertoire-travail-absolu-existant-hors-sources>`. Le script compile le vrai `uartdiag/src/main.cpp` en C++17 avec avertissements bloquants, assertions et UBSan, contre les doubles Arduino/SDK ; aucun binaire sous les sources. Ce sont des stimuli synthétiques, non des mesures. La compilation cible, la garde sur l'image binaire et les régressions STOP/PWM relèvent du PM ; aucune validation matérielle n'en découle.
