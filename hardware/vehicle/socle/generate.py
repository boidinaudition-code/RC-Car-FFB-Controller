"""Socle pour le capteur et le convertisseur, en mm.
Un fichier OBJ fourni en argument active la comparaison avec le modèle source.
"""

import cadquery as cq, numpy as np, trimesh, math, json, pathlib, sys, hashlib
from shapely.geometry import Polygon
from shapely.ops import unary_union

D = pathlib.Path(__file__).resolve().parent
P = D / "pieces"
P.mkdir(exist_ok=True)


def box(a, b, c, x=0, y=0, z=0):
    return (
        cq.Workplane("XY")
        .box(a, b, c, centered=(True, True, False))
        .translate((x, y, z))
    )


def roundbox(a, b, c, r, x=0, y=0, z=0):
    return box(a, b, c, x, y, z).edges("|Z").fillet(r)


def cyl(d, h, x=0, y=0, z=0):
    return cq.Workplane("XY").center(x, y).circle(d / 2).extrude(h).translate((0, 0, z))


def slot(x, y, l, w, a=0, h=8, z=-1):
    return (
        cq.Workplane("XY").center(x, y).slot2D(l, w, a).extrude(h).translate((0, 0, z))
    )


def poly(coords, h, z=0):
    return cq.Workplane("XY").polyline(coords).close().extrude(h).translate((0, 0, z))


def vol(a):
    return sum(s.Volume() for s in a.solids().vals())


def overlap(a, b):
    return vol(a.intersect(b))


def bbox(a):
    b = a.val().BoundingBox()
    return [round(x, 4) for x in (b.xlen, b.ylen, b.zlen)]


ANCH = [(0, -22), (0, 22)]
POSTS = [(x, y) for x in (-24, 24) for y in (-12.8, 12.8)]
IMX = -14
BUX = 14.5
Z0 = 3
LOW = 6.5
DECK = 19.5
IH = [(IMX - 10.16, 6.35), (IMX + 10.16, 6.35)]


# Anchor reference: body at z0; ears z7-11. No metal hardware below z0.
def mount_base():
    p = roundbox(57.4, 31.7, Z0, 3.8)
    for side in (-1, 1):
        # root lies inside lower reference contour, bridge/ear begins exactly at z7
        p = p.union(box(9.4, 4.3, 8, 0, side * 13.65, 3))
        p = p.union(
            poly(
                [
                    (-4.65, side * 15.3),
                    (4.65, side * 15.3),
                    (3.75, side * 22),
                    (-3.75, side * 22),
                ],
                4,
                7,
            )
        )
        p = p.union(cyl(7.8, 4, 0, side * 22, 7))
        p = p.cut(cyl(3.4, 6, 0, side * 22, 6))
    return p


def base():
    p = mount_base()
    for x, y in POSTS:
        p = p.union(cyl(5.8, DECK - Z0, x, y, Z0))
        p = p.union(
            box(
                4.5 if x < 0 and y < 0 else 9,
                2.2,
                7,
                -23.5 if x < 0 and y < 0 else math.copysign(20, x),
                math.copysign(14.4, y),
                Z0,
            )
        )
        p = p.cut(cyl(2.5, 6.0, x, y, DECK - 5.8))  # blind pilot, 5.8 mm available
    for x, y in IH:
        p = p.union(cyl(5, LOW - Z0, x, y, Z0))
        p = p.cut(cyl(1.7, 5.1, x, y, LOW - 4.9))  # M2 pilot; no underside breakout
    # Third support under unpopulated IMU PCB edge: confirm underside before tightening.
    p = p.union(box(5, 2.4, LOW - Z0, IMX, -6.8, Z0))
    # Two insulating supports for power board; no drilling of PCB.
    for x in (BUX - 6.5, BUX + 6.5):
        p = p.union(box(3, 10, LOW - Z0, x, 0, Z0))
    for y in (-11.6, 11.6):
        # Raised closed strap tunnels: no strap or buckle below the chassis seating plane.
        p = p.union(box(9, 4.6, 3.5, BUX, y, Z0))
        p = p.cut(box(6, 5.2, 1.8, BUX, y, Z0 + 0.55))
    # small cable tie reliefs as integral loops in middle of base, no underside ties
    # wire corridor between modules is narrow: route power outside right end and signal outside left.
    return p


parts = {"01_gabarit_interface_44": mount_base(), "02_socle_commande": base()}
refs = {
    "IMU": box(25.6, 17.8, 4.6, IMX, 0, LOW),
    "BUCK": box(22.5, 17.5, 8, BUX, 0, LOW),
}
checks = {}


def ck(n, ok, details=None):
    checks[n] = {"pass": bool(ok), "details": details}


for n, p in parts.items():
    ck(
        n + "_solid",
        p.val().isValid() and len(p.solids().vals()) == 1,
        {"bbox_mm": bbox(p), "volume_mm3": round(vol(p), 3)},
    )
    cq.exporters.export(p, str(P / (n + ".step")))
    cq.exporters.export(
        p, str(P / (n + ".stl")), tolerance=0.035, angularTolerance=0.15
    )
    q = cq.importers.importStep(str(P / (n + ".step")))
    ck(n + "_STEP", q.val().isValid() and abs(vol(q) - vol(p)) < 0.02)
    m = trimesh.load(P / (n + ".stl"), force="mesh")
    err = abs(m.volume - vol(p)) / vol(p)
    ck(
        n + "_STL",
        m.is_watertight
        and m.is_winding_consistent
        and m.body_count == 1
        and err < 0.015,
        {"relative_volume_error": err},
    )

