import cadquery as cq
from pathlib import Path
import math, json, itertools

P = Path(__file__).parent


def box(x, y, z, cx=0, cy=0, cz=0):
    return cq.Workplane("XY").box(x, y, z).translate((cx, cy, cz))


def rr(w, h, d, z=0, r=4, cx=0, cy=0):
    return (
        cq.Workplane("XY")
        .box(w, h, d, centered=(True, True, False))
        .edges("|Z")
        .fillet(r)
        .translate((cx, cy, z))
    )


def cyl(r, h, x=0, y=0, z=0):
    return cq.Workplane("XY").center(x, y).circle(r).extrude(h).translate((0, 0, z))


def loft(sections):
    return cq.Workplane(
        obj=cq.Solid.makeLoft(
            [
                rr(w, h, 1, z, r).faces("<Z").val().outerWire()
                for z, w, h, r in sections
            ],
            True,
        )
    )


def vol(s):
    return sum(t.Volume() for t in s.solids().vals())


def hy(r, h, x, y, z):
    return cyl(r, h).rotate((0, 0, 0), (1, 0, 0), -90).translate((x, y, z))


def slot(w, h, d, x, y, z):
    return (
        rr(w, h, d, 0, min(w / 2 - 0.05, 2.5))
        .rotate((0, 0, 0), (1, 0, 0), -90)
        .translate((x, y, z))
    )


# Local X across, Y up, Z rear to front. Dimensions mm.
outer = loft([(0, 98, 58, 8), (5, 102, 62, 8), (30.7, 104, 64, 8)])
inner = loft([(2.4, 93, 53, 5.5), (5, 97.4, 57.4, 5.7), (32, 99.4, 59.4, 5.7)])
body = outer.cut(inner)
cypts = [(x, y) for x in [-36, 42] for y in [-21, 21]]
for x, y in cypts:
    body = body.union(cyl(3.25, 22.9, x, y, 2.2)).cut(cyl(1.05, 6, x, y, 19.1))
coverpts = [(x, y) for x in [-41, 41] for y in [-28, 28]]
for x, y in coverpts:
    boss = (
        cyl(2.5, 28.6, x, y, 2.1)
        .union(box(5, 5, 28, x, y + math.copysign(2, y), 16.7))
        .intersect(outer)
    )
    body = body.union(boss).cut(cyl(1.05, 5.8, x, y, 24.9))
for y in [-12, 12]:
    body = body.union(box(56, 2, 4.2, 7, y, 4.4))
for x in [-10, 19]:
    for y in [-16, 16]:
        body = body.cut(rr(3.5, 6, 4, -0.5, 1.3, cx=x, cy=y))
body = body.cut(box(13, 23, 15, -49, 0, 13.3))
for x in [-25, -15, -5, 5, 15, 25]:
    for y in [-31, 31]:
        body = body.cut(box(4, 12, 3, x, y, 20.5))
mount = [(-16, -25), (16, -25)]
for x, y in mount:
    body = body.union(cyl(4.1, 3.8, x, y, 0.5)).cut(cyl(2.2, 6, x, y, -0.5))
bezel = loft([(30.7, 104, 64, 8), (33.5, 101, 61, 7)]).cut(
    loft([(30, 58.5, 43.8, 1.5), (31, 58.5, 43.8, 1.5), (34.5, 61.5, 46.5, 2)])
)
for x, y in coverpts:
    bezel = bezel.cut(cyl(1.4, 5, x, y, 30))
bezel = bezel.union(
    loft([(33.35, 76, 3.8, 1.7), (38.5, 70, 2.8, 1.3)]).translate((0, 27, 0))
)
cyd = rr(86, 50, 1.6, 25.1, 1.6, cx=3)
for x, y in cypts:
    cyd = cyd.cut(cyl(1.6, 3, x, y, 24.5))
