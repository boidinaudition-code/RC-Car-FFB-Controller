# DEV-18 — dialogue natif S3 ↔ D1

Sous Linux avec Python 3 et `g++` C++17 + UBSan, depuis la racine du dépôt, tester le **commit** courant dans un export isolé (sans les modifications locales). Le manifeste référence le commit de départ de la station, pas le commit qui regroupe les deux firmwares. Les empreintes des deux lots sont vérifiées avant compilation :

```sh
b=$(mktemp -d)
git archive HEAD components firmware/station-s3 firmware/d1 tests/integration tests/native/radio/sdk_mock | tar -x -C "$b"
python3 "$b/tests/integration/interop/run.py" --station "$b" --d1 "$b/firmware/d1"
```

Pour l’archive de sources séparée contenant `station/`, `d1/` et `interop/` côte à côte :

```sh
python3 interop/run.py --station ./station --d1 ./d1
```

Les deux chemins sont obligatoires. `manifest.sha256` identifie la base S3 et épingle les **octets locaux** des lots station et D1, adaptations et doubles compris. Avec `.git` côté station, Git doit aussi confirmer le HEAD. Un export sans Git suffit : conserver les chemins du manifeste sous chaque racine. Après revue d’une évolution, actualiser les empreintes concernées, jamais automatiquement au lancement. Seuls les fichiers vérifiés sont copiés dans un répertoire temporaire sous `$TMPDIR` (à défaut, sous `interop/`). Compilation série (75 s par lot, liaison 15 s), puis un processus neuf par scénario (10 s maximum chacun), nettoyage automatique.

`station.cpp` exécute `app_main()` (`RC_PROTOTYPE` + `RC_D1_RADIO_BENCH`), `d1.cpp` exécute `setup()` et `loop()` (`RC_D1_RADIO`). Deux espaces de noms, deux sessions et deux codecs ; seuls les datagrammes traversent le transport simulé. SDK, G29, CYD, IMU, D5 et horloge sont simulés ; paire factice de `d1/tests/test_link.cpp`. Aucun accès à un appairage local ni au matériel.

Les parcours complets partent à froid, D5 fermé. Ils contrôlent le réencodage, les ACK dans les deux sens, 200 commandes neutres, 200 télémétries, 200 RAW et quatre statuts en 4 s, la coupure avec doublon, l’expiration, la reprise, puis l’ouverture et la refermeture de D5. Le bit `STOP_NC` reste mémorisé : **un STOP NC initial, aucun nouveau sur le même bit après refermeture**. L’appui PS + Share produit un STOP distinct et prioritaire ; Share seul produit un DISARM. Axes radio nuls, `Failsafe` D1 sans validité ni PWM, aucun service ni FFB.

## Indépendance des bits de `RCCHK1 S`

Le scénario d’origine confirme chaque snapshot. Le différentiel garde le même G29 et compare les trames UART `UI_STATUS` toutes les 200 ms, sur trois fenêtres complètes d’une seconde. En défaut, le compteur de rendu reste figé et `render_fault=1` reste signalé pendant les arrêts et la coupure.

| CYD | Sous charge | Fenêtres PS, Share et coupure | Après reprise |
| --- | --- | --- | --- |
| Origine ou périodique sain | `7,7,7` | `6,6,6` | `7` |
| Périodique en défaut | `5,5,5` | `4,4,4` | `7` après retour du rendu |
| Absent dès le démarrage | `5,5,5` | `4,4,4` | `5` |

Deux contrôles combinent le défaut de rendu et une perte radio. En coupure **station → D1 seulement**, les télémétries continuent brièvement avec le même ACK : la session doit expirer à 150 ms depuis la dernière progression, même si la dernière réception est plus récente. Le parcours court refuse une émission au cycle même d’un `render_fault`, à 4100 ms, dernier échantillon de la fenêtre : le bilan doit déjà être `4`, pas `5`.

Seul le code 0 de l’ensemble valide ce dialogue natif. Aucune preuve de RF, chiffrement, temps réel ou aptitude à rouler.
