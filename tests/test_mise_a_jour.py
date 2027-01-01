"""Lanceurs V11 sur les images distribuées, sans matériel ni appairage réel."""
from contextlib import ExitStack, redirect_stdout
import hashlib
import io
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import MagicMock, patch

from Ecran import cyd_flash as cyd
import installation as inst
import s3_ffb as s3

ROOT = Path(__file__).resolve().parents[1]
PORT = "simulation"
PAIR = bytes.fromhex("020000000001 020000000002 06") + bytes(range(32))


def table_cyd():
    # Même format que la table produite par ESP-IDF pour le CYD 4 Mo.
    lignes = ((1, 2, 0x9000, 0x6000, b"nvs"),
              (1, 1, 0xf000, 0x1000, b"phy_init"),
              (0, 0, 0x10000, 0x200000, b"factory"))
    data = b"".join(struct.pack("<HBBII16sI", 0x50AA, *ligne, 0) for ligne in lignes)
    data += b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(data).digest()
    return data.ljust(0xc00, b"\xff")


class MiseAJour(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.station = (ROOT / "images/S3.bin").read_bytes()
        cls.ecran = (ROOT / "images/dashboard_cyd.bin").read_bytes()

    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        temporaire = stack.enter_context(tempfile.TemporaryDirectory())
        stack.enter_context(patch.dict(os.environ, LOCALAPPDATA=temporaire))
        stack.enter_context(redirect_stdout(io.StringIO()))
        stack.enter_context(patch("builtins.input", side_effect=AssertionError("Confirmation inattendue")))
        # Les deux modules partagent la même doublure. Aucune commande ne peut
        # lister les ports réels, ouvrir une carte ou modifier la flash.
        self.cmds = MagicMock()
        self.cmds.write_flash.side_effect = AssertionError("Écriture inattendue")
        for module in (cyd, inst):
            stack.enter_context(patch.object(module, "cmds", self.cmds))
            stack.enter_context(patch.object(module, "ports", return_value={PORT: ()}))

    def test_lanceurs_et_versions(self):
        for cmd, script, image in (("Installer-V11.cmd", "s3_ffb.py", "S3.bin"),
                                   ("Installer-CYD.cmd", r"Ecran\cyd_flash.py", "dashboard_cyd.bin")):
            lanceur = (ROOT / cmd).read_bytes()
            self.assertIn(script.encode(), lanceur)
            self.assertIn(("images\\" + image).encode(), lanceur)
            self.assertNotIn(b"\n", lanceur.replace(b"\r\n", b""))
        for projet, image in (("station-s3", self.station), ("dashboard-cyd", self.ecran)):
            version = (ROOT / "station/firmware" / projet / "version.txt").read_text().strip()
            self.assertEqual(image[48:80].split(b"\0", 1)[0], version.encode("ascii"))
        self.assertEqual(s3.validate(self.station).chip_id, 9)
        self.assertEqual(cyd.validate(self.ecran, cyd.VERSION, cyd.SHA).chip_id, 0)
        self.assertEqual({nom for _, nom in s3.ORIGINALS.values()}, {"V10", "V10.1"})
        self.assertIsNone(s3.identify(self.station))

    def test_refus_image_inversee_ou_incompatible(self):
        with self.assertRaises(RuntimeError):
            s3.validate(self.ecran)
        with self.assertRaises(RuntimeError):
            cyd.validate(self.station, cyd.VERSION, cyd.sha(self.station))
        with self.assertRaises(RuntimeError):
            cyd.validate(self.ecran, cyd.OLD_VERSION, cyd.SHA)
        with patch.object(inst, "SHA_S3", "0" * 64), self.assertRaises(RuntimeError):
            s3.update(PORT, PAIR)
        with patch.object(cyd, "SHA", "0" * 64), self.assertRaises(RuntimeError):
            cyd.update(PORT)
        self.cmds.detect_chip.assert_not_called()

    def test_station_installee_appairage_controle(self):
        table = (ROOT / "images/S3-init.bin").read_bytes()[inst.TABLE:].ljust(inst.SECTEUR, b"\xff")
        taille = inst._factory(table, len(self.station))
        programme = self.station.ljust(taille - inst.SECTEUR, b"\xff")
        with patch.object(inst, "_ouvrir", return_value=(object(), PAIR[:6])):
            for mode in (0, 1):
                secteur = inst.secteur_paire(PAIR, mode)
                self.cmds.read_flash.side_effect = [table, programme + secteur]
                self.assertTrue(s3.update(PORT, PAIR))
            self.cmds.read_flash.side_effect = [table, programme + bytes(inst.SECTEUR)]
            with self.assertRaisesRegex(RuntimeError, "Appairage absent"):
                s3.update(PORT, PAIR)
        self.cmds.write_flash.assert_not_called()

    def test_cyd_installe_et_table_incompatible(self):
        puce = self.cmds.detect_chip.return_value.__enter__.return_value
        puce.CHIP_NAME = "ESP32"
        puce.secure_download_mode = False
        puce.get_secure_boot_enabled.return_value = False
        puce.get_flash_encryption_enabled.return_value = False
        puce.read_mac.return_value = tuple(PAIR[:6])
        puce.get_chip_revision.return_value = 300
        self.cmds.run_stub.return_value.IS_STUB = True
        self.cmds.detect_flash_size.return_value = "4MB"
        parametres = table_cyd().ljust(cyd.APP - cyd.TABLE, b"\xff")
        programme = self.ecran.ljust(cyd.extent(len(self.ecran)) + cyd.SECTOR, b"\xff")
        self.cmds.read_flash.side_effect = [parametres, programme, bytes(len(parametres))]
        self.assertTrue(cyd.update(PORT))
        with self.assertRaisesRegex(RuntimeError, "Table de partitions"):
            cyd.update(PORT)
        self.cmds.write_flash.assert_not_called()
