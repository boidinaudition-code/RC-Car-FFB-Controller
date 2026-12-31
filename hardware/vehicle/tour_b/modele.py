"""Rustler 4x4 B, millimètres, CadQuery 2.7.0. Le script régénère les solides.

Dans le dossier source :
  python modele.py --alesage 3.2 --profondeur 5.2 --sortie mes_pieces
Le diamètre demandé est le diamètre DE POSE dans le plastique.
Les pièces exportées sont au niveau Z=0, dans leur orientation d'impression.
Les axes X et Y sont respectivement vers la gauche et l'arrière du véhicule.
"""

from pathlib import Path
import math, itertools, argparse
import cadquery as cq
from cadquery import Vector as V

PLOTS = list(itertools.product((-12.8, 12.8), (-24, 24)))
PILIERS = list(itertools.product((-28, 28), (-18, 18)))
VTX = list(itertools.product((-10, 10), (-10, 10)))
GM3 = list(itertools.product((-20.5, 20.5), (-4.25, 4.25)))
AR = [(-24.5, 25.4), (24.5, 25.4)]
AV = [(24.5, -25.4)]
ANCRAGES = [(x + u, y) for x, y in AR + AV for u in (-4, 4)]
ID = [
    "01_Plateau_D1",
    "02_Entretoise_18",
    "03_Platine_VTX_Fan9",
    "04_Pont_GM3",
    "05_Support_Avatar",
    "06_Support_ESP",
    "00_Eprouvette",
    "07_Socle_M2",
]
CLR = 2.4
VENTILATEUR = 9.0
HAUT = 26.0 + VENTILATEUR  # Espace entre le dessus de la platine et le dessous du pont
# Diamètres indiqués dans le guide, du côté avec méplat au côté arrondi.
TEST = [3.0, 3.1, 3.2, 3.3, 3.4]


def box(dx, dy, h, x=0, y=0, z=0, r=0):
    a = cq.Workplane("XY").box(dx, dy, h, centered=(True, True, False))
    if r:
        a = a.edges("|Z").fillet(r)
    return a.val().translate(V(x, y, z))


def cylinder(d, h, x=0, y=0, z=0):
    return cq.Solid.makeCylinder(d / 2, h, V(x, y, z))


def cone(d, e, h, x=0, y=0, z=0):
    return cq.Solid.makeCone(d / 2, e / 2, h, V(x, y, z))


def slot(dx, dy, x, y, h=18, z=-1):
    return (
        cq.Workplane("XY")
        .slot2D(max(dx, dy), min(dx, dy), 0 if dx >= dy else 90)
        .extrude(h)
        .val()
        .translate(V(x, y, z))
    )


def plate(h):
    # Chant arrondi et biseau de première couche sur le pourtour.
    return (
        cq.Workplane(obj=box(66, 58, h, r=5.5))
        .faces("<Z")
        .edges()
        .chamfer(0.30)
        .faces(">Z")
        .edges()
        .chamfer(0.4)
        .val()
    )


def one(a):
    s = a.clean().Solids()
    if len(s) != 1 or not s[0].isValid():
        raise ValueError("Géométrie invalide ou non monobloc")
    return s[0]


def arrow(z):
    # Repère en creux, pointe vers le BEC.
    return (
        cq.Workplane("XY")
        .polyline(
            [
                (-2.9, -23.25),
                (0, -26.85),
                (2.9, -23.25),
                (1.05, -23.25),
                (1.05, -20.3),
                (-1.05, -20.3),
                (-1.05, -23.25),
            ]
        )
        .close()
        .extrude(0.8)
        .val()
        .translate(V(0, 0, z - 0.45))
    )


