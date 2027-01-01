"""Construit les tuiles RGB565 du CYD depuis les dessins Canvas."""
import argparse
import base64
import collections
import itertools
from pathlib import Path
import struct

from playwright.sync_api import sync_playwright

HERE = Path(__file__).resolve().parent
FONTS = [
    ("Inter", 400, "Inter_400Regular.ttf"),
    ("Inter", 700, "Inter_700Bold.ttf"),
    ("Barlow Condensed", 700, "BarlowCondensed_700Bold.ttf"),
]


def render(root, chrome):
    with sync_playwright() as pw:
        browser = pw.chromium.launch(
            executable_path=str(chrome.resolve()) if chrome else None,
            args=["--disable-gpu", "--font-render-hinting=none"],
        )
        page = browser.new_page(viewport={"width": 320, "height": 240})
        page.set_content('<!doctype html><meta charset="utf-8"><html lang="fr"><body></body></html>')
        for family, weight, name in FONTS:
            matches = list(root.rglob(name))
            if len(matches) != 1:
                raise ValueError(f"{name} doit être présent une seule fois dans {root}")
            data = base64.b64encode(matches[0].read_bytes()).decode()
            page.evaluate(
                """async ([face,weight,data]) => {
                const f = new FontFace(face, 'url(data:font/ttf;base64,'+data+')',
                                       {weight:String(weight)});
                await f.load();
                document.fonts.add(f);
                }""", [family, weight, data])
        for name in ("widgets.js", "atlas.js"):
            page.add_script_tag(path=str(HERE / name))
        result = page.evaluate("assets()")
        browser.close()
    if result["issues"]:
        raise ValueError(f"Débordement de texte : {result['issues']}")
    return result["sprites"]


def pack(groups, destination):
    # Chaque entrée référence la première ligne dans une table d'offsets.
    # Groupe et indice sont les deux clés des dessins dans pages.cpp.
    rows, items, rowtable = {}, {}, []
    colors = collections.Counter()
    for group, sprites in groups.items():
        data = []
        for x, y, w, h, encoded in sprites:
            raw = base64.b64decode(encoded)
            if len(raw) != 2*w*h or x < 0 or y < 0 or x+w > 320 or y+h > 240:
                raise ValueError(f"Tuile hors écran dans {group}")
            data.append([x, y, w, h, len(rowtable)])
            for i in range(h):
                line = raw[i*2*w:(i+1)*2*w]
                if line not in rows:
                    rgb = struct.unpack(f"<{w}H", line)
                    runs = [(c, len(list(g))) for c, g in itertools.groupby(rgb)]
                    rows[line] = (len(rows), runs)
                    colors.update(c for c, _ in runs)
                rowtable.append(rows[line][0])
        items[group] = data
    if len(rowtable) > 65535:
        raise ValueError("Trop de lignes pour les index uint16_t")
    palette = {c: i for i, (c, _) in enumerate(colors.most_common(222))}
    pixels, offsets = bytearray(), []
    for _, runs in rows.values():
        offsets.append(len(pixels))
        for c, n in runs:
            if n > 33:
                pixels.extend([254, n & 255, n >> 8])
            elif n > 1:
                pixels.append(220+n)
            if c in palette:
                pixels.append(palette[c])
            else:
                pixels.extend([255, c & 255, c >> 8])
    print(f"{len(rows)} lignes distinctes, {len(pixels)} octets de motifs.")
    with destination.open("w", encoding="utf-8", newline="\n") as f:
        print("// Rustler CYD. Motifs RGB565 compressés et lignes communes. Voir POLICES.txt.", file=f)

        def write(name, data, size=24):
            print("constexpr "+name+"[] = {", file=f)
            for j in range(0, len(data), size):
                print(" "+",".join(map(str, data[j:j+size]))+",", file=f)
            print("};", file=f)

        write("Color palette", list(palette))
        write("std::uint8_t pixelCode", pixels, 36)
        write("std::uint32_t starts", [offsets[n] for n in rowtable], 18)
        for name, group in items.items():
            write("Tile "+name, ["{"+",".join(map(str, v))+"}" for v in group], 5)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--fonts", type=Path, required=True, help="Dossier contenant les trois polices TTF")
    cli.add_argument("--chrome", type=Path, help="Chemin de Chromium si installé séparément")
    cli.add_argument("--out", type=Path, default=HERE.parent / "src" / "atlas.inc")
    args = cli.parse_args()
    pack(render(args.fonts, args.chrome), args.out)
