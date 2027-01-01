"""Vérifie les contrats communs aux deux compilateurs et les chemins des guides."""
from hashlib import sha256
from pathlib import Path
import struct
import re
import unittest
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[1]


class Coherence(unittest.TestCase):
    def test_contrats(self):
        def meme(a, b):
            self.assertEqual((ROOT / a).read_bytes().strip(), (ROOT / b).read_bytes().strip(), str(a))
        communs = ROOT / 'd1/include'
        for nom in ('contracts/types.hpp', 'contracts/dashboard.hpp', 'radio/session.hpp', 'wire/codec.hpp'):
            self.assertTrue((communs / nom).is_file(), nom)
        for fichier in communs.glob('*/*.hpp'):
            dossier = fichier.parent.name
            meme(fichier, ROOT / 'station/components' / dossier / 'include' / dossier / fichier.name)
        meme('d1/src/session.cpp', 'station/components/radio/session.cpp')
        meme('d1/src/codec.cpp', 'station/components/wire/codec.cpp')
        meme('d1/include/local_pair.hpp', 'station/firmware/station-s3/main/local_pair.hpp')
        meme('d1/tools/controle_image.py', 'controle_image.py')

    def test_guides(self):
        guides = [*ROOT.glob('*.md'), *(ROOT/'docs').rglob('*.md'), *(ROOT/'hardware').rglob('*.md')]
        for guide in sorted(guides):
            contenu = guide.read_text(encoding='utf-8')
            liens = re.findall(r'\]\(([^)]+)\)', contenu)
            liens.extend(re.findall(r'''<(?:a|img)\b[^>]*?\b(?:href|src)=["']([^"']+)["']''', contenu, re.I))
            for lien in liens:
                if lien.startswith(('http://', 'https://')):
                    continue
                chemin, _, ancre = unquote(lien).partition('#')
                cible = guide.parent / chemin if chemin else guide
                with self.subTest(guide=str(guide.relative_to(ROOT)), lien=lien):
                    self.assertTrue(cible.exists(), str(cible))
                    if ancre and cible.suffix == '.md':
                        titres = re.findall(r'^#{1,6} +(.+)$', cible.read_text(encoding='utf-8'), re.M)
                        ancres = {re.sub(r'[^\w -]', '', t.lower()).replace(' ', '-') for t in titres}
                        ancres.update(re.findall(r'''<(?:a|h[1-6])\b[^>]*?\b(?:id|name)=["']([^"']+)["']''',
                                                 cible.read_text(encoding='utf-8'), re.I))
                        self.assertIn(ancre, ancres)

    def test_images(self):
        racine = ROOT / 'images'
        attendues = {'S3.bin', 'D1.bin', 'S3-init.bin', 'dashboard_cyd.bin'}
        lignes = (racine/'SHA256SUMS').read_text(encoding='ascii').splitlines()
        self.assertCountEqual([ligne.split()[1] for ligne in lignes], attendues)
        self.assertEqual(attendues, {p.name for p in racine.glob('*.bin')})
        for ligne in lignes:
            empreinte, nom = ligne.split()
            self.assertEqual(empreinte, sha256((racine / nom).read_bytes()).hexdigest(), nom)

    def test_initialisation_station(self):
        # Le chargeur et la table de référence restent aux mêmes adresses sur une S3 vierge.
        image = (ROOT / 'images/S3-init.bin').read_bytes()
        self.assertEqual(len(image), 0x8000 + 3072)
        self.assertEqual(sha256(image[:20928]).hexdigest(),
                         'c6dff81404593da1bf02cd3886fa3968db7f8d93b3adb22ea3ace7443d03d2d6')
        self.assertEqual(image[20928:0x8000], bytes([255]) * (0x8000 - 20928))
        self.assertEqual(sha256(image[0x8000:]).hexdigest(),
                         '5295e8c42d6fb5f95e4e8a185932c6191d27cfc5078322475347e40e71af815a')

    def test_galerie_cyd(self):
        ref = ROOT / 'station/firmware/dashboard-cyd/tests/reference.sha256'
        numeros = [Path(ligne.split()[1]).stem for ligne in ref.read_text(encoding='ascii').splitlines()]
        captures = list((ROOT / 'docs/cyd').glob('*.png'))
        self.assertCountEqual([p.stem.split('-')[0] for p in captures], numeros)
        for capture in captures:
            with capture.open('rb') as fichier:
                entete = fichier.read(24)
            self.assertEqual(entete[:8], b'\x89PNG\r\n\x1a\n', capture.name)
            self.assertEqual(struct.unpack('>II', entete[16:]), (320, 240), capture.name)
