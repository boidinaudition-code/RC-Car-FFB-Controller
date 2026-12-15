# Banc IMU → station, console USB en lecture seule

Deux projets **exclusifs** ESP32-S3. Ils ne démarrent pas la conduite. `firmware/car`, `firmware/station-s3` et le [banc USB sans radio](../car/bench/README.md) restent les projets habituels. Aucun chemin de commande applicative en retour ; un ACK MAC Wi-Fi n'est pas une réponse applicative.

## Vérifier sans matériel

Depuis la racine, dans l'environnement ESP-IDF v5.4.2 :

```sh
for role in car station; do
  out="$PWD/build/radio-bench-$role"
  idf.py -C "firmware/imu-radio-bench/$role" -B "$out" -D IDF_TARGET=esp32s3 -D SDKCONFIG="$out/sdkconfig" build || exit 1
done
cmake -S tests/native -B build/native && cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

Sans provisioning les deux images s'arrêtent **avant** l'initialisation Wi-Fi. Pour une campagne autorisée : répertoire local distinct par rôle, hors Git, passé avec `-D BENCH_PAIRING_DIR=/chemin/absolu`. Il contient `bench_pairing_local.hpp` définissant `inline void load_bench_pairing(rc::radio::LocalPairing& pair)`. Fournir la MAC unicast du pair opposé, le même canal fixe et les mêmes PMK/LMK aléatoires distinctes de 16 octets ; renseigner les quatre attestations locales seulement si vérifiées. Ne jamais journaliser, commiter ou distribuer ce fichier ni les images provisionnées. Aucun appairage réseau ni repli broadcast. Adresse I²C de build `0x6a` (ou `-D CAR_IMU_ADDRESS=0x6b` pour un strap identifié).

## Procédure réservée à l'opérateur, non exécutée

1. Vérifier autorisation, cartes, alimentation USB sans réinjection et câblage IMU selon le [profil matériel](../../hardware/BOARD_PROFILE.md). Banc isolé : aucune traction, ESC, servo, sortie FFB, DFGT, batterie ni CYD raccordés. Ce lot ne donne pas d'autorisation de flash.
2. Sur un banc déjà préparé, ouvrir en lecture seule la console **USB Serial/JTAG native de la station**. Au départ ou en silence : `link=lost sample=none`. Vérifier ensuite une ligne `accel_m_s2` et `gyro_rad_s` : axes du capteur, gravité incluse, non calibrés pour la conduite. Ne pas interpréter le terminal déconnecté ou figé comme une mesure courante.
3. Lors d'un essai de silence radio autorisé, attendre `link=lost`, sans chiffres. Le retour des trames d'indisponibilité indique `sensor=unavailable sample=none`, pas le retour d'une mesure. Vérifier qu'une **nouvelle acquisition** seule redonne deux triplets. Préparer une configuration sans capteur hors tension pour l'essai d'indisponibilité ; pas de débranchement à chaud. Archiver les deux consoles, la configuration non secrète, le SHA et les limites observées.

## Sens de la fraîcheur

La voiture réutilise la fenêtre du banc USB (discard, bits neufs des deux capteurs, durée <50 ms et mêmes gardes de saturation). Pas de cache ni de retransmission applicative si ESP-NOW est occupé. Une erreur de lecture invalide les deux triplets ; la voiture retente après une pause de 200 ms, sauf échec de fermeture du bus. Une trame `IB` version 1 (42 octets LE, CRC16 existant, boot aléatoire, séquence croissante, six entiers en milli-unités SI) est propre au banc, pas au codec v5 de conduite. Les champs numériques sont nuls sur indisponibilité. Le CRC ne remplace pas le pair chiffré.

La station horodate au callback RX, pas à l'affichage. À partir de 500 ms depuis la dernière trame admise, le prochain poll retire les chiffres. Doublon, réordre et trame invalide ne renouvellent pas ce délai. La station conserve le boot et le dernier numéro après perte. Après reboot voiture, redémarrer aussi la station pour une nouvelle campagne ; pas de bascule automatique entre boots. Le délai de 500 ms est propre à ce banc à ~5 Hz : **ni délai de conduite, ni borne absolue acquisition→USB**. Les horloges ne sont pas synchronisées ; la latence avant le callback RX, la radio, la console physique et le retrait dans un lecteur externe restent à qualifier. Les anciennes lignes restent dans l'historique du terminal.
