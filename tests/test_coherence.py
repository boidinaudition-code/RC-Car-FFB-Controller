"""Vérifie les contrats communs aux deux compilateurs et les chemins des guides."""
from pathlib import Path
import re
import unittest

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
        for guide in (ROOT/'README.md', ROOT/'AGENTS.md', ROOT/'hardware/README.md', *sorted((ROOT/'docs').glob('*.md'))):
            for lien in re.findall(r'\]\(([^)]+)\)', guide.read_text(encoding="utf-8")):
                if not lien.startswith(('http://', 'https://', '#')):
                    self.assertTrue((guide.parent / lien.split('#')[0]).exists(), f'{guide.name} -> {lien}')

    def test_images(self):
        racine = ROOT / 'images'
        attendues = {ligne.split()[1] for ligne in (racine/'SHA256SUMS').read_text().splitlines()}
        self.assertEqual(attendues, {'S3.bin', 'D1.bin', 'bootloader.bin', 'partition-table.bin'})
        self.assertEqual(attendues, {p.name for p in racine.glob('*.bin')})
