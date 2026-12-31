"""Contrôles du kit publié, sans dépendance CAO ni accès au matériel."""
from itertools import product
from math import hypot
from pathlib import Path
import struct
import unittest
from zipfile import ZipFile

TOUR = Path(__file__).resolve().parents[1] / 'hardware/vehicle/tour_b'
PIECES = ('00_Eprouvette', '01_Plateau_D1', '02_Entretoise_18', '03_Platine_VTX_Fan9',
          '04_Pont_GM3', '05_Support_Avatar', '06_Support_ESP', '07_Socle_M2')


def export(numero, extension, dixiemes=32):
    dossier, suffixe = '', ''
    if dixiemes != 32:
        dossier = f'Variantes_{numero:02d}/'
        suffixe = f'_D3p{dixiemes - 30}'
    return f'{dossier}{extension.upper()}/{PIECES[numero]}{suffixe}.{extension}'


class TourB(unittest.TestCase):
    def setUp(self):
        self.kit = ZipFile(TOUR / 'Rustler-Tour-B-M2.zip')
        self.addCleanup(self.kit.close)

    def test_copies(self):
        noms = self.kit.namelist()
        self.assertEqual(len(noms), len(set(noms)))
        self.assertIsNone(self.kit.testzip())
        copies = {'Sources/modele.py': TOUR / 'modele.py'}
        for nom in ('Rustler-Guide-B.pdf', 'Rustler-Tour-B.png'):
            copies[nom] = TOUR / nom
        for ext in ('stl', 'step'):
            nom = export(7, ext)
            copies[nom] = TOUR.parent / 'socle/pieces' / Path(nom).name
        for nom, chemin in copies.items():
            self.assertTrue(self.kit.read(nom) == chemin.read_bytes(), f'Copie différente de {nom}')

    def test_exports(self):
        for i in range(len(PIECES)):
            for d in range(30, 35) if i in (3, 7) else (32,):
                with self.subTest(piece=i, diametre=d / 10):
                    step = self.kit.read(export(i, 'step', d)).strip()
                    self.assertTrue(step.startswith(b'ISO-10303-21;'))
                    self.assertTrue(step.endswith(b'END-ISO-10303-21;'))
                    stl = self.kit.read(export(i, 'stl', d))
                    triangles, = struct.unpack_from('<I', stl, 80)
                    self.assertGreater(triangles, 0)
                    self.assertEqual(len(stl), 84 + 50 * triangles)

    def test_inserts(self):
        # Vérifier les deux bords des 18 logements directement dans les maillages.
        supports = [(x, 25.4) for x in (-28.5, -20.5, 20.5, 28.5)] + [(20.5, -25.4), (28.5, -25.4)]
        colonnes = list(product((-28, 28), (-18, 18)))
        plots = list(product((-12.8, 12.8), (-24, 24)))
        trous = {3: [(colonnes, (0, 5.2, 33.3, 38.5)), (supports, (1.3, 6.5))],
                 7: [(plots, (14.3, 19.5))]}
        for i, groupes in trous.items():
            for d in range(30, 35):
                nom = export(i, 'stl', d)
                triangles = struct.iter_unpack('<12fH', self.kit.read(nom)[84:])
                couches = {}
                for t in triangles:
                    for k in (3, 6, 9):
                        u, v, z = t[k:k+3]
                        couches.setdefault(round(z, 3), set()).add((u, v))
                for axes, hauteurs in groupes:
                    for (x, y), z in product(axes, hauteurs):
                        with self.subTest(stl=nom, centre=(x, y, z)):
                            # Un cercle doit occuper les quatre quadrants à la cote prévue.
                            anneau = {(u > x, v > y) for u, v in couches[z]
                                      if abs(2 * hypot(u - x, v - y) - d / 10) < 0.001}
                            self.assertEqual(len(anneau), 4)