basep = parts["02_socle_commande"]
report = {
    "checks": checks,
    "limitations": [
        "Relocated RX reference interface only. No D1 mount or physical validation."
    ],
}
if len(sys.argv) > 1:
    SRC = pathlib.Path(sys.argv[1])
    M = trimesh.load(SRC, file_type="obj", force="mesh", process=False)
    M.merge_vertices(merge_tex=True, merge_norm=True)
    # fit circles at representative horizontal mesh vertex planes, least squares
    fits = []
    for x, y, d, z in [
        (0, -22, 3.2, 7),
        (0, 22, 3.2, 7),
        (-33.33, 7.225, 2.6, 8),
        (33.33, -7.225, 2.6, 8),
    ]:
        v = M.vertices
        a = v[
            (abs(v[:, 2] - z) < 1e-6)
            & (abs(np.linalg.norm(v[:, :2] - [x, y], axis=1) - d / 2) < 0.01),
            :2,
        ]
        c = np.linalg.lstsq(
            np.c_[2 * a, np.ones(len(a))], (a * a).sum(axis=1), rcond=None
        )[0]
        r = math.sqrt(c[2] + c[0] ** 2 + c[1] ** 2)
        fits.append(
            {
                "center_xy_mm": c[:2].tolist(),
                "diameter_mm": 2 * r,
                "z_mm": z,
                "vertices": len(a),
            }
        )
        ck(
            "source_circle_" + str((x, y)),
            np.linalg.norm(c[:2] - [x, y]) < 0.001 and abs(2 * r - d) < 0.001,
        )
    ck(
        "source_mesh",
        M.is_watertight and M.body_count == 1,
        {
            "vertices": len(M.vertices),
            "faces": len(M.faces),
            "bounds_mm": M.bounds.tolist(),
        },
    )
    # compare lower outer silhouettes to original OBJ at cross sections. Not actual chassis collision test.
    mesh = trimesh.load(P / "02_socle_commande.stl", force="mesh")

    def outer(m, z):
        sec = m.section(plane_normal=[0, 0, 1], plane_origin=[0, 0, z])
        polys = [Polygon(a[:, :2]).buffer(0) for a in sec.discrete if len(a) > 3]
        return unary_union(polys)

    for z in [0.2, 2.8, 3.2, 5.2, 6.8, 7.2, 8.5, 10.8]:
        a, b = outer(mesh, z), outer(M, z)
        delta = a.difference(b.buffer(0.05)).area
        ck(
            "source_outer_z_" + str(z),
            delta < 0.1,
            {"outside_mm2_beyond_0.05mm": delta},
        )
    report["source_sha256"] = hashlib.sha256(SRC.read_bytes()).hexdigest()
    report["source_holes"] = fits
for x, y in ANCH:
    ck("M3_clearance_" + str(y), overlap(basep, cyl(3.2, 6, x, y, 6)) < 0.001)
    ck("M3_tool_base_" + str(y), overlap(basep, cyl(7, 40, x, y, 11)) < 0.001)
for x, y in POSTS:
    ck(
        "deck_pilot_" + str((x, y)),
        overlap(basep, cyl(2.4, 5.7, x, y, DECK - 5.7)) < 0.001,
    )
for x, y in IH:
    ck("IMU_pilot_" + str(x), overlap(basep, cyl(1.6, 4.8, x, y, LOW - 4.8)) < 0.001)
for name, ref in refs.items():
    for pn, part in [("base", basep)]:
        ck(name + "_" + pn, overlap(ref, part) < 0.001)
for y in (-11.6, 11.6):
    ck(
        "buck_strap_tunnel_" + str(y),
        overlap(basep, box(4.8, 4.5, 1.2, BUX, y, Z0 + 0.85)) < 0.001,
    )
# Lower component connector service envelopes representative only: no specific clone pads asserted.
# IMU opposite side and buck wire exit +X: validate clear horizontal approach above floor.
services = {
    "IMU_connecteur_y_neg": box(12, 9, 5, IMX, -13, LOW),
    "buck_sortie_x_pos": box(12, 8, 5, 31, 0, LOW),
}
for n, s in services.items():
    for pn, p in [("base", basep)]:
        ck(n + "_" + pn, overlap(p, s) < 0.001)
ck("lower_top_clearance", DECK - (LOW + 8) >= 5, DECK - (LOW + 8))
colors = {
    "socle": (0.24, 0.30, 0.34),
    "IMU": (0.12, 0.48, 0.30),
    "BUCK": (0.15, 0.35, 0.55),
}


def saveassembly(name, items):
    a = cq.Assembly(name=name)
    for n, p in items.items():
        a.add(p, name=n, color=cq.Color(*colors.get(n, (0.30, 0.32, 0.34))))
    a.save(str(D / (name + ".step")))


saveassembly(
    "00_implantation_ouverte",
    {"socle": basep, "IMU": refs["IMU"], "BUCK": refs["BUCK"]},
)

name = "00_implantation_ouverte"
q = cq.importers.importStep(str(D / (name + ".step")))
ck(
    name + "_reimport",
    all(s.isValid() for s in q.solids().vals()),
    {"solids": len(q.solids().vals())},
)
(D / "validation.json").write_text(json.dumps(report, indent=2))
errors = [k for k, v in checks.items() if not v["pass"]]
if errors:
    raise ValueError(errors)
print(f"Socle, {len(checks)} checks OK")
