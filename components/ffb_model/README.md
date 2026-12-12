# DEV-09 — Modèle FFB pur C++17

Implémentation de `docs/force-feedback.md` (modèle v1 inchangé) et de
l'enveloppe numérique v4. Aucune I/O, allocation dynamique, horloge système,
commande servo, NVS ou dépendance de transport. Les états du modèle doivent
rester dans la RAM interne avec la tâche critique lors de l'intégration.

## API et responsabilités

- `rc::ffb::Model` utilise par défaut `Envelope::LiveV4`.
- `step(contracts::FfbInput)` consomme le DTO v5 gelé : axe volant entier
  calibré **avant expo**, IMU SI déjà corrigée/anti-aliasée, validités RX/âge/HID/IMU
  indépendantes, âges et horloge locale u32. Les six canaux IMU doivent être finis.
- `step(ffb::Input)` est le même calcul avec doubles, utile pour rejouer la
  précision stockée dans les fixtures (sans requantifier arbitrairement x ou SI).
- `FfbOutput` reste le type commun : consigne i16 millièmes, validité,
  saturation et `stop_requested`. `trace()` expose les cinq contributions,
  gate, fraîcheur, dynamique protégée, somme brute, plafond entier, commande
  continue et dérivée filtrée. Il ne contient pas une mesure de couple physique.
- Gain et effets sont validés sur la grille des tables communes ; le plafond
  est validé par ID12. Coefficients = pleines échelles × pourcentage / 1e8.
  Le plafond entier vaut `cap_permille * gain_pct / 100` par division entière.
  Quantification vers zéro puis clamp entier final ; jamais de réinjection
  de l'entier dans l'accumulateur continu.
- `allowed=false` est prioritaire sur toute entrée invalide : zéro, arrêt demandé,
  état effacé. Défaut/NaN/Inf/overflow filtre/dt hors [1,30]/RX>=150/IMU>=30 :
  zéro invalide, arrêt demandé et reset. Premier tick autorisé : zéro.
  Le modèle **ne latch pas les fautes** et n'autorise aucun ARM : DEV-04/18
  doit retirer `allowed`, latch le défaut et exiger le nouveau geste prévu.
  `stop_requested` exige purge/arrêt prioritaire du writer DEV-07, hors file.

## Transition v4

Après le dernier tick sain, appeler
`begin_transition(target_settings, last_input.now_ms, qualified)` une seule fois.
Un appel non qualifié, désynchronisé, avant initialisation, avec réglage invalide,
ou durant une transition retourne `false` sans changer l'état (BUSY durant blend).
Au tick suivant fournir les réglages **cibles** dans `FfbInput.settings` ; une baisse
de gain reste possible pendant le blend. Changer les cinq effets de la cible
pendant le blend est une faute, jamais un second switch implicite.

Les cinq coefficients interpolent linéairement en 500 ms, sans reset des filtres,
de la dérivée, de l'activité ou de l'accumulateur. Le gain cible fournit le plafond
immédiatement ; la sortie applique `live_ramp` avant quantification : hausse de
magnitude 0,05/s, baisse immédiate, un tick à zéro lors d'une inversion, clamp final.
Le tick de fin à 500 ms reste limité à 0,05/s. Hors transition, le v1 reste à 1,5/s.
Une hausse de gain observée utilise également 0,05/s jusqu'à atteinte de la cible ;
OFF/faute annule tout. Le gain cible ne relève jamais le cap fourni.

**La qualification est une précondition externe**, pas une preuve produite par
le booléen : DEV-14/15/18 vérifie NORMAL, identités, révision, source/cible, cap,
backend/plage et au plus un pas +5/250 ms sans file. Le modèle ne possède ni ces
preuves ni la préférence/marqueur. Une qualification perdue doit retirer `allowed`
au même tick. Hors switch qualifié, éditer les coefficients seulement désarmé,
avec sortie nulle puis `reset()`. Aucun certificat ni essai matériel n'est simulé.