rear = box(67, 32, 6.2, 3, 0, 22)
glass = rr(60, 44, 3.5, 26.7, 1)
s3 = box(63, 28, 1.6, 7, 0, 7.3)
s3comp = box(49, 24, 10, 2, 0, 13.1)
plug = box(18, 19, 10, -33.5, 0, 13.1)
# SMA/RP-SMA traversant generique, passage circulaire.
AX, AY = 32, -21.5
HOLE = 6.5
SEAT = 1.5
body = body.cut(cyl(6.0, 2.1, AX, AY, SEAT)).cut(cyl(HOLE / 2, 5, AX, AY, -1))
thread = cyl(3.175, 10, AX, AY, -8.5)
washer = cyl(5.1, 0.8, AX, AY, -0.8)
nut = (
    cq.Workplane("XY")
    .center(AX, AY)
    .polygon(6, 9.24)
    .extrude(2.2)
    .translate((0, 0, -3))
)
inside = cyl(5.5, 4.5, AX, AY, SEAT)
connector = thread.union(washer).union(nut).union(inside)
# Reserve pour amorce du coaxial, R10, chemin complet dependant de la carte reelle.
path = (
    cq.Workplane("XZ", origin=(0, AY, 0))
    .moveTo(AX, 6)
    .lineTo(AX, 8)
    .threePointArc((AX - 10 + 10 / math.sqrt(2), 8 + 10 / math.sqrt(2)), (AX - 10, 18))
    .lineTo(AX - 13, 18)
)
coax = cq.Workplane("XY", origin=(AX, AY, 6)).circle(0.9).sweep(path)
# Enveloppe externe d'une antenne coudee indicative, non imprimable.
antenna_base = cyl(5.5, 9, AX, AY, -17.5)
antenna_rod = cyl(4.5, 78).rotate((0, 0, 0), (1, 0, 0), -90).translate((AX, AY, -17.5))
antenna = antenna_base.union(antenna_rod).union(
    cq.Workplane(obj=cq.Solid.makeSphere(4.5)).translate((AX, AY + 78, -17.5))
)
refs = {
    "REF_CYD_PCB": cyd,
    "REF_CYD_DOS": rear,
    "REF_ECRAN": glass,
    "REF_S3_PCB": s3,
    "REF_S3_COMPOSANTS": s3comp,
    "REF_FICHE_SOUPLE": plug,
    "REF_CONNECTEUR_SMA": connector,
    "REF_AMORCE_COAX": coax,
    "REF_ANTENNE_INDICATIVE": antenna,
}
Y0, Z0, A = 92, 150, 70
install = lambda s: s.rotate((0, 0, 0), (1, 0, 0), A).translate((0, Y0, Z0))
foot_x = 36
foot_y = 78
pads = {
    f"05_patin_TPU_{side}": rr(20, 18, 3, 112, 3, cx=x, cy=foot_y)
    for side, x in [("G", -foot_x), ("D", foot_x)]
}
# Low, transverse bridge. Two feet only; open centre, no drilling of Logitech.
U = rr(88, 15, 5, 118.5, 4, cy=foot_y)
for x in [-foot_x, foot_x]:
    U = U.union(rr(17, 15, 8.5, 115, 3, cx=x, cy=foot_y))
    # Horizontal strap slots through the feet, not through the original case.
    U = U.cut(box(10.5, 19, 3.2, x, foot_y, 118.4))
# Direct 7 mm deep attachment plate against the back face, no sliders.
plate = install(rr(48, 12, 7, -7, 4, cy=-25))
# Reinforced short transition from bridge to back plate.
neck = rr(42, 14, 7, 118.5, 3, cy=88)
U = U.union(neck).union(plate).cut(install(outer))
for x, y in mount:
    U = U.cut(install(cyl(1.65, 11, x, y, -10)))
# Keep pads separate TPU parts.
parts = {
    "01_coque_compacte": body,
    "02_facade_casquette": bezel,
    "03_support_U_fixe": U,
    **pads,
}
colors = {
    "REF_CONNECTEUR_SMA": (0.72, 0.53, 0.19),
    "REF_AMORCE_COAX": (0.52, 0.39, 0.19),
    "REF_ANTENNE_INDICATIVE": (0.08, 0.09, 0.10),
    "01_coque_compacte": (0.13, 0.15, 0.17),
    "02_facade_casquette": (0.075, 0.085, 0.095),
    "REF_CYD_PCB": (0.73, 0.49, 0.09),
    "REF_ECRAN": (0.035, 0.075, 0.11),
    "REF_S3_PCB": (0.08, 0.35, 0.24),
    "03_support_U_fixe": (0.19, 0.21, 0.23),
    "05_patin_TPU_G": (0.30, 0.31, 0.32),
    "05_patin_TPU_D": (0.30, 0.31, 0.32),
}


def add(a, n, s):
    a.add(s, name=n, color=cq.Color(*colors.get(n, (0.12, 0.13, 0.14))))


