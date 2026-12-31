"""Étude sur platine avant séparée. Pour la tour B, voir ../tour_b/README.md.

GM3 adapter geometry, mm; same nominal parts as delivered prototype.
Requires CadQuery. OEM GM3 pitch 41 x 8.5 mm; orientation and clearance diameter proposed.
"""

import cadquery as cq
from pathlib import Path

P = Path(__file__).parent / "pieces"
P.mkdir(exist_ok=True)
C = [(x, y) for x in (-5.5, 5.5) for y in (5, 14)]
A = [(-16.5, 4), (16.5, 4), (-22.35, 43.5), (22.35, 43.5)]
B = [(x, y) for x in (-27, 27) for y in (-27, -3)]
GIMBAL_HOLES = [(x, -12 + dy, 2.2) for x in (-20.5, 20.5) for dy in (-4.25, 4.25)]
GAP = 10.0
Z0 = 8.0
TH = 5.0
TOP = 3.5
Z1 = Z0 + TH + GAP


def box(w, l, h, x=0, y=0, z=0):
    return (
        cq.Workplane("XY")
        .box(w, l, h, centered=(True, True, False))
        .translate((x, y, z))
    )


def hole(d, h, x, y, z):
    return cq.Workplane("XY").center(x, y).circle(d / 2).extrude(h).translate((0, 0, z))


def roundbox(w, l, h, x, y, z, r=2):
    return box(w, l, h, x, y, z).edges("|Z").fillet(r)


def lower():
    p = roundbox(64, 53, TH, 0, -9.5, 0)
    for x in (-11, 11):
        p = p.union(roundbox(4, 34, 3, x, -14, TH, 1))
    for x, y in C + B:
        p = p.cut(hole(3.4, 12, x, y, -1))
    for x, y in A[:2]:
        p = p.cut(hole(8, 12, x, y, -1))
    for x in (-28, 28):
        p = p.cut(hole(3, 12, x, -15, -1))
    return p


def upper():
    p = roundbox(66, 52, TOP, 0, -12, 0)
    for x, y in B:
        p = p.cut(hole(3.4, TOP + 2, x, y, -1))
    for x in (-28, 28):
        p = p.cut(hole(3, TOP + 2, x, -15, -1))
    for x, y, d in GIMBAL_HOLES:
        p = p.cut(hole(d, TOP + 2, x, y, -1))
    return p


if __name__ == "__main__":
    for n, p in {
        "01_adaptateur_rigide": lower(),
        "02_platine_flottante_GM3": upper(),
    }.items():
        assert p.val().isValid() and len(p.solids().vals()) == 1
        cq.exporters.export(p, str(P / (n + ".step")))
        cq.exporters.export(
            p, str(P / (n + ".stl")), tolerance=0.03, angularTolerance=0.15
        )