def socle(d=3.2, depth=5.2):
    """07 — Reprise du socle de commande. Les quatre logements s’ouvrent vers +Z.
    X transversal. Avant -Y (BEC), arrière +Y (IMU), Z0 sous le plancher.
    """
    a = box(31.7, 57.4, 3, r=3.8)
    for s in (-1, 1):
        # Oreilles de fixation entre Z7 et Z11, entraxe 44, conservées.
        oreille = (
            cq.Workplane("XY")
            .polyline(
                [(s * 15.3, 4.65), (s * 15.3, -4.65), (s * 22, -3.75), (s * 22, 3.75)]
            )
            .close()
            .extrude(4)
            .val()
            .translate(V(0, 0, 7))
        )
        a = a.fuse(
            box(4.3, 9.4, 8, s * 13.65, 0, 3), oreille, cylinder(7.8, 4, 22 * s, 0, 7)
        )
        a = a.cut(cylinder(3.4, 6, 22 * s, 0, 6))
    for x, y in PLOTS:
        court = y > 0 and x < 0
        raidisseur = box(
            2.2,
            4.5 if court else 9,
            7,
            math.copysign(14.4, x),
            23.5 if court else math.copysign(20, y),
            3,
        )
        # Renfort limité à la tête des plots, sans toucher les appuis des cartes.
        fût = cylinder(5.8, 9.5, x, y, 3)
        tete = cone(5.8, 6.6, 1, x, y, 12.5).fuse(cylinder(6.6, 6, x, y, 13.5))
        a = a.fuse(fût, tete, raidisseur)
        a = a.cut(cylinder(d, depth + 0.2, x, y, 19.5 - depth))
    # Les deux petites fixations de l’IMU conservent leurs avant-trous.
    for y in (14 - 10.16, 14 + 10.16):
        a = a.fuse(cylinder(5, 3.5, 6.35, y, 3)).cut(cylinder(1.7, 5.1, 6.35, y, 1.6))
    a = a.fuse(box(2.4, 5, 3.5, -6.8, 14, 3))
    for y in (-21, -8):
        a = a.fuse(box(10, 3, 3.5, 0, y, 3))
    for x in (-11.6, 11.6):
        a = a.fuse(box(4.6, 9, 3.5, x, -14.5, 3)).cut(box(5.2, 6, 1.8, x, -14.5, 3.55))
    return one(a)


def tray(d_base=CLR):
    # Quatre vis traversantes vers les inserts du socle 07.
    a = plate(3)
    holes = [cylinder(d_base, 6, x, y, -1) for x, y in PLOTS]
    holes.extend(cylinder(CLR, 6, x, y, -1) for x, y in PILIERS)
    # Dégagements latéraux pour USB, antenne et faisceau, passages de liens.
    for side in (-1, 1):
        holes.append(box(16, 18.5, 6, side * 33.5, 0, -1, 3))
        holes.append(box(6.6, 11.0, 6, side * 18.6, 0, -1, 2.1))
        holes.append(slot(9, 3.1, side * 21.2, -23.4))
        holes.append(slot(9, 3.1, side * 21.2, 23.4))
        for sign in (-1, 1):
            holes.append(box(5.2, 2.8, 6, side * 9.5, sign * 16, -1, 0.85))
    holes += [box(10.2, 21, 6, 0, 0, -1, 2.7), slot(12, 5.6, 0, 22.5), arrow(3)]
    a = a.cut(*holes)
    pads = []
    for s in (-1, 1):
        # Supports isolants, ajustement de la longueur par les deux liens.
        pads.append(box(4.5, 14, 4.5, s * 9.5, 0, 3, 1.15))
        for t in (-1, 1):
            pads.append(box(4.2, 2.6, 6.1, s * 16.4, t * 14.45, 3, 0.8))
    return one(a.fuse(*pads))


def sleeve():
    a = cq.Workplane("XY").circle(4).extrude(18).edges("%Circle").chamfer(0.28).val()
    return one(a.cut(cylinder(2.6, 20, 0, 0, -1)))


def post(x, y, z, h=HAUT):
    return cone(9.4, 8, 0.95, x, y, z).fuse(cylinder(8, h - 0.95, x, y, z + 0.95))


