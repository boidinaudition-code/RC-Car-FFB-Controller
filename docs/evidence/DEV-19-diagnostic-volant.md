# t_b0a39f71 — tranche de diagnostic sur hôte

Base imposée : `97d0521c`. Ce lot n'installe pas de firmware. Les trois `main`, `radio::Session`, le backend ESP-NOW et le writer UART ne sont pas raccordés. Aucun message d'observation n'est un message de conduite. Les entrées de décodage historiques continuent à rejeter ces types.

## Provenance

- Carte `t_b8ff749a`, pièce `DEV19-B3-reconciliation.bundle`, revue indépendante 1966 : SHA-256 `3d6979da8c3a6392effc9ff831893550ddd7e88a1d7358e0fb354c67feb448db`, commit `789ef3e4a486028449ca30182f41dbdaeb64b58b`, arbre `853453395789a3f91f5eaf828f12a74244b2cefb`. Récupération sélective de `components/safety/{safety.cpp,include/safety/safety.hpp}` et `firmware/dashboard-cyd/components/display/{canvas.cpp,render.cpp,include/display/render.hpp}`. Reducer et Canvas inchangés. Seules additions au rendu : région secondaire, transmission de son bail et retrait en cas d'erreur sink. Pas de merge de branche historique.
- Carte `t_b0a39f71`, `DEV19-raw-3e0b522-full.bundle`, SHA-256 `92c1f455425420bdcbdf0938814f11daa9bb3e2e98c644e067406b6402a1817c`, commit `3e0b522e23bcbafa4a9ed36a8818117f5f8ebd3e`. Service brut porté sans écraser la Pipeline de la base. La consultation est maintenant const : elle n'invalide pas la conduite. Un tick tardif ne redâte pas l'expiration de la mesure. Le contrat observation v1 récupéré est le document historique, pas la déclaration d'un transport cible validé.

## Ce qui traverse la tranche

`NoticeWindow::begin` réserve t0 sur C avant la probe. Probe UART 7 (COBS), relayée en radio 0x22. Sur V, `NoticeSource::observe` est appelé dans le tour exclusif, après acquisition et reducer. Le défaut d'acquisition daté post-probe l'emporte même sur un mauvais record. Une paire brute qualifiée doit elle-même être acquise après réception V. `CarCalibrationStore::capture_imu_ram` fournit une sélection IMU réellement chargée, sans relire la NVS. Réponse Calibration obligatoire uniquement sur absence ou rejet explicite du validateur, contexte attesté et capture non contestée. Après une opération acceptée, un contexte non attesté, une contention ou un doute : aucun diagnostic positif par repli. Aucun certificat « appliqué » ou « prêt » n'est publié. Le nominal n'affiche pas d'alerte.

La différence volontaire avec la *proposition* §3.1 est que V sérialise **son verdict**, pas deux axes à combiner sur C. Les probes restent en payload v1. Le payload réponse est explicitement v2 : 0x23 = version:u8, cyd_epoch:u64, token:u32, generation:u32, verdict:u8 (18 octets) ; UART 8 = version:u8, token:u32, vehicle_boot:u64, generation:u32, verdict:u8, snapshot_seq:u32 (22 octets). Verdict 0/1/2 = inconnu/défaut capteur/calibration obligatoire. Pas de réinterprétation d'un v1 ni d'un bit télémétrie ; enveloppes LE/CRC et framing UART du vrai codec. Le relais ne classe rien. Le snapshot v5 est un message distinct, inchangé. Format additionnel **hôte seulement**, à revoir avant toute adoption cible.

C vérifie tuple, token, génération, snapshot correspondant et absence de perte connue. Le bail se termine à t0+150000 µs, jamais à réception+150 ms ; le premier acquittement consomme l'attente. La lecture n'est pas une nouvelle preuve. Le propriétaire des pixels peut retirer la région sans autre rendu/RX. Sans capacité dédiée, le renderer ne lui confie pas de libellé affirmatif. Aucun budget de contention STOP n'est supposé.

## Reproduction

    cmake -S tests/native -B ../debug -DCMAKE_BUILD_TYPE=Debug
    cmake --build ../debug -j4
    ctest --test-dir ../debug -R '^diagnostic_volant_e2e$' --output-on-failure
    ctest --test-dir ../debug --output-on-failure

Le même exécutable fait circuler les octets aller/retour. Il examine les pixels RGB565 de la région entière et du bandeau STOP, pas une chaîne renvoyée par l'UI. Cas : absence, CRC de record altéré, timeout I²C simultané au CRC et STOP+RUN, aucune paire, paire pré-probe, contexte manquant, FIFO saine avec pipeline réellement stabilisée. CRC radio rejeté séparément. Délai/historique, doublon, perte de session connue, nouveau snapshot et sink sans capacité sont exercés. Après le STOP, maintien de RUN sans nouvel armement : pas de commande de traction même en restaurant les prérequis. Le framebuffer et les échéances sont des mesures déterministes sur hôte, pas des mesures TFT.

## Limites d'intégration

La tranche compose Service, store, reducer, codec et renderer ; ce n'est pas le lancement des trois boucles RTOS ni de tout B3. Le harnais fournit le bus de registres/FIFO, le support NVS, les horloges, la session de conduite établie, le snapshot de contexte contenant la décision du reducer, et la mémoire de l'écran. Il ne fournit pas le verdict. Sur B3, `car_adapters.cpp:PipelineImu::poll` ne retourne qu'un `raw_healthy` agrégé à son Runtime et partage déjà la Pipeline avec le service de calibration ; le raccorder en parallèle au Service réappliquerait les mêmes mesures. Aucun timestamp source ou cause n'est inféré de ce booléen. La tranche utilise le vrai chemin indépendant `Service::acquire`; ce second parcours B3 reste inconnu tant que son propriétaire ne fournit pas le même constat daté. Pas de coordination concurrente entre commit/STOP et publication démontrée ; pas d'activation ni de résultat positif « appliqué ». Le cycle embarqué devra purger l'attente sur indisponibilité, reboot, mire, veto et erreur sink ; aucune telle boucle cible n'est activée ici. Région sans sink matériel qualifié : aucune affirmation sur matériel. Aucune clôture B3, DEV-20 ou HIL, aucun changement de permission, aucune publication Release.
