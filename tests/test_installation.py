"""Simulations hors ligne des mises à jour du D1 et de la station. Aucun accès aux ports réels."""
from contextlib import nullcontext
import hashlib
import os
from pathlib import Path
import struct
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, call, patch

import installation as inst
import s3_ffb


def image_s3(version=0):
    app = inst.bin_image.ESP32S3FirmwareImage()
    app.chip_id, app.entrypoint = 9, 0x40378000
    app.max_rev_full = 65535
    app.segments = [
        inst.bin_image.ImageSegment(0x3c000020, b"\x32\x54\xcd\xab" + bytes(44) + b"station-s3\0" + bytes(196) + bytes([version])),
        inst.bin_image.ImageSegment(0x40378000, bytes(64)),
    ]
    for i, segment in enumerate(app.segments):
        segment.name = f"test{i}"
    return app.save(None)


def table(*entrees):
    data = b"".join(struct.pack("<HBBII16sI", 0x50AA, t, st, a, n, b"test", flags)
                    for t, st, a, n, flags in entrees)
    data += b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(data).digest()
    return data.ljust(4096, b"\xff")


NVS = (1, 2, 0x9000, 0x6000, 0)
PHY = (1, 1, 0xf000, 0x1000, 0)
APP = (0, 0, 0x10000, 0x100000, 0)


def port(n):
    return SimpleNamespace(device=f"COM{n}", vid=1, pid=2, serial_number=str(n), location=str(n))


def puce(nom, mac):
    obj = Mock(CHIP_NAME=nom, secure_download_mode=False, IS_STUB=True)
    obj.read_mac.return_value = tuple(mac)
    obj.get_chip_revision.return_value = 1
    obj.get_major_chip_version.return_value = 0
    for func in (obj.get_flash_encryption_enabled, obj.get_secure_boot_enabled,
                 obj.uses_usb_jtag_serial, obj.uses_usb_otg):
        func.return_value = False
    return obj