def sockets(x, y, total, d, depth):
    return (
        cylinder(d, depth + 0.2, x, y, -0.2),
        cylinder(d, depth + 0.2, x, y, total - depth),
    )


def txplate(d, depth):
    a = plate(3.5)
    feet = [post(x, y, 3.5) for x, y in PILIERS]
    feet.extend(
        cone(7.5, 6.2, 0.7, x, y, 3.5).fuse(cylinder(6.2, 2.3, x, y, 4.2))
        for x, y in VTX
    )
    # Les trois embases d’antenne sont sur la platine rigide.
    for x, y in AR + AV:
        feet.append(box(14.55, 6.65, 3, x, y, 3.5, 2.9))
    a = a.fuse(*feet)
    h = [cylinder(d, depth + 0.2, x, y, 6.5 - depth) for x, y in ANCRAGES]
    h += [cylinder(CLR, 10, x, y, -1) for x, y in VTX]
    for x, y in PILIERS:
        h.extend(sockets(x, y, 3.5 + HAUT, d, depth))
    # Les quatre encoches donnent accès aux vis du plateau D1.
    for x, y in PLOTS:
        h.append(slot(8.4, 16, x, math.copysign(27.75, y)))
    # Fenêtres sous le radiateur, passages latéraux, retenues de câbles.
    h.append(box(10.6, 28, 8, 0, 0, -1, 3))
    for sign in [-1, 1]:
        h.append(box(7.6, 9, 8, 11.5 * sign, 0, -1, 2.25))
        h.append(box(6.6, 20, 8, 20.7 * sign, 0, -1, 2.4))
        h.append(box(12, 14, 8, 34 * sign, 0, -1, 3.5))
    h.append(slot(5.2, 2.8, -21.35, -20.6))
    h.extend([slot(11.5, 5.2, 0, 22.4), arrow(3.5)])
    return one(a.cut(*h))


def bridge():
    a = plate(3.5)
    feet = [box(6.8, 15.2, 3, 20.5 * s, 0, 3.5, 2.4) for s in (-1, 1)]
    a = a.fuse(*feet)
    h = [cylinder(CLR, 9, x, y, -1) for x, y in PILIERS + GM3]
    h += [
        box(29.6, 34, 8, 0, 0, -1, 4.8),
        box(13, 15, 8, 0, 29.75, -1, 3.3),
        arrow(3.5),
    ]
    for s in (-1, 1):
        h.append(box(13.2, 16, 8, 34.65 * s, 0, -1, 3.3))
        for t in [-1, 1]:
            h.append(box(6.8, 9.2, 8, 21.0 * s, 15.75 * t, -1, 2.4))
            h.append(slot(8.5, 2.8, 13.2 * s, 24 * t))
    return one(a.cut(*h))


def antenna():
    # Deux supports identiques. La gorge en V est ouverte vers l'arrière.
    foot = box(14.4, 19.5, 3.5, 0, 6.85, 0, 2.35)
    spine = box(10.8, 10.4, 20, 0, 11.4, 0, 1.35)
    a = foot.fuse(spine)
    # La racine du V reste ouverte en bas pour la descente du coaxial.
    vee = (
        cq.Workplane("XY")
        .polyline([(0, 13.8), (-5, 18.8), (5, 18.8)])
        .close()
        .extrude(24)
        .val()
        .translate(V(0, 0, -1))
    )
    holes = [cylinder(CLR, 8, s * 4, 0, -1) for s in (-1, 1)] + [vee]
    for z in [6.8, 15.9]:
        holes.append(box(19, 2.4, 3.4, 0, 10, z - 1.7))
    return one(a.cut(*holes))


