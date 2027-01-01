"""Vérification du kit B2 Mini à partir des exports publiés, sans logiciel de CAO."""
from itertools import product
from math import hypot
from pathlib import Path
import struct
import unittest
from zipfile import ZipFile

MINI = Path(__file__).resolve().parents[1] / 'hardware/vehicle/b2_mini'
PIECES = ('01_Plateau_ESP', '02_Berceau_Moonlight', '03_Pont_GM3',
          '05_Clip_Avatar_D', '05_Clip_Avatar_G', '07_Socle_M2')
CALES = {h: f'04_Cale_{h:02d}mm_x2' for h in (1, 2, 3, 4, 5, 7, 10)}
REGLAGE = ('00_Eprouvette', '00_Jauge_47_48', '00_Peigne_1a5', *CALES.values())


def sommets(nom):
    triangles = struct.iter_unpack('<12fH', (MINI / nom).read_bytes()[84:])
    return {t[i:i+3] for t in triangles for i in (3, 6, 9)}


class B2Mini(unittest.TestCase):
    def test_livraison(self):
        noms = {'Rustler-B2-Mini.pdf', 'LIRE-MOI.txt', 'Assemblages/Rustler-B2-Z36.step',
                'Assemblages/Rustler-B2-Z41.step'}
        for dossier, pieces in (('', PIECES), ('Reglage/', REGLAGE)):
            for piece, ext in product(pieces, ('step', 'stl')):
                noms.add(f'{dossier}{ext.upper()}/{piece}.{ext}')
        exports = {p.relative_to(MINI).as_posix() for p in MINI.rglob('*')
                   if p.suffix.lower() in ('.step', '.stl')}
        self.assertEqual(exports, {n for n in noms if n.endswith(('.step', '.stl'))})
        with ZipFile(MINI / 'Rustler-B2-Mini-STEP-STL.zip') as kit:
            self.assertCountEqual(kit.namelist(), ['Rustler-B2-Mini/' + n for n in noms])
            for nom in sorted(noms):
                with self.subTest(fichier=nom):
                    # La lecture intégrale vérifie aussi le CRC de chaque entrée.
                    contenu = kit.read('Rustler-B2-Mini/' + nom)
                    self.assertTrue(contenu == (MINI / nom).read_bytes(), nom)
                    if nom.endswith('.step'):
                        self.assertTrue(contenu.startswith(b'ISO-10303-21;'))
                        self.assertTrue(contenu.rstrip().endswith(b'END-ISO-10303-21;'))
                    elif nom.endswith('.stl'):
                        triangles, = struct.unpack_from('<I', contenu, 80)
                        self.assertGreater(triangles, 0)
                        self.assertEqual(len(contenu), 84 + 50 * triangles)
                    elif nom.endswith('.pdf'):
                        self.assertTrue(contenu.startswith(b'%PDF-'))
                        self.assertTrue(contenu.rstrip().endswith(b'%%EOF'))
        self.assertTrue((MINI / 'Rustler-B2-Mini.png').read_bytes().startswith(b'\x89PNG\r\n\x1a\n'))
        self.assertTrue((MINI / 'README.md').read_text(encoding='utf-8').strip())

    def test_pont_et_cales(self):
        x = [x for x, _, _ in sommets('STL/03_Pont_GM3.stl')]
        self.assertAlmostEqual(max(x) - min(x), 47, places=3)
        for hauteur, nom in CALES.items():
            with self.subTest(cale=nom):
                z = [z for _, _, z in sommets(f'Reglage/STL/{nom}.stl')]
                self.assertAlmostEqual(max(z) - min(z), hauteur, places=3)

    def test_inserts_m2(self):
        # Repères des STL centrés sur le plateau d'impression. Vérifier les quatre
        # quadrants à l'entrée et au fond de chaque logement Ø 3,2 × 5,2 mm.
        logements = {
            '07_Socle_M2': ((-12.8, 12.8), (-24, 24), 19.5),
            '01_Plateau_ESP': ((-15.5, 28.5), (0.125, 32.125), 7.5),
            '02_Berceau_Moonlight': ((-16.3, 16.3), (23.25,), 29),
        }
        for piece, (xs, ys, haut) in logements.items():
            points = sommets(f'STL/{piece}.stl')
            for x, y, z in product(xs, ys, (haut, haut - 5.2)):
                with self.subTest(piece=piece, centre=(x, y, z)):
                    anneau = {(u > x, v > y) for u, v, w in points
                              if abs(w - z) < 0.001 and abs(2 * hypot(u - x, v - y) - 3.2) < 0.001}
                    self.assertEqual(len(anneau), 4)
