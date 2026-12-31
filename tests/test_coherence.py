"""Vérifie les contrats communs aux deux compilateurs et les chemins des guides."""
from pathlib import Path
import re
import unittest
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[1]


class Coherence(unittest.TestCase):
    def test_contrats(self):
        def meme(a, b):
            self.assertEqual((ROOT / a).read_bytes().strip(), (ROOT / b).read_bytes().strip(), str(a))
        for fichier in (ROOT / 'd1/include').glob('*/*.hpp'):
            dossier = fichier.parent.name
            meme(fichier, ROOT / 'station/components' / dossier / 'include' / dossier / fichier.name)
        meme('d1/src/session.cpp', 'station/components/radio/session.cpp')
        meme('d1/src/codec.cpp', 'station/components/wire/codec.cpp')
        meme('d1/include/local_pair.hpp', 'station/firmware/station-s3/main/local_pair.hpp')
        meme('d1/tools/controle_image.py', 'controle_image.py')

    def test_guides(self):
        guides = [*ROOT.glob('*.md'), *(ROOT/'docs').rglob('*.md'), *(ROOT/'hardware').rglob('*.md')]
        for guide in sorted(guides):
            for lien in re.findall(r'\]\(([^)]+)\)', guide.read_text(encoding="utf-8")):
                if lien.startswith(('http://', 'https://')):
                    continue
                chemin, _, ancre = unquote(lien).partition('#')
                cible = guide.parent / chemin if chemin else guide
                with self.subTest(guide=str(guide.relative_to(ROOT)), lien=lien):
                    self.assertTrue(cible.exists(), str(cible))
                    if ancre and cible.suffix == '.md':
                        titres = re.findall(r'^#{1,6} +(.+)$', cible.read_text(encoding='utf-8'), re.M)
                        self.assertIn(ancre, {re.sub(r'[^\w -]', '', t.lower()).replace(' ', '-')
                                              for t in titres})

    def test_images(self):
        racine = ROOT / 'images'
        attendues = {ligne.split()[1] for ligne in (racine/'SHA256SUMS').read_text().splitlines()}
        self.assertEqual(attendues, {'S3.bin', 'D1.bin', 'bootloader.bin', 'partition-table.bin'})
        self.assertEqual(attendues, {p.name for p in racine.glob('*.bin')})
