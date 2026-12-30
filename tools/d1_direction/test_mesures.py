"""Liaison simulée. Ne nécessite ni pyserial, ni carte, ni alimentation."""
from contextlib import ExitStack, redirect_stdout
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import mesures
from test_direction import capture, line


class Liaison:
    def __init__(self):
        self.banniere = b"\x91\x90\x00\n\xff" + mesures.BOOT
        self.rx = bytearray()
        self.tx = []
        self.service = False
        self.transformer = lambda req, data: data
        self.status = {}
        self.partiel = None

    def reset_input_buffer(self):
        self.rx = bytearray(self.banniere)

    @property
    def in_waiting(self):
        return len(self.rx)

    def read(self, size):
        lu = self.rx[:size]
        del self.rx[:size]
        return bytes(lu)

    def write(self, buf):
        self.tx.append(buf)
        if buf == b"STOP\n":
            self.service = False
            return len(buf)
        identifiant, cmd = buf.decode("ascii").strip().split(" ", 1)
        identifiant = int(identifiant)
        if self.partiel == identifiant:
            return len(buf) - 1
        data = None
        if cmd == "status":
            data = {"mode": "SERVICE_PASSIVE" if self.service else "PASSIVE_IDLE",
                    "isolation_attested": self.service, "nc_open": False, "nc_healthy": True,
                    "nc_event_latched": False, "radio_off": True, "capturing": False,
                    "uart_faults": 0, "dropped_commands": 0, **self.status}
        elif cmd == "service enter isolated":
            self.service = True
        elif cmd == "service exit":
            self.service = False
        elif cmd == "capture pwm 2":
            assert self.service
            largeur = {10: 1514, 20: 1101, 30: 1805, 40: 1517}[identifiant]
            data = capture(identifiant, largeur, identifiant * 300000)["data"]
        else:
            raise AssertionError("Commande inattendue")
        rep = {"kind": "response", "req_id": identifiant, "status": "OK", "code": "OK", "data": data}
        self.rx.extend(self.transformer(identifiant, line(rep)))
        return len(buf)