class Installation(unittest.TestCase):
    def setUp(self):
        def appliquer(p):
            self.addCleanup(p.stop)
            return p.start()

        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        appliquer(patch.dict(os.environ, LOCALAPPDATA=temp.name))
        appliquer(patch.object(inst, "BASE", self.base))
        (self.base / "images").mkdir()
        self.d1, self.s3 = b"firmware-D1" * 510, image_s3()
        for nom, image in (("D1", self.d1), ("S3", self.s3)):
            (self.base / "images" / (nom + ".bin")).write_bytes(image)
            appliquer(patch.object(inst, "SHA_" + nom, inst._sha(image)))
        appliquer(patch.object(inst.controle_image, "verify"))
        appliquer(patch("builtins.print"))
        self.saisie = appliquer(patch("builtins.input", return_value="FLASH"))
        self.ports = appliquer(patch.object(inst.list_ports, "comports", return_value=[port(6), port(7)]))
        self.d, self.s = puce("ESP8266", b"\x18D1usb"), puce("ESP32-S3", b"\x24S3usb")
        self.pair = b"\x24S3usb\x18D1usb\x06" + bytes(range(32))
        self.secteur = inst.secteur_paire(self.pair)
        self.table = table(NVS, PHY, APP)
        self.avd, self.avs = b"V" * 290416, b"S" * 848512
        self.ancien_d = self.avd.ljust(0x49000, b"\xff") + b"P" * 4096
        self.ancien_s = self.avs.ljust(APP[3], b"\0")
        appliquer(patch.object(inst, "D1_CONNUS", ((len(self.avd), inst._sha(self.avd)),)))
        appliquer(patch.object(inst, "S3_CONNUS", ((len(self.avs), inst._sha(self.avs)),)))
        self.memoire = {(self.s, 0x9000): b"N" * 0x7000,
                        (self.d, 0): self.ancien_d, (self.s, 0x8000): self.table,
                        (self.s, 0x10000): self.ancien_s}
        self.cmd = appliquer(patch.object(inst, "cmds", autospec=True))
        self.cmd.detect_chip.side_effect = lambda port, baud: nullcontext(
            {"COM6": self.d, "COM7": self.s}[port])
        self.cmd.run_stub.side_effect = lambda x: x
        self.cmd.detect_flash_size.return_value = "16MB"
        self.cmd.read_flash.side_effect = lambda esp, a, n: self.memoire[esp, a][:n]
        self.cmd.write_flash.side_effect = self.ecrire

    def ecrire(self, esp, segments, **options):
        self.assertEqual(options, dict(flash_mode="keep", flash_freq="keep",
                                       flash_size="keep", erase_all=False))
        (a, data), = segments
        base = 0 if esp is self.d else 0x10000
        slot = 0x48000 if esp is self.d else APP[3]-4096
        dest = self.d1 if esp is self.d else self.s3
        self.assertIn((a,data), ((base,dest),(base+slot,self.secteur)))
        debut = a - base
        n = inst.controle_image.sector_end(len(data))
        avant = self.memoire[esp,base]
        self.memoire[esp,base] = avant[:debut] + data.ljust(n,b"\xff") + avant[debut+n:]

    def installer(self):
        return inst.installer("COM6", "COM7", self.pair, 0)

    def refuser(self, motif):
        with self.assertRaisesRegex(RuntimeError, motif):
            self.installer()
        self.cmd.write_flash.assert_not_called()

    def test_double_flash(self):
        self.assertEqual(self.installer(), ("COM6", "COM7"))
        self.assertEqual(self.saisie.call_count, 1)
        self.assertEqual(self.cmd.detect_chip.call_args_list,
                         [call(port=p, baud=115200) for p in ("COM6", "COM7")])
        self.assertEqual(self.cmd.write_flash.call_count, 4)
        self.assertEqual(self.cmd.reset_chip.call_count, 2)
        self.assertEqual(self.memoire[self.d,0][0x48000:0x49000], self.secteur)
        self.assertEqual(self.memoire[self.s,0x10000][-4096:], self.secteur)
        self.assertEqual(self.memoire[self.d,0][0x49000:], b"P"*4096)
        voisins = {"D1-0x00000.bin": self.avd, "Table-S3-0x08000.bin": self.table,
                   "Station-S3-0x10000.bin": self.avs}
        for nom, data in voisins.items():
            fichier, = self.base.rglob(nom)
            self.assertEqual(fichier.read_bytes(), data)
            self.assertEqual(fichier.with_suffix(".sha256").read_text(), inst._sha(data) + "  " + nom + "\n")
        for f in self.base.rglob("*"):
            if f.is_file():
                self.assertNotIn(self.pair[13:29],f.read_bytes())
                self.assertNotIn(self.pair[29:],f.read_bytes())

    def enregistrer(self, mode_d, mode_s):
        if mode_d is not None:
            self.memoire[self.d,0] = (self.ancien_d[:0x48000] + inst.secteur_paire(self.pair, mode_d)
                                      + self.ancien_d[0x49000:])
        if mode_s is not None:
            self.memoire[self.s,0x10000] = self.ancien_s[:-4096] + inst.secteur_paire(self.pair, mode_s)

    def verifier_maj(self, mode):
        self.enregistrer(mode, mode)
        self.secteur = inst.secteur_paire(self.pair, mode)
        inst.installer("COM6", "COM7", self.pair)
        self.assertEqual(self.saisie.call_count, 1)
        self.assertIn("FLASH", self.saisie.call_args.args[0])
        self.assertEqual(self.cmd.write_flash.call_count, 2)
        self.assertEqual(self.memoire[self.d,0][0x48000:0x49000], self.secteur)
        self.assertEqual(self.memoire[self.s,0x10000][-4096:], self.secteur)
        self.assertTrue(self.memoire[self.d,0].startswith(self.d1))
        self.assertTrue(self.memoire[self.s,0x10000].startswith(self.s3))
        inst.installer("COM6", "COM7", self.pair)
        self.assertEqual(self.saisie.call_count, 1)
        self.assertEqual(self.cmd.write_flash.call_count, 2)
        for f in self.base.rglob("*.bin"):
            self.assertNotIn(self.pair, f.read_bytes())

    def test_maj_sport(self):
        self.verifier_maj(1)

    def test_maj_race(self):
        self.verifier_maj(0)

    def verifier_station_seule(self, mode):
        self.secteur = inst.secteur_paire(self.pair, mode)
        d1 = self.d1.ljust(0x48000, b"\xff") + self.secteur + b"P" * 4096
        self.memoire[self.d, 0] = d1
        self.memoire[self.s, 0x10000] = self.ancien_s[:-4096] + self.secteur
        # Une seule confirmation et une seule écriture, même après relance.
        self.saisie.side_effect = ["FLASH"]
        for _ in range(2):
            inst.installer("COM6", "COM7", self.pair)
        self.saisie.assert_called_once()
        self.assertIn("V11", self.saisie.call_args.args[0])
        self.cmd.write_flash.assert_called_once()
        self.assertEqual(self.cmd.write_flash.call_args.args, (self.s, [(0x10000, self.s3)]))
        self.assertEqual(self.memoire[self.d, 0], d1)
        self.assertEqual(self.memoire[self.s, 0x10000][-4096:], self.secteur)
        self.assertEqual(self.memoire[self.s, 0x8000], self.table)
        self.assertFalse(list(self.base.rglob("D1-0x00000.bin")))
        sauvegarde, = self.base.rglob("Station-S3-0x10000.bin")
        self.assertEqual(sauvegarde.read_bytes(), self.avs)

    def test_maj_station_seule_sport(self):
        self.verifier_station_seule(1)

    def test_maj_station_seule_race(self):
        self.verifier_station_seule(0)

    def test_station_v11_deja_a_jour(self):
        self.enregistrer(0, 0)
        station = self.s3.ljust(APP[3]-4096, b"\xff") + self.secteur
        self.memoire[self.s, 0x10000] = station
        inst.installer("COM6", "COM7", self.pair)
        self.cmd.write_flash.assert_called_once()
        self.assertEqual(self.cmd.write_flash.call_args.args, (self.d, [(0, self.d1)]))
        self.assertEqual(self.memoire[self.s, 0x10000], station)

    def test_sport_reprise_partielle(self):
        self.enregistrer(None, 1)
        self.secteur = inst.secteur_paire(self.pair, 1)
        inst.installer("COM6", "COM7", self.pair)
        self.assertEqual(self.saisie.call_count, 1)
        self.assertEqual(self.cmd.write_flash.call_count, 3)
        self.assertEqual(self.memoire[self.d,0][0x48000:0x49000], self.secteur)
        self.assertEqual(self.memoire[self.s,0x10000][-4096:], self.secteur)

    def test_profils_differents(self):
        self.enregistrer(1, 0)
        self.saisie.side_effect = ["", "2", "FLASH"]
        with self.assertRaisesRegex(RuntimeError, "Profil non choisi"):
            inst.installer("COM6", "COM7", self.pair)
        self.cmd.write_flash.assert_not_called()
        inst.installer("COM6", "COM7", self.pair)
        self.assertEqual(self.cmd.write_flash.call_count, 3)
        self.assertEqual(self.memoire[self.d,0][0x48000:0x49000], self.secteur)
        self.assertEqual(self.memoire[self.s,0x10000][-4096:], self.secteur)

    def test_premiere_installation(self):
        self.saisie.side_effect = ["", "1", "FLASH"]
        self.secteur = inst.secteur_paire(self.pair, 1)
        with self.assertRaisesRegex(RuntimeError, "Profil non choisi"):
            inst.installer("COM6", "COM7", self.pair)
        self.cmd.write_flash.assert_not_called()
        inst.installer("COM6", "COM7", self.pair)
        self.assertEqual(self.cmd.write_flash.call_count, 4)
        self.assertEqual(self.memoire[self.d,0][0x48000:0x49000], self.secteur)
        self.assertEqual(self.memoire[self.s,0x10000][-4096:], self.secteur)

    def test_record(self):
        import binascii
        bloc = self.secteur
        self.assertEqual(bloc[:60], b"RC6PAIR1"+self.pair+bytes(7))
        self.assertEqual(bloc[60:64], binascii.crc32(bloc[:60]).to_bytes(4,"little"))
        self.assertEqual(bloc[64:],b"\xff"*4032)

    def test_record_sport(self):
        import binascii
        bloc = inst.secteur_paire(self.pair, 1)
        self.assertEqual(bloc[:60], b"RC6PAIR1" + self.pair + bytes([1]) + bytes(6))
        self.assertEqual(bloc[60:64], binascii.crc32(bloc[:60]).to_bytes(4, "little"))
        self.assertEqual(bloc[64:], b"\xff"*4032)

    def test_d1_compatible_conserve_apres_maj_s3(self):
        self.enregistrer(1, 1)
        self.memoire[self.s, 0x10000] = self.s3.ljust(APP[3]-4096, b"\xff") + inst.secteur_paire(self.pair, 1)
        with patch.object(inst, "D1_COMPATIBLE", (len(self.avd), inst._sha(self.avd))):
            inst.installer("COM6", "COM7", self.pair)
            self.cmd.write_flash.assert_not_called()
            self.installer()  # Passage explicite de Sport à Race.
            self.assertEqual(self.cmd.write_flash.call_count, 2)
            self.assertTrue(self.memoire[self.d, 0].startswith(self.avd))
            self.assertEqual(self.memoire[self.d, 0][0x48000:0x49000], self.secteur)

    def test_migration_s3_et_retour(self):
        source = image_s3(version=10)
        before = source.ljust(APP[3]-4096, b"\xff") + self.secteur
        self.memoire[self.s, 0x10000] = before
        self.saisie.side_effect = ["FLASH", "RETOUR"]
        with patch.object(s3_ffb, "ORIGINALS", {inst._sha(source): (len(source), "V10.1")}):
            self.assertTrue(s3_ffb.update("COM7", self.pair))
            self.assertTrue(self.memoire[self.s, 0x10000].startswith(self.s3))
            self.assertTrue(s3_ffb.update("COM7", self.pair))
            self.cmd.write_flash.assert_called_once()
            self.s3 = source  # L'émulateur attend désormais le programme d'origine.
            self.assertTrue(s3_ffb.update("COM7", self.pair, restore=True))
        self.assertEqual(self.cmd.write_flash.call_count, 2)
        self.assertEqual(self.memoire[self.s, 0x10000], before)
        self.assertEqual(self.memoire[self.d, 0], self.ancien_d)
        self.assertEqual(self.memoire[self.s, 0x9000], b"N" * 0x7000)
        for f in self.base.rglob("*.bin"):
            self.assertNotIn(self.pair, f.read_bytes())

    def test_v11_archive_conservee_et_retour(self):
        origine, archive = image_s3(version=10), image_s3(version=11)
        def partition(image):
            return image.ljust(APP[3]-4096, b"\xff") + self.secteur
        self.memoire[self.s, 0x10000] = partition(archive)
        self.memoire[self.d, 0] = self.d1.ljust(0x48000, b"\xff") + self.secteur + b"P" * 4096
        dossier = s3_ffb.backups() / ("20260101" + s3_ffb.suffix(self.pair))
        dossier.mkdir(parents=True)
        inst._sauver(dossier, s3_ffb.BACKUP_NAME, origine)
        inst._sauver(dossier, s3_ffb.TABLE_NAME, self.table)
        inst._sauver(dossier, s3_ffb.ORIGIN_NAME, inst._sha(origine).encode())
        ref = (len(archive), inst._sha(archive))
        with (patch.object(s3_ffb, "ORIGINALS", {inst._sha(origine): (len(origine), "V10")}),
              patch.object(inst, "S3_V11_KIT", ref), patch.object(inst, "S3_CONNUS", (ref,))):
            self.installer()
            self.assertTrue(s3_ffb.update("COM7", self.pair))
            self.cmd.write_flash.assert_not_called()
            self.saisie.assert_not_called()
            self.saisie.return_value = "RETOUR"
            self.s3 = origine
            self.assertTrue(s3_ffb.update("COM7", self.pair, restore=True))
            self.cmd.write_flash.assert_called_once()
            self.assertEqual(self.memoire[self.s, 0x10000], partition(origine))
            self.assertEqual(s3_ffb.original(self.pair, self.table), origine)
            derniere = max(s3_ffb.backups().iterdir())
            self.assertEqual(s3_ffb.checked_file(derniere, s3_ffb.BACKUP_NAME), archive)

    def test_migration_s3_garde_zone(self):
        avant = self.ancien_s[:-4096] + self.secteur
        pos = len(avant) - inst.SECTEUR
        for chip, base, addr, image, bloc in (
            (self.d, inst.FACTORY, pos, self.s3, self.secteur),
            (self.s, inst.TABLE, pos, self.s3, self.secteur),
            (self.s, inst.FACTORY, pos - 4096, self.s3, self.secteur),
            (self.s, inst.FACTORY, pos, self.s3, inst.secteur_paire(self.pair, 1)),
            (self.s, inst.FACTORY, pos, bytes(pos + 1), self.secteur),
        ):
            with self.assertRaises(RuntimeError):
                inst._installer_s3(chip, base, avant, addr, image, bloc)
        self.cmd.write_flash.assert_not_called()

    def test_nvs_alteree_bloque_suite(self):
        def corrompre(esp, segments, **options):
            self.ecrire(esp, segments, **options)
            self.memoire[self.s, 0x9000] = b"!" * 0x7000
        self.cmd.write_flash.side_effect = corrompre
        with self.assertRaisesRegex(RuntimeError, "incomplète"):
            self.installer()
        self.assertEqual(self.memoire[self.d, 0], self.ancien_d)
        self.cmd.reset_chip.assert_not_called()

    def test_bascule_profil(self):
        self.installer()
        for mode in (1, 0):
            self.secteur = inst.secteur_paire(self.pair, mode)
            self.cmd.write_flash.reset_mock()
            self.saisie.reset_mock()
            for _ in range(2):
                inst.installer("COM6", "COM7", self.pair, mode)
            self.assertEqual(self.saisie.call_count, 1)
            self.assertEqual(self.cmd.write_flash.call_count, 2)
            self.assertEqual(self.memoire[self.s,0x10000][-4096:], self.secteur)
            self.assertEqual(self.memoire[self.d,0][0x48000:0x49000], self.secteur)
            self.assertEqual(len(list(self.base.rglob("*.sha256"))), 3)

    def test_bascule_partielle(self):
        self.installer()
        self.memoire[self.s,0x10000] = self.memoire[self.s,0x10000][:-4096] + inst.secteur_paire(self.pair, 1)
        self.cmd.write_flash.reset_mock()
        self.installer()
        self.cmd.write_flash.assert_called_once()
        self.assertIs(self.cmd.write_flash.call_args.args[0], self.s)
        self.assertEqual(self.memoire[self.s,0x10000][-4096:], self.secteur)

    def test_autre_profil_corrompu(self):
        autre = inst.secteur_paire(self.pair, 1)
        for offset in (53, 54, 60, 120):
            err = bytearray(autre)
            err[offset] ^= 1
            self.memoire[self.s,0x10000] = self.ancien_s[:-4096] + err
            self.refuser("occupé")

    def test_profil_invalide(self):
        for mode in (-1, 2, 3, 0.5, True):
            with self.assertRaisesRegex(RuntimeError, "Mode invalide"):
                inst.installer("COM6", "COM7", self.pair, mode)
        self.cmd.detect_chip.assert_not_called()

    def test_deja_installe(self):
        self.installer()
        self.installer()
        self.assertEqual(self.cmd.write_flash.call_count,4)
        self.assertEqual(self.saisie.call_count,1)

    def test_partiel(self):
        self.memoire[self.s,0x10000] = self.s3.ljust(APP[3],b"\xff")
        self.memoire[self.d,0] = self.ancien_d[:0x48000]+self.secteur+b"P"*4096
        self.installer()
        self.assertEqual(self.cmd.write_flash.call_count,2)
        self.assertFalse(list(self.base.rglob("Station-S3-0x10000.bin")))
        self.assertTrue(self.memoire[self.d,0].startswith(self.d1))
        self.assertTrue(self.memoire[self.s,0x10000].endswith(self.secteur))

    def test_rouverture_sans_donnees(self):
        self.memoire[self.s,0x10000] = self.s3.ljust(APP[3],b"\xff")
        self.memoire[self.d,0] = self.d1.ljust(0x4a000,b"\xff")
        self.installer()
        self.assertEqual(self.cmd.write_flash.call_count,2)
        self.assertEqual(self.saisie.call_count,1)
        self.assertFalse(list(self.base.rglob("*.sha256")))

    def banc_v52(self, bloc_d=None, bloc_s=None):
        # Couple V5.2 + V5, avant les firmwares autonomes. Images de test.
        def reference(data):
            return len(data), inst._sha(data)
        self.histo = self.base / "Rustler-G29" / "Sauvegardes" / "20261230_120000_000000"
        self.histo.mkdir(parents=True)
        self.d_ancien, self.s_ancien = b"ancien D1", b"ancienne S3"
        for nom, image in (("D1_V52", self.avd), ("S3_V5", self.avs),
                           ("D1_V51", self.d_ancien), ("S3_V4", self.s_ancien)):
            p = patch.object(inst, nom, reference(image))
            p.start()
            self.addCleanup(p.stop)
        self.bloc_d = bloc_d if bloc_d is not None else bytes(range(256)) * 16
        self.bloc_s = bloc_s if bloc_s is not None else b"ancienne zone S3" * 256
        self.assertEqual(len(self.bloc_s), inst.SECTEUR)
        self.memoire[self.d, 0] = self.ancien_d[:0x48000] + self.bloc_d + self.ancien_d[0x49000:]
        self.memoire[self.s, 0x10000] = self.ancien_s[:-4096] + self.bloc_s
        inst._sauver(self.histo, "D1-0x00000.bin", self.d_ancien.ljust(0x48000, b"\xff") + self.bloc_d)
        inst._sauver(self.histo, "Station-S3-0x10000.bin",
                      self.s_ancien.ljust(APP[3]-4096, b"\xff") + self.bloc_s)

    def test_v52_deux_reliquats_et_relance(self):
        self.banc_v52()
        self.saisie.side_effect = ["1", "FLASH"]
        self.secteur = inst.secteur_paire(self.pair, 1)
        for _ in range(2):
            inst.installer("COM6", "COM7", self.pair)
        self.assertEqual(self.cmd.write_flash.call_count, 4)
        self.assertEqual(self.memoire[self.d,0][0x48000:0x49000], self.secteur)
        self.assertEqual(self.memoire[self.d,0][0x49000:], b"P" * 4096)
        self.assertEqual(self.memoire[self.s,0x10000][-4096:], self.secteur)
        for nom, bloc in (("D1", self.bloc_d), ("S3", self.bloc_s)):
            copie, = self.base.rglob("Avant-V11-" + nom + ".bin")
            self.assertEqual(copie.read_bytes(), bloc)
        for copie in self.base.rglob("*.bin"):
            self.assertNotIn(self.pair, copie.read_bytes())

    def test_v52_d1_seul_avec_reliquat(self):
        self.banc_v52(bloc_s=b"\xff"*4096)
        self.installer()
        self.assertEqual(self.cmd.write_flash.call_count, 4)
        self.assertFalse(list(self.base.rglob("Avant-V11-S3.bin")))

    def test_v52_sans_sauvegarde(self):
        self.banc_v52()
        (self.histo / "D1-0x00000.bin").unlink()
        self.refuser("D1-HISTORIQUE")

    def test_v52_sauvegarde_s3_alteree(self):
        self.banc_v52()
        (self.histo / "Station-S3-0x10000.sha256").write_text("illisible")
        self.refuser("S3-HISTORIQUE")

    def test_v52_contenu_modifie(self):
        self.banc_v52()
        self.memoire[self.d,0] = self.memoire[self.d,0][:0x48fff] + b"!" + self.ancien_d[0x49000:]
        self.refuser("D1-HISTORIQUE")

    def test_v52_origine_inconnue(self):
        self.banc_v52()
        with patch.object(inst, "D1_V51", (12, inst._sha(b"non reconnu!"))):
            self.refuser("D1-HISTORIQUE")

    def test_v52_paire_differente_meme_avec_sauvegarde(self):
        self.banc_v52(bloc_d=inst.secteur_paire(self.pair[:-1] + b"?"))
        self.refuser("D1-PAIRE")

    def test_v52_paire_endommagee_meme_avec_sauvegarde(self):
        self.banc_v52(bloc_s=self.secteur[:-1] + b"!")
        self.refuser("S3-PAIRE")

    def test_v52_ne_concerne_pas_une_autre_station(self):
        self.banc_v52()
        with patch.object(inst, "S3_V5", (42, "autre")):
            self.refuser("occupé")

    def test_v52_annulation(self):
        self.banc_v52()
        self.saisie.return_value = ""
        self.refuser("annulée")

    def test_v52_reprise_apres_premier_secteur(self):
        self.banc_v52()
        def couper(esp, segments, **options):
            self.ecrire(esp, segments, **options)
            raise OSError("arrêt simulé")
        self.cmd.write_flash.side_effect = couper
        with self.assertRaisesRegex(RuntimeError, "incomplète"):
            self.installer()
        self.cmd.write_flash.side_effect = self.ecrire
        self.installer()
        self.assertEqual(self.cmd.write_flash.call_count, 4)
        self.assertTrue(self.memoire[self.d,0].startswith(self.d1))
        self.assertTrue(self.memoire[self.s,0x10000].startswith(self.s3))

    def test_secteur_non_vide_d1(self):
        self.memoire[self.d,0] = self.ancien_d[:0x48fff] + b"?" + self.ancien_d[0x49000:]
        self.refuser("occupé")

    def test_secteur_non_vide_s3(self):
        self.memoire[self.s,0x10000] = self.ancien_s[:-1]+b"?"
        self.refuser("occupé")

    def test_secteur_autre_paire(self):
        autre = inst.secteur_paire(self.pair[:-1]+b"?")
        self.memoire[self.s,0x10000] = self.ancien_s[:-4096]+autre
        self.refuser("occupé")

    def test_hors_zone(self):
        image = b"x"*0x48001
        (self.base/"images"/"D1.bin").write_bytes(image)
        with patch.object(inst, "SHA_D1", inst._sha(image)):
            self.refuser("dépasse")
        self.cmd.detect_chip.assert_not_called()
        with self.assertRaisesRegex(RuntimeError, "petite"):
            inst._factory(self.table, APP[3]-4095)

    def test_mauvaise_paire(self):
        self.pair = b"\x2c" + self.pair[1:]
        self.refuser("ne correspondent pas")
        self.cmd.read_flash.assert_not_called()

    def test_annulation_apres_sauvegardes(self):
        self.saisie.return_value = ""
        self.refuser("annulée")
        self.assertEqual(len(list(self.base.rglob("*.sha256"))), 3)

    def test_echec_sauvegarde(self):
        with patch.object(inst.os, "fsync", side_effect=OSError("disque plein")):
            with self.assertRaisesRegex(OSError, "disque plein"):
                self.installer()
        self.cmd.write_flash.assert_not_called()

    def test_ports_guides(self):
        self.ports.side_effect = [[], [port(6)], [port(6), port(7)]]
        self.assertEqual(inst.detecter_ports(), ("COM6","COM7"))

    def test_deux_ports(self):
        self.ports.side_effect = [[], [port(6), port(7)]]
        with self.assertRaisesRegex(RuntimeError,"un seul"):
            inst.detecter_ports()

    def test_cyd_debranche(self):
        self.ports.side_effect = [[port(5)], [port(6)]]
        with self.assertRaisesRegex(RuntimeError,"autre port"):
            inst.detecter_ports()

    def test_mauvaise_puce(self):
        self.s.CHIP_NAME = "ESP32"
        self.refuser("ESP32-S3")

    def test_memoire(self):
        self.cmd.detect_flash_size.side_effect = ["16MB", "4MB"]
        self.refuser("16 Mo")

    def test_protection(self):
        self.s.get_flash_encryption_enabled.return_value = True
        self.refuser("protégée")

    def test_mauvaise_prise(self):
        self.s.uses_usb_otg.return_value = True
        self.refuser("USB-UART")

    def test_changement_mac(self):
        self.s.read_mac.side_effect = [b"\x24S3usb", b"\x24S3bis"]
        self.refuser("modifié")

    def test_mac_vide(self):
        self.d.read_mac.return_value = (0,) * 6
        self.refuser("MAC")

    def test_d1_inconnu(self):
        self.memoire[self.d, 0] = b"?" * 0x4a000
        self.refuser("Programme D1")

    def test_s3_inconnue(self):
        self.memoire[self.s, 0x10000] = b"?" * APP[3]
        self.refuser("Programme S3")
        self.saisie.assert_not_called()

    def test_dernier_octet_v5_d1(self):
        n = len(self.avd) - 1
        self.memoire[self.d, 0] = self.ancien_d[:n] + b"!" + self.ancien_d[n + 1:]
        self.refuser("Programme D1")

    def test_dernier_octet_v5_s3(self):
        n = len(self.avs) - 1
        self.memoire[self.s, 0x10000] = self.ancien_s[:n] + b"!" + self.ancien_s[n + 1:]
        self.refuser("Programme S3")

    def test_lecture_courte(self):
        self.memoire[self.s, 0x10000] = self.ancien_s[:-1]
        self.refuser("incomplète")

    def test_mauvaise_image(self):
        (self.base / "images" / "S3.bin").write_bytes(b"test")
        self.refuser("référence")
        self.cmd.detect_chip.assert_not_called()

    def test_incoherence_interne(self):
        data = self.s3[:-1] + bytes([self.s3[-1] ^ 1])
        (self.base / "images" / "S3.bin").write_bytes(data)
        with patch.object(inst, "SHA_S3", inst._sha(data)):
            self.refuser("non conforme")

    def test_table_invalide(self):
        self.memoire[self.s, 0x8000] = self.table[:112] + b"?" * 16 + self.table[128:]
        self.refuser("partitions")

    def test_partitions_incompatibles(self):
        for entrees in ((NVS,), (NVS, APP, (1, 0, 0x110000, 8192, 0)), (APP, APP),
                        ((0, 0, 0x20000, APP[3], 0),), ((0, 0, 0x10000, APP[3], 1),),
                        ((0, 0x10, 0x10000, APP[3], 0),), (NVS, (0, 0, 0x10000, 0x1000000, 0)),
                        (APP, (1, 2, 0x50000, 4096, 0))):
            with self.subTest(entrees=entrees), self.assertRaises(RuntimeError):
                inst._factory(table(*entrees), len(self.s3))
        with self.assertRaisesRegex(RuntimeError, "petite"):
            inst._factory(self.table, APP[3] + 1)

    def test_corruption_apres_ecriture(self):
        def corrompre(esp, segments, **options):
            self.ecrire(esp, segments, **options)
            if esp is self.d:
                self.memoire[esp, 0] = self.memoire[esp, 0][:-1] + b"!"
        self.cmd.write_flash.side_effect = corrompre
        with self.assertRaisesRegex(RuntimeError, "incomplète"):
            self.installer()
        self.cmd.reset_chip.assert_not_called()


if __name__ == "__main__":
    unittest.main()