`Envelope::HistoricalV1` est réservé au rejeu figé v1 : même chaîne de calcul,
slew historique et pas de transition live. Ne pas l'utiliser pour contourner
les règles v4 en conduite.

## Vérification reproductible

À la racine :

```sh
cmake -S tests/native/ffb_model -B build/ffb
cmake --build build/ffb
ctest --test-dir build/ffb --output-on-failure
python3 tests/native/ffb_model/check_replay.py build/ffb/ffb_probe
```

Python stdlib sert seulement à charger les fixtures et piloter le binaire C++ ;
aucun Node, parseur JSON ou package tiers embarqué. Aucun oracle n'est régénéré.
Les flottants sont comparés à 1e-6 ; écart entier d'un millième admis uniquement
si l'accumulateur continu est à une frontière entière (tolérance 1e-5 millième),
jamais sur les zéros de sécurité, plafonds, validités ou drapeaux. Le test vérifie
les sorties C++ à chaque tick, pics et ticks saturés par profil, puis les comparaisons
à gain identique 30 % et le stress déterministe seed `0x5a17c9e3`.

Résultats locaux sur GCC 14.2.0, CMake 3.31.6, Python 3.14.9 :

- 14 traces / 2 754 ticks, toutes contributions v1 comparées au registre figé.
- Les 18 assertions historiques se répartissent en 12 sur les traces natives,
  4 tests C++ isolés (wrap/NaN/dt zéro/âge IMU), et 2 calculs mathématiques
  anti-alias Python. Ces deux derniers **ne valident pas le pipeline IMU DEV-10**.
- 42 replays profils / 8 262 ticks ; 34 assertions réparties en 32 sur les sorties
  natives (dont stress borné 9 000 ticks) et 2 invariants des fixtures de courbes
  historiques offline. **Pas d'implémentation des courbes véhicule ici** (DEV-18).
- Tests C++ supplémentaires : grilles invalides, chaque NaN/Inf, overflow interne,
  dt 1/30/31, limites dyn/texture, tous gains par pas 5 et caps 0/50/150,
  effets nuls, garde d'assistance, hystérésis, âges, adaptateur du contrat,
  blend des cinq effets et conservation filtres/activité, wrap durant blend,
  refus sans qualification/BUSY, arrêt et baisse durant blend, rampe fractionnaire.
- Deux tests CTest FFB verts, également avec UBSan et float-cast-overflow ; les
  quatre CTest natifs du socle restent verts. Préflight et référence politique v4
  (86 cas, 238 assertions de champs, 109 contrôles rampe) verts, **hors produit**.
- Traduction du composant compilée sans avertissement pour Xtensa esp32s3 et
  esp32 avec `esp-14.2.0_20241119`. Ce ne sont **pas trois builds firmware**.

Les traces conservent la saturation historique : ne pas relever le cap pour la
masquer (notamment rotation rapide). Les taux exacts et pics sont dans les fixtures
comparées ; absence de saturation de somme ne signifie pas absence de clamp dynamique.

## Limites et handoff DEV-18 / DEV-19

Aucun firmware complet ni CI de ce candidat, USB, radio, matériel ou stabilité
mécanique validé. Docker inaccessible ; tentative d'activation ESP-IDF v5.4.2
échouée (`rich` absent de son venv). Les deux compilations Xtensa directes ne
remplacent pas cette vérification. Pas de flash et aucun plafond >50 qualifié.

Le CMake du composant est fourni pour IDF. Le harnais CMake est autonome : ajout
du hook dans `tests/native/CMakeLists.txt` et CI à coordonner avec l'intégrateur,
ce fichier partagé n'étant pas édité dans ce lot concurrent. Jean Vérif doit relire
le candidat local avant tout push (`VALIDATION_OK`). DEV-18 compose le modèle avec
sécurité et writer unique ; DEV-19 réutilise exactement ce composant (pas de copie
Python de production), en journalisant les contributions et la provenance synthétique.