class TestMesures(unittest.TestCase):
    def setUp(self):
        st = ExitStack()
        self.addCleanup(st.close)
        self.dossier = Path(st.enter_context(tempfile.TemporaryDirectory()))
        self.console = st.enter_context(redirect_stdout(io.StringIO()))
        self.answers = st.enter_context(patch("builtins.input", side_effect=["ISOLE", "", "", "", ""]))
        st.enter_context(patch.object(mesures.time, "sleep"))
        self.liaison = Liaison()

    def lancer(self):
        return mesures.session(self.liaison, self.dossier)

    def echec(self):
        with self.assertRaises((ValueError, RuntimeError, OSError)):
            self.lancer()
        self.assertFalse(list(self.dossier.glob("*.json")))
        self.assertFalse(list(self.dossier.glob("*.jsonl")))

    def test_succes(self):
        rapport = self.lancer()
        note = json.loads(rapport.read_text(encoding="utf-8"))
        self.assertFalse(note["actionnement_autorise"])
        self.assertEqual(note["candidat_us"]["centre"], 1514)
        brutes = rapport.with_suffix(".jsonl").read_bytes()
        self.assertEqual([json.loads(l)["req_id"] for l in brutes.splitlines()], [10, 20, 30, 40])
        self.assertEqual(brutes.count(b"\n"), 4)
        self.assertEqual(sum(b"capture pwm 2" in b for b in self.liaison.tx), 4)
        self.assertFalse(self.liaison.service)
        self.assertIn(b"service exit", self.liaison.tx[-2])
        self.assertTrue(self.liaison.tx[-1].endswith(b" status\n"))

    def test_autre_cadence_conservee_sans_apercu(self):
        def cadence(req, rep):
            if req not in mesures.IDS:
                return rep
            r = json.loads(rep)
            r["data"].update(samples=199, edges_processed=400)
            r["data"]["stats"]["period_us"] = {"min": 9999, "mean": 10000, "max": 10001}
            return line(r)

        self.liaison.transformer = cadence
        with self.assertRaisesRegex(ValueError, "hors du filtre 50 Hz"):
            self.lancer()
        self.assertFalse(self.liaison.service)
        self.assertFalse(list(self.dossier.glob("*.json")))
        brut, = self.dossier.glob("*.jsonl")
        lignes = [json.loads(ligne) for ligne in brut.read_bytes().splitlines()]
        self.assertEqual([r["req_id"] for r in lignes], list(mesures.IDS))
        self.assertTrue(all(r["data"]["samples"] == 199 for r in lignes))

    def test_observation_incoherente_arret_immediat(self):
        self.liaison.transformer = lambda req, rep: (
            rep.replace(b'"samples":99', b'"samples":49') if req == 10 else rep)
        self.echec()
        self.assertEqual(self.liaison.tx[-1], b"STOP\n")
        self.assertNotIn(b"20 capture", b"".join(self.liaison.tx))

    def test_aucun_ordre_sur_boot_etranger(self):
        self.liaison.banniere = mesures.BOOT.replace(b"V1", b"V2")
        self.echec()
        self.assertFalse(self.liaison.tx)

    def test_pas_attestation(self):
        self.answers.side_effect = ["non"]
        self.echec()
        self.assertFalse(self.liaison.tx)

    def test_pas_de_service_sur_defaut(self):
        for k, v in (("nc_open", True), ("nc_healthy", False), ("nc_healthy", 1),
                     ("nc_event_latched", True), ("radio_off", False), ("capturing", True),
                     ("dropped_commands", 1), ("uart_faults", 1), ("isolation_attested", True),
                     ("mode", "SERVICE_PASSIVE")):
            with self.subTest(k=k):
                self.liaison = Liaison()
                self.answers.side_effect = ["ISOLE"]
                self.liaison.status[k] = v
                self.echec()
                self.assertNotIn(b"service enter", b"".join(self.liaison.tx))

    def test_nc_pendant_invite(self):
        def repondre(invite):
            if self.liaison.service:
                self.liaison.rx.extend(b'{"kind":"log","code":"NC_EVENT"}\n')
                return ""
            return "ISOLE"
        self.answers.side_effect = repondre
        self.echec()
        self.assertEqual(self.liaison.tx[-1], b"STOP\n")
        self.assertNotIn(b"capture pwm", b"".join(self.liaison.tx))

    def test_trames_et_erreurs(self):
        for changement in (lambda r: mesures.BOOT, lambda r: r + r,
                           lambda r: r.replace(b'"req_id":10', b'"req_id":11'),
                           lambda r: r.replace(b'"status":"OK"', b'"status":"ERR"'),
                           lambda r: r.replace(b'OBSERVED', b'NC_EVENT'),
                           lambda r: b'{"kind":"log","code":"NC_EVENT"}\n',
                           lambda r: r.replace(b'"req_id":10', b'"req_id":10,"req_id":10'),
                           lambda r: b"x" * 512 + b"\n"):
            self.liaison = Liaison()
            self.answers.side_effect = ["ISOLE", "", "", "", ""]
            self.liaison.transformer = lambda req, rep: changement(rep) if req == 10 else rep
            self.echec()
            self.assertEqual(self.liaison.tx[-1], b"STOP\n")
            self.assertNotIn(b"20 capture", b"".join(self.liaison.tx))

    def test_interruption(self):
        self.answers.side_effect = ["ISOLE", KeyboardInterrupt]
        with self.assertRaises(KeyboardInterrupt):
            self.lancer()
        self.assertEqual(self.liaison.tx[-1], b"STOP\n")

    def test_delai(self):
        self.liaison.transformer = lambda req, rep: rep[:-1] if req == 10 else rep
        t = 0

        def maintenant():
            nonlocal t
            t += 0.0001 if self.liaison.in_waiting else 0.15
            return t

        with patch.object(mesures.time, "monotonic", side_effect=maintenant):
            self.echec()
        self.assertEqual(self.liaison.tx[-1], b"STOP\n")

    def test_postcondition(self):
        def compromettre(req, rep):
            if req == 40:
                self.liaison.status["dropped_commands"] = 1
            return rep
        self.liaison.transformer = compromettre
        self.echec()
        self.assertEqual(self.liaison.tx[-1], b"STOP\n")

    def test_ecriture_partielle(self):
        self.liaison.partiel = 20
        self.echec()
        self.assertIn(b"STOP\n", self.liaison.tx[-1])
        self.assertEqual(self.liaison.tx.count(b"20 capture pwm 2\n"), 1)


if __name__ == "__main__":
    unittest.main()
