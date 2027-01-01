"""Génération hors ligne et lecture par le même code que G29.cmd. Données fictives."""
from contextlib import redirect_stderr, redirect_stdout
import io
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import banc
import installation
from tools import rc_pair as pair


class Appairage(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.out = Path(temp.name) / "RC-local"
        self.path = self.out / pair.HEADER
        self.s = "02:00:00:00:00:01"
        self.d = "02:00:00:00:00:02"
        self.args = ["--station-mac", self.s, "--car-mac", self.d, "--channel", "6",
                     "--out", str(self.out), "--bench-isolated"]
        self.draw = patch.object(pair.secrets, "token_bytes", side_effect=[bytes(range(16)), bytes(range(16, 32))])
        self.rng = self.draw.start()
        self.addCleanup(self.draw.stop)

    def cli(self, args):
        result = io.StringIO()
        with redirect_stdout(result), redirect_stderr(result):
            pair.main(args)
        return result.getvalue()

    def test_paire_et_relecture(self):
        log = self.cli(self.args)
        self.assertNotIn(self.s, log)
        self.assertNotIn(self.d, log)
        self.assertNotIn(self.path.read_text(), log)
        if os.name == "posix":
            self.assertEqual(self.path.stat().st_mode & 0o077, 0)
        data = banc.lire_paire(self.path)
        self.assertEqual(data, pair.mac(self.s) + pair.mac(self.d) + bytes([6]) + bytes(range(32)))
        for mode in (0, 1):
            sector = installation.secteur_paire(data, mode)
            self.assertEqual(sector[:54], b"RC6PAIR1" + data + bytes([mode]))
            self.assertEqual(len(sector), 4096)
        original = self.path.read_bytes()
        self.cli(self.args)
        self.assertEqual(self.rng.call_count, 2)
        with self.assertRaises(SystemExit):
            self.cli([arg if arg != "6" else "1" for arg in self.args])
        self.assertEqual(self.path.read_bytes(), original)

    def test_images_en_place_et_secteurs_vierges(self):
        # État juste avant G29.cmd après la pose des images sur deux cartes neuves.
        self.cli(self.args)
        data = banc.lire_paire(self.path)
        sectors = tuple(installation.secteur_paire(data, mode) for mode in (0, 1))
        d1, s3, _ = installation._images()
        initialisation = (installation.BASE / "images" / "S3-init.bin").read_bytes()
        table = initialisation[installation.TABLE:]
        capacity = installation._factory(table.ljust(4096, b"\xff"), len(s3))
        self.assertEqual(installation.FACTORY + capacity - 4096, 0x186000)
        for app, offset, known in ((d1, 0x48000, installation.D1_CONNUS),
                                   (s3, capacity - 4096, installation.S3_CONNUS)):
            before = app.ljust(offset + 4096, b"\xff")
            result = installation._controle(before, offset, app, known, sectors, "test")
            self.assertEqual(result, (None, None))
            for mode in (0, 1):
                after = before[:offset] + sectors[mode]
                result = installation._controle(after, offset, app, known, sectors, "test")
                self.assertEqual(result, (None, mode))

    def test_refus_ecrasement(self):
        self.out.mkdir()
        self.path.write_bytes(b"fichier inconnu")
        with self.assertRaises(SystemExit):
            self.cli(self.args)
        self.assertEqual(self.path.read_bytes(), b"fichier inconnu")
        self.rng.assert_not_called()

    def test_entrees_invalides(self):
        for addr in ["", "00:00:00:00:00:00", "03:00:00:00:00:01", "COM7"]:
            with self.assertRaises(ValueError):
                pair.mac(addr)
        for args in (self.args[:-1], self.args + ["--car-port", "COM7"]):
            with self.assertRaises(SystemExit):
                self.cli(args)
        for target in (pair.ROOT, pair.ROOT / "sous-dossier"):
            with self.assertRaises(ValueError):
                pair.external(target)
        s, d = pair.mac(self.s), pair.mac(self.d)
        with self.assertRaises(ValueError):
            pair.provision(self.out, s, d, 6, False)
        for car, channel in [(s, 6), (d, 0), (d, 12)]:
            with self.assertRaises(ValueError):
                pair.validate(pair.Pair(s, car, channel, bytes(range(16)), bytes(range(16,32))))
        self.assertFalse(self.path.exists())
        self.rng.assert_not_called()


if __name__ == "__main__":
    unittest.main()
