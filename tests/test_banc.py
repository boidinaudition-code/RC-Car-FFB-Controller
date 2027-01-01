import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import banc

# Identités et données synthétiques de test.
def donnees():
    return bytes([2,0,0,0,0,1,2,0,0,0,0,2,6])+bytes(range(16))+bytes(range(16,32))


def fichier(data, hexa=False):
    def arr(seq):
        return "{" + ",".join((hex(v) if hexa else str(v)) for v in seq) + "}"
    return "{\n" + ",\n".join([arr(data[:6]),arr(data[6:12]),str(data[12]),
                               arr(data[13:29]),arr(data[29:45]),"true"]) + "\n}\n"


class Tests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.file = Path(temp.name) / banc.NOM
        self.pair = donnees()
        self.file.write_text(fichier(self.pair))
        self.old = Path(temp.name) / "ports.json"
        self.new = Path(temp.name) / "ports-v5.json"
        for nom, chemin in (("CONFIG", self.new), ("CONFIG_V4", self.old), ("DOSSIER",self.file.parent)):
            p = patch.object(banc, nom, chemin)
            p.start()
            self.addCleanup(p.stop)
        self.pref = {"d1": "COM8", "s3": "COM6", "fichier": str(self.file)}
        self.ports = {"COM8": ("usb-d1",), "COM6": ("usb-s3",)}
        for p in (patch("builtins.print"), patch("builtins.input", side_effect=[""]),
                  patch.object(banc.installation, "ports", return_value=self.ports)):
            p.start()
            self.addCleanup(p.stop)
        p = patch.object(banc.installation, "installer")
        self.install = p.start()
        self.addCleanup(p.stop)

    def test_entete(self):
        with patch.dict(os.environ, {"RC_PAIRING_DIR":str(self.file.parent)}):
            self.assertEqual(banc.choisir_paire({}),(self.file,self.pair))
        self.file.write_text("// test\n" + fichier(self.pair, True).replace("true","true,") + ";")
        self.assertEqual(banc.lire_paire(self.file),self.pair)

    def test_pas_de_code(self):
        for invalide in [fichier(self.pair).replace("true","false"),"non reconnu",
                         fichier(self.pair[:29]+self.pair[13:29]), fichier(self.pair).replace("true","1"),
                         fichier(self.pair)+"\nraise SystemExit"]:
            self.file.write_text(invalide)
            with self.assertRaises(RuntimeError):
                banc.lire_paire(self.file)

    def test_reprise_v5(self):
        self.new.write_text(json.dumps(self.pref))
        banc.main()
        self.install.assert_called_once_with("COM8", "COM6", self.pair, None)
        self.assertEqual(json.loads(self.new.read_text()), self.pref)

    def test_redetection(self):
        self.new.write_text(json.dumps(self.pref))
        with (patch("builtins.input", side_effect=["P"]),
              patch.object(banc.installation, "detecter_ports", return_value=("COM9", "COM7"))):
            banc.main()
        self.install.assert_called_once_with("COM9", "COM7", self.pair, None)
        self.assertEqual(json.loads(self.new.read_text()), dict(self.pref, d1="COM9", s3="COM7"))

    def test_changement_explicite(self):
        self.new.write_text(json.dumps(self.pref))
        for choix, mode in (("1", 1), ("2", 0)):
            self.install.reset_mock()
            with patch("builtins.input", side_effect=["m", choix]):
                banc.main()
            self.install.assert_called_once_with("COM8", "COM6", self.pair, mode)

    def test_profil_explicitement_requis(self):
        self.new.write_text(json.dumps(self.pref))
        for value in ("", "0", "3", "sport", "FLASH"):
            with self.subTest(value=value), patch("builtins.input", side_effect=["M", value]):
                with self.assertRaisesRegex(RuntimeError, "Profil non choisi"):
                    banc.main()
                self.install.assert_not_called()

    def test_reprise_v4(self):
        self.old.write_text(json.dumps(self.pref))
        self.assertEqual(banc.charger(), {"fichier": str(self.file)})

    def test_erreur(self):
        self.new.write_text(json.dumps(self.pref))
        self.install.side_effect = RuntimeError("annulé")
        with self.assertRaises(RuntimeError):
            banc.main()
        self.assertEqual(json.loads(self.new.read_text()), self.pref)

    def test_cmd(self):
        cmd = (banc.installation.BASE / "G29.cmd").read_bytes()
        self.assertIn(b"V11", cmd)
        self.assertIn(b"CYD", cmd)
        self.assertIn(b"images\\D1.bin", cmd)
        self.assertIn(b"images\\S3.bin", cmd)
        self.assertNotIn(b"panneau", cmd)
        self.assertNotIn(b"\n", cmd.replace(b"\r\n", b""))

    def test_initialisation_station_vierge(self):
        inst = banc.installation
        image = (inst.BASE / 'images' / 'S3-init.bin').read_bytes()
        table = image[inst.TABLE:]
        taille = (inst.BASE / 'images' / 'S3.bin').stat().st_size
        self.assertEqual(inst._factory(table.ljust(inst.SECTEUR, b'\xff'), taille), 0x177000)

    def test_lanceurs_maj_et_journal(self):
        for nom, script in (('Installer-V11.cmd', 's3_ffb.py'), ('FFB-5min.cmd', 'enregistrer.py')):
            cmd = (banc.installation.BASE / nom).read_bytes()
            self.assertIn(script.encode(), cmd)
            self.assertTrue((banc.installation.BASE / script).is_file())
            self.assertNotIn(b'D1.bin', cmd)
            self.assertNotIn(b'\n', cmd.replace(b'\r\n', b''))

    def test_images(self):
        d, s, _ = banc.installation._images()
        self.assertEqual(len(d), 276320)
        self.assertEqual(banc.installation._sha(d), "08fde480e209daf7ed19a8c2b07fd6b1e27dceb206fbd0e93b4be8a114af0136")
        self.assertIn((279440, "f35803984474d5c645dbfee1af6fa2f92c30f8ecd60805002483999ef65ed752"),
                      banc.installation.D1_CONNUS)
        self.assertEqual(banc.installation.S3_V11_KIT,
                         (877856, "4a0b0da2a5253cff177fbc7d629c9147cc078df8acae7ed80adb8f58012be5da"))
        self.assertIn(banc.installation.S3_V11_KIT, banc.installation.S3_CONNUS)
        self.assertEqual(len(s), 877824)
        self.assertEqual(banc.installation._sha(s), "05a92c9aad0fb46391d91f38cfb4d21f8c200bd6c00af3416bc7bc190a4d7e1f")
        self.assertIn((294784, "758cde5a26043241adc76c4db91011d63f51bcbec47a09d6354c3f444470db94"),
                      banc.installation.D1_CONNUS)
        self.assertIn((874208, "d538e21073358ff9e73c2741ee6f7c8a0096e12444a2e73c05519a29cdb383b8"),
                      banc.installation.S3_CONNUS)
        self.assertIn((863984, "a499c6c4cb74b08d4fb26b2a763bd03c08b19592f5460727f176ce8999ce6829"),
                      banc.installation.S3_CONNUS)
        self.assertLessEqual(len(d), 0x48000)
        for image in (d, s):
            self.assertNotIn(self.pair, image)


if __name__ == "__main__":
    unittest.main()