def esp(passage=6.6, ep=2.4):
    # Patte avant gauche. Rondelle et écrou dans un lamage ouvert vers le haut.
    outline = [
        (-7.2, -2.9),
        (7.7, -2.9),
        (20, -3.6),
        (20, 12.6),
        (8.2, 2.9),
        (-7.2, 2.9),
    ]
    arm = (
        cq.Workplane("XY")
        .polyline(outline)
        .close()
        .extrude(3.5)
        .edges("|Z")
        .fillet(1.5)
        .val()
    )
    a = arm.fuse(cylinder(16.2, 3.5, 20, 4.5))
    holes = [cylinder(CLR, 7, x, 0, -1) for x in (-4, 4)]
    holes.extend([cylinder(passage, 7, 20, 4.5, -1), cylinder(12.4, 4, 20, 4.5, ep)])
    return one(a.cut(*holes))


def coupon(depth):
    # Deux faces, mêmes alésages que les colonnes. Coin coupé = petit diamètre.
    ht = max(13, 2 * depth + 2.5)
    a = box(52, 12, 3.5, r=1.6)
    notch = (
        cq.Workplane("XY")
        .polyline([(-28, -8), (-19, -8), (-28, 1)])
        .close()
        .extrude(6)
        .val()
    )
    a = a.cut(notch)
    h = []
    for i, d in enumerate(TEST):
        x = 10 * (i - 2)
        a = a.fuse(post(x, 0, 3.5, ht - 3.5))
        h.extend(sockets(x, 0, ht, d, depth))
    return one(a.cut(*h))


def rgb(c):
    return cq.Color(*(int(c[i : i + 2], 16) / 255 for i in [1, 3, 5]))


def save(a, root, name):
    f = root / "STEP" / (name + ".step")
    t = root / "STL" / (name + ".stl")
    cq.exporters.export(a, str(f))
    a.exportStl(str(t), tolerance=0.016, angularTolerance=0.105, relative=False)
    print(name, round(a.Volume() / 1000, 3), "cm3", flush=True)


def build(root, d, depth, base_d=CLR):
    if not (2.9 <= d <= 3.5 and 4.5 <= depth <= 5.4):
        raise ValueError("Vérifier diamètre et profondeur du logement")
    for p in ["STEP", "STL", "Assemblages"]:
        (root / p).mkdir(parents=True, exist_ok=True)
    parts = [
        tray(base_d),
        sleeve(),
        txplate(d, depth),
        bridge(),
        antenna(),
        esp(),
        coupon(depth),
        socle(d, depth),
    ]
    for n, s in zip(ID, parts):
        save(s, root, n)
    return parts


def layouts():
    return (
        [(7, 0, 0, 0, 0), (0, 0, 0, 19.5, 1)]
        + [(1, x, y, 22.5, 1) for x, y in PILIERS]
        + [(2, 0, 0, 40.5, 2), (3, 0, 0, 44.0 + HAUT, 4)]
        + [(4, x, y, 47.0, 3) for x, y in AR]
        + [(5, x, y, 47.0, 3) for x, y in AV]
    )


COLS = [
    "#3D7697",
    "#456277",
    "#DC7637",
    "#158678",
    "#CF9636",
    "#8666A0",
    "#FFFFFF",
    "#404F61",
]


def asm(parts, root):
    for exploded, filename in [(False, "Tour_B"), (True, "Tour_B_eclatee")]:
        group = cq.Assembly(name=filename)
        for j, (i, x, y, z, k) in enumerate(layouts()):
            if exploded:
                z += [18, 36, 54, 100, 73, 73, 0, 0][i]
                if i == 4:
                    y += 12
                if i == 5:
                    x += 12
            group.add(
                parts[i],
                loc=cq.Location(V(x, y, z)),
                name=ID[i] + "_" + str(j),
                color=rgb(COLS[i]),
            )
        group.export(str(root / "Assemblages" / (filename + ".step")))


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--alesage", type=float, default=3.2)
    ap.add_argument("--profondeur", type=float, default=5.2)
    ap.add_argument("--sortie", type=Path, default=Path("exports_B"))
    args = ap.parse_args()
    pieces = build(args.sortie, args.alesage, args.profondeur)
    asm(pieces, args.sortie)