report = {
    "assumptions": "Nominal electronics and connectors. Wheel base not modelled. No physical validation.",
    "position_fixed": {
        "Y0_mm": Y0,
        "Z0_mm": Z0,
        "screen_tilt_from_vertical_deg": 90 - A,
    },
    "pieces": {},
    "intersections_local_mm3": {},
    "intersections_world_mm3": {},
    "clearance_mm": {},
}
for n, s in parts.items():
    print(n, len(s.solids().vals()), s.val().isValid(), flush=True)
    assert len(s.solids().vals()) == 1 and s.val().isValid(), n
    cq.exporters.export(s, str(P / (n + ".step")))
    q = cq.importers.importStep(str(P / (n + ".step")))
    b = q.val().BoundingBox()
    report["pieces"][n] = {
        "solides": len(q.solids().vals()),
        "valide": q.val().isValid(),
        "dimensions_mm": [round(t, 3) for t in (b.xlen, b.ylen, b.zlen)],
        "volume_mm3": round(vol(q), 2),
    }
local = cq.Assembly(name="Boitier_V07")
add(local, "01_coque_compacte", body)
add(local, "02_facade_casquette", bezel)
for n, s in refs.items():
    add(local, n, s)
local.save(str(P / "00_boitier_assemblage.step"))
ps = {n: install(s) if n.startswith(("01", "02")) else s for n, s in parts.items()}
wr = {n: install(s) for n, s in refs.items()}
world = cq.Assembly(name="Station_V07")
for n, s in {**ps, **wr}.items():
    add(world, n, s)
world.save(str(P / "00_station_complete.step"))
for n, s in list(parts.items())[:2]:
    for m, t in refs.items():
        report["intersections_local_mm3"][n + " / " + m] = round(vol(s.intersect(t)), 5)
report["intersections_local_mm3"]["coque / facade"] = round(
    vol(body.intersect(bezel)), 5
)
for (n, s), (m, t) in itertools.combinations(ps.items(), 2):
    report["intersections_world_mm3"][n + " / " + m] = round(vol(s.intersect(t)), 5)
for n, s in wr.items():
    for m, t in {"03_support_U_fixe": U, **pads}.items():
        report["intersections_world_mm3"][n + " / " + m] = round(vol(s.intersect(t)), 5)
for n in ["REF_CONNECTEUR_SMA", "REF_AMORCE_COAX", "REF_ANTENNE_INDICATIVE"]:
    report["clearance_mm"][n + " / support"] = round(wr[n].val().distance(U.val()), 3)
report["mount_M4"] = {}
for x, y in mount:
    screw = cyl(2, 5, x, y, -0.4)
    pilot = install(cyl(1.6, 7, x, y, -7))
    report["mount_M4"][str(x)] = {
        "passage_coque_mm3": round(vol(screw.intersect(body)), 5),
        "passage_avant_taraudage_support_mm3": round(vol(pilot.intersect(U)), 5),
    }
report["enveloppe_boite_mm"] = [104, 64, 38.5]
report["jeu_nominal_entre_cartes_mm"] = round(rear.val().distance(s3comp.val()), 3)
report["cavite_brute_mm3"] = round(vol(outer.intersect(inner)), 2)
opened = cq.Assembly(name="Boitier_ouvert_V07")
add(opened, "01_coque_compacte", body)
for n, s in refs.items():
    add(opened, n, s)
opened.save(str(P / "08_boitier_ouvert.step"))
opened2 = cq.Assembly(name="Implantation_S3_V07")
add(opened2, "01_coque_compacte", body)
for n, s in refs.items():
    if n in [
        "REF_S3_PCB",
        "REF_S3_COMPOSANTS",
        "REF_FICHE_SOUPLE",
        "REF_CONNECTEUR_SMA",
        "REF_AMORCE_COAX",
        "REF_ANTENNE_INDICATIVE",
    ]:
        add(opened2, n, s)
opened2.save(str(P / "09_implantation_S3.step"))
coupon = (
    rr(20, 20, 2.4, 0, 3).cut(cyl(6, 1.5, 0, 0, 1.5)).cut(cyl(HOLE / 2, 4, 0, 0, -0.5))
)
cq.exporters.export(coupon, str(P / "10_coupon_SMA.step"))
rearasm = cq.Assembly(name="Coque_arriere_V07")
add(rearasm, "01_coque_compacte", body)
rearasm.save(str(P / "11_detail_coque_arriere.step"))
sup = cq.Assembly(name="Support_fixe_V07")
add(sup, "03_support_U_fixe", U)
for n, s in pads.items():
    add(sup, n, s)
sup.save(str(P / "12_support_avec_patins.step"))
report["reimportations"] = {}
for f in P.glob("*.step"):
    q = cq.importers.importStep(str(f))
    solids = q.solids().vals()
    report["reimportations"][f.name] = {
        "solides": len(solids),
        "tous_valides": all(s.isValid() for s in solids),
    }
(P / "validation.json").write_text(json.dumps(report, indent=2, ensure_ascii=False))
print(json.dumps(report, ensure_ascii=False), flush=True)
