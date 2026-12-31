"""Contrôle CAO de l'archive publiée. Exécuter avec les dépendances de hardware/."""

from io import BytesIO
from itertools import combinations, product
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

import cadquery as cq
import numpy as np
import trimesh

from modele import ID, TEST, build

DOSSIER = Path(__file__).resolve().parent


def controle(ok, cause):
    if not ok:
        raise ValueError(cause)


def step(archive, nom, travail):
    # Ne pas extraire l'arborescence du ZIP dans le dépôt.
    fichier = travail / "controle.step"
    fichier.write_bytes(archive.read(nom))
    piece = cq.importers.importStep(str(fichier)).val()
    controle(piece.isValid(), f"STEP invalide dans {nom}")
    return piece


def alesages(piece, points, diametre, hauteurs, nom):
    cercles = np.array(
        [
            (*e.arcCenter().toTuple(), 2 * e.radius())
            for e in piece.Edges()
            if e.geomType() == "CIRCLE"
        ]
    )
    for (x, y), z in product(points, hauteurs):
        attendu = (x, y, z, diametre)
        controle(
            np.isclose(cercles, attendu, atol=1e-5, rtol=0).all(axis=1).any(),
            f"{nom} — cercle absent (x, y, z, diamètre) {attendu}",
        )


def verifier_trous(piece, numero, d, nom):
    plots = list(product((-12.8, 12.8), (-24, 24)))
    colonnes = list(product((-28, 28), (-18, 18)))
    if numero == 7:
        alesages(piece, plots, d, (14.3, 19.5), nom)
        alesages(piece, plots, 6.6, (13.5, 19.5), nom)
        alesages(piece, [(-22, 0), (22, 0)], 3.4, (7, 11), nom)
        alesages(piece, [(6.35, 3.84), (6.35, 24.16)], 1.7, (1.6, 6.5), nom)
    elif numero == 3:
        alesages(piece, colonnes, d, (0, 5.2, 33.3, 38.5), nom)
        antennes = [(x, 25.4) for x in (-28.5, -20.5, 20.5, 28.5)]
        alesages(piece, antennes + [(20.5, -25.4), (28.5, -25.4)], d, (1.3, 6.5), nom)
        alesages(piece, product((-10, 10), repeat=2), 2.4, (0, 6.5), nom)
    elif numero == 1:
        alesages(piece, plots + colonnes, 2.4, (0, 3), nom)
    elif numero == 2:
        alesages(piece, [(0, 0)], 2.6, (0, 18), nom)
    elif numero == 4:
        alesages(piece, colonnes, 2.4, (0, 3.5), nom)
        alesages(piece, product((-20.5, 20.5), (-4.25, 4.25)), 2.4, (0, 6.5), nom)
        # 25 × 25 centrés, de la face inférieure du pont au GM3.
        passage = cq.Solid.makeBox(25, 25, 6.5, cq.Vector(-12.5, -12.5, 0))
        controle(piece.intersect(passage).Volume() < 1e-4, "Ventilateur masqué")
    elif numero in (5, 6):
        alesages(piece, [(-4, 0), (4, 0)], 2.4, (0, 3.5), nom)
        if numero == 6:
            alesages(piece, [(20, 4.5)], 6.6, (0, 2.4), nom)
            alesages(piece, [(20, 4.5)], 12.4, (2.4, 3.5), nom)
    elif numero == 0:
        for i, d_essai in enumerate(TEST):
            alesages(piece, [(10 * (i - 2), 0)], d_essai, (0, 5.2, 7.8, 13), nom)


def verifier_assemblage(piece, nom, nombre):
    solides = piece.Solids()
    controle(len(solides) == nombre, f"{nom} — {len(solides)} solides")
    boites = [(s, s.BoundingBox()) for s in solides]
    for (a, ba), (b, bb) in combinations(boites, 2):
        if any(
            getattr(ba, axe + "max") <= getattr(bb, axe + "min") + 1e-6
            or getattr(bb, axe + "max") <= getattr(ba, axe + "min") + 1e-6
            for axe in "xyz"
        ):
            continue
        v = sum(s.Volume() for s in a.intersect(b).Solids())
        controle(v < 1e-4, f"{nom} — interférence de {v:.6f} mm³")
    print(f"{nom} — {nombre} solides sans interférence volumique")


def verifier(archive, travail):
    # Comparer la régénération nominale aux exports livrés, indépendamment des dates STEP.
    generes = dict(zip(ID, build(travail, 3.2, 5.2)))
    for reference in ID:
        numero = int(reference[:2])
        for d in TEST if numero in (3, 7) else (3.2,):
            dossier = "" if d == 3.2 else f"Variantes_{numero:02d}/"
            nom = reference if d == 3.2 else reference + "_D" + str(d).replace(".", "p")
            piece = step(archive, f"{dossier}STEP/{nom}.step", travail)
            controle(len(piece.Solids()) == 1, nom)
            verifier_trous(piece, numero, d, nom)
            if d == 3.2:
                controle(
                    abs(generes[nom].Volume() - piece.Volume()) < 0.01,
                    f"{nom} — volume différent après régénération",
                )
            stl = trimesh.load(
                BytesIO(archive.read(f"{dossier}STL/{nom}.stl")), file_type="stl"
            )
            controle(
                stl.is_volume and stl.body_count == 1 and abs(stl.bounds[0, 2]) < 1e-5,
                nom,
            )
            controle(
                abs(stl.volume / piece.Volume() - 1) < 0.003, f"{nom} — écart STL/STEP"
            )
    for nom, nombre in (
        ("Tour_B", 11),
        ("Tour_B_eclatee", 11),
        ("Tour_B_implantation", 74),
    ):
        piece = step(archive, f"Assemblages/{nom}.step", travail)
        verifier_assemblage(piece, nom, nombre)
    for nom, nombre in (("01_Rigides_9_pieces_D3p2", 9), ("02_TPU_2_supports", 2)):
        lot = trimesh.load(
            BytesIO(archive.read(f"Impression_groupee/{nom}.stl")), file_type="stl"
        )
        controle(lot.is_volume and lot.body_count == nombre, nom)
    print("Tour B — 16 couples STEP/STL, 3 assemblages et 2 lots contrôlés")


if __name__ == "__main__":
    with (
        TemporaryDirectory() as temp,
        ZipFile(DOSSIER / "Rustler-Tour-B-M2.zip") as archive,
    ):
        verifier(archive, Path(temp))
