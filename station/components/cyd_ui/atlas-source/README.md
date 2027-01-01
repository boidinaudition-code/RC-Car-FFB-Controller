# Modifier l’affichage du Rustler

La compilation ESP-IDF lit directement `../src/atlas.inc`. Elle ne lance aucun outil de dessin. Les étapes ci-dessous servent à modifier la présentation ou les textes.

## Architecture

- `widgets.js` dessine les symboles, boutons et textes à 320 × 240 pixels.
- `atlas.js` découpe les zones indépendantes. Par exemple, la zone de gain varie par pas de 5 points, les jauges par pas de 1 point. L’ordre des variantes correspond aux indices utilisés dans `../src/pages.cpp`.
- `generate.py` convertit les pixels en RGB565, partage les lignes identiques et compresse les répétitions de couleurs. Le fichier livré contient 14 234 lignes distinctes et 817 014 octets de motifs, hors index.
- Sur le CYD, `../src/pages.cpp` assemble les éléments selon le dernier modèle UART. Les valeurs de diagnostic et l’angle de centrage sont composés chiffre par chiffre. `../src/render.cpp` réutilise un tampon de 320 × 8 pixels et ne transfère que les bandes modifiées.

## Régénération

Depuis ce dossier, utiliser Python 3, Playwright et Chromium. Les fichiers TTF ne sont nécessaires qu’à la régénération. Placer les trois polices ci-dessous dans un dossier de son choix. Les sous-dossiers sont parcourus automatiquement. Les licences et mentions d’origine sont dans `../POLICES.txt`.

| Fichier TTF | Empreinte SHA-256 de la référence |
| --- | --- |
| Inter_400Regular.ttf | a414b48aa577ef2c62ebb135341ddeef33ee26a4f5dc9f787f93c1aab08ebb50 |
| Inter_700Bold.ttf | fbe825cbfc749317f57a1433d3905aa9d3f388732fd29b8e8a36f34845e3bc3e |
| BarlowCondensed_700Bold.ttf | 53550669f93c07de6221e051905462f862066459eb50148268b5628104a58a30 |

```sh
python -m pip install playwright
python -m playwright install chromium
python generate.py --fonts /chemin/vers/les/polices
```

Le paramètre facultatif `--chrome /chemin/vers/chromium` choisit un exécutable déjà installé. Avec `--out autre.inc`, on peut comparer le résultat avant de remplacer le fichier du projet. Les références ont été générées sous Linux avec Chromium 141.0.7390.0 et Playwright 1.62.0. Une autre combinaison peut modifier le lissage des caractères.

## Vérification après modification

Depuis `station`, exécuter le test C++17 avec un compilateur hôte. La génération des PNG utilise aussi ImageMagick.

```sh
sh firmware/dashboard-cyd/tests/ecran.sh
sh firmware/dashboard-cyd/tests/ecran.sh --apercus ./apercus-cyd
```

Le test envoie les états sur le protocole UART, compare les rendus complets et partiels, vérifie les expirations et les priorités d’affichage. Si GNU sha256sum est installé, les 47 images obtenues sont comparées à `reference.sha256`. L’image 00 représente une station hors ligne, les images 01 à 40 reprennent la galerie validée et les images 41 à 46 illustrent des états complémentaires.

Après une modification volontaire de l’affichage, générer les nouvelles empreintes à part avec `sh firmware/dashboard-cyd/tests/ecran.sh --empreintes | tail -n 47 > nouvelles.sha256`. Remplacer les références après examen des différences, puis relancer le test avec les aperçus.
