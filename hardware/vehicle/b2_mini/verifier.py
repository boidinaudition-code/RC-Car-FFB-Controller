"""Vérifie les exports B2 Mini avec CadQuery 2.7 et la bibliothèque standard."""

from collections import Counter
from math import isclose, isfinite
from pathlib import Path
from struct import Struct, unpack_from

import cadquery as cq


DOSSIER = Path(__file__).resolve().parent
FACETTE = Struct("<12x9f2x")  # STL binaire, sans normale ni attribut


def controle(ok, message):
    if not ok:
        raise ValueError(message)


def lire_step(chemin, nombre):
    modele = cq.importers.importStep(str(chemin)).val()
    solides = modele.Solids()
    controle(modele.isValid(), f"{chemin.name} — STEP invalide")
    controle(len(solides) == nombre, f"{chemin.name} — {len(solides)} solides")
    return solides


def volume_stl(chemin):
    donnees = chemin.read_bytes()
    n = unpack_from("<I", donnees, 80)[0]
    controle(n and len(donnees) == 84 + n * FACETTE.size, f"{chemin.name} — taille STL")
    aretes = Counter()
    somme = 0.0
    z_min = float("inf")
    for xyz in FACETTE.iter_unpack(donnees[84:]):
        controle(all(map(isfinite, xyz)), f"{chemin.name} — coordonnées invalides")
        a, b, c = xyz[:3], xyz[3:6], xyz[6:]
        z_min = min(z_min, a[2], b[2], c[2])
        aretes.update(((a, b), (b, c), (c, a)))
        # Six fois le volume orienté du tétraèdre formé avec l'origine.
        u, v, w = (j - i for i, j in zip(a, b))
        x, y, z = (j - i for i, j in zip(a, c))
        nx, ny, nz = v * z - w * y, w * x - u * z, u * y - v * x
        controle(nx or ny or nz, f"{chemin.name} — triangle dégénéré")
        somme += a[0] * nx + a[1] * ny + a[2] * nz
    controle(
        all(n == 1 and (b, a) in aretes for (a, b), n in aretes.items()),
        f"{chemin.name} — maillage ouvert ou incohérent",
    )
    controle(abs(z_min) < 1e-5 and somme > 0, f"{chemin.name} — orientation ou plan Z0")
    return somme / 6


def verifier_pieces():
    ecarts = []
    for dossier, nombre in ((DOSSIER, 6), (DOSSIER / "Reglage", 10)):
        noms = {p.stem for p in (dossier / "STEP").glob("*.step")}
        stl = {p.stem for p in (dossier / "STL").glob("*.stl")}
        controle(noms == stl and len(noms) == nombre, f"{dossier.name} — inventaire")
        for nom in sorted(noms):
            piece, = lire_step(dossier / "STEP" / (nom + ".step"), 1)
            volume = volume_stl(dossier / "STL" / (nom + ".stl"))
            ecart = abs(volume / piece.Volume() - 1)
            controle(ecart < 0.001, f"{nom} — écart STL/STEP de {ecart:.4%}")
            ecarts.append(ecart)
            if nom == "07_Socle_M2":
                chemin = DOSSIER.parent / "socle" / "pieces" / "07_Socle_M2.step"
                socle, = lire_step(chemin, 1)
                for a, b in ((piece, socle), (socle, piece)):
                    reste = sum(s.Volume() for s in a.cut(b).Solids())
                    controle(reste < 1e-4, f"{nom} — socle différent de {reste:.6f} mm³")
    print(f"{len(ecarts)} couples STEP/STL — écart maximal {max(ecarts):.4%}, socle commun vérifié")


def verifier_assemblage(z, nombre):
    chemin = DOSSIER / "Assemblages" / f"Rustler-B2-Z{z}.step"
    solides = lire_step(chemin, nombre)
    boites = [(s, s.BoundingBox()) for s in solides]

    def trouver(nom, largeur, longueur, bas):
        # Identifier les références par leur géométrie, indépendamment de l'ordre STEP.
        candidats = [
            s for s, b in boites
            if abs(b.xlen - largeur) < 0.01 and abs(b.ylen - longueur) < 0.01
            and abs(b.zmin - bas) < 0.01
        ]
        controle(len(candidats) == 1, f"Z{z} — identification de {nom}")
        return candidats[0]

    renfort = trouver("6719", 89.4, 158.2, 31.95)
    gm3 = trouver("GM3", 47, 46, z)
    ventilateur = trouver("ventilateur", 25, 25, 21.3)
    pont = trouver("pont", 47, 51.8, 25.2)
    print(f"Z{z} — {nombre} solides")
    for nom, a, b, attendu in (
        ("6719 / GM3", renfort, gm3, 0.5),
        ("ventilateur / pont", ventilateur, pont, 1.3),
        ("ventilateur / GM3", ventilateur, gm3, z - 30.3),
    ):
        jeu = a.distance(b)
        controle(isclose(jeu, attendu, abs_tol=0.001), f"Z{z} — {nom} = {jeu:.4f} mm")
        print(f"  {nom} — {jeu:.3f} mm")


if __name__ == "__main__":
    verifier_pieces()
    verifier_assemblage(36, 36)
    verifier_assemblage(41, 38)
