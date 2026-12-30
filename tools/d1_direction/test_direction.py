"""Contrôles du rapport de direction. Données synthétiques au format SERVO_CAPTURE V1."""
import json
from pathlib import Path
import tempfile
import unittest

import direction


IDS = (3, 5, 7, 9)


def capture(req_id, high, start):
    def stats(x):
        return {"min": x - 1, "mean": x, "max": x + 1}
    return {
        "kind": "response", "req_id": req_id, "status": "OK", "code": "OK",
        "data": {"quality": "OBSERVED", "start_us_u32": start & 0xFFFFFFFF,
                 "duration_us": 2000000, "elapsed_us": 2000001, "samples": 99,
                 "edges_processed": 200, "clipped_start": 0, "clipped_end": 1,
                 "rejected": 0, "stats": {"high_us": stats(high), "period_us": stats(20000)}}
    }


def session(widths=(1514, 1101, 1805, 1517)):
    return [capture(req, width, 0xFFFFFFFF - 500000 + i * 3000000)
            for i, (req, width) in enumerate(zip(IDS, widths))]


def line(value):
    return json.dumps(value, separators=(",", ":")).encode("ascii") + b"\n"


class DirectionTests(unittest.TestCase):
    def test_asymetrie_et_troncature_vers_zero(self):
        frames = session()
        note = direction.analyser(list(map(line, frames)), IDS)
        self.assertEqual(note, direction.analyser(frames, IDS))
        self.assertFalse(note["actionnement_autorise"])
        self.assertEqual(note["candidat_us"], {"gauche": 1101, "centre": 1514, "droite": 1805})
        self.assertIn("1514", direction.apercu(note))
        self.assertEqual(direction.interpoler(note["candidat_us"], 500), 1308)
        self.assertEqual(direction.interpoler(note["candidat_us"], -500), 1659)
        self.assertEqual(direction.interpoler(note["candidat_us"], 0), 1514)

    def test_sens_inverse(self):
        c = direction.analyser(session((1425, 1780, 1100, 1426)), IDS)["candidat_us"]
        ys = [direction.interpoler(c, x) for x in range(-1000, 1001)]
        self.assertEqual((ys[0], ys[1000], ys[-1]), (1100, 1425, 1780))
        self.assertEqual(ys, sorted(ys))
        for x in (1001, -1001, 1.0, False):
            with self.assertRaises(ValueError):
                direction.interpoler(c, x)

    def test_chronologie_et_identifiants(self):
        frames = session()
        for ids in ((3, 5, 7), (3, 5, 7, 7), (3, 5, 7, 11), (True, 5, 7, 9), (3, 5, 7, 2**32)):
            with self.assertRaises(ValueError):
                direction.analyser(frames, ids)
        with self.assertRaises(ValueError):
            direction.analyser(frames[::-1], IDS)
        with self.assertRaises(ValueError):
            direction.analyser(frames[:-1], IDS)
        for t in (frames[1]["data"]["start_us_u32"], 0, 4400000):
            frames[2]["data"]["start_us_u32"] = t
            with self.assertRaises(ValueError):
                direction.analyser(frames, IDS)

    def test_troncature_doublon_intrus(self):
        raw = line(session()[0])
        for bad in (raw[:-1], raw + raw, raw.replace(b'"min":', b'"min":23,"min":'),
                    raw.replace(b'"req_id":3', b'"req_id":3.0'), raw.replace(b'"min":', b'"x":'),
                    raw.replace(b'"quality":', b'"other":null,"quality":'), b"{}\n", b"[]\n", b'\xf1\n'):
            with self.assertRaises(ValueError):
                direction.verifier_capture(bad, 3)

    def test_erreurs_firmware(self):
        for key, value in (("kind", "log"), ("status", "BUSY"), ("code", "NOT_HEALTHY"),
                           ("data", None), ("req_id", False), ("req_id", 0)):
            r = session()[0]
            r[key] = value
            with self.assertRaises(ValueError):
                direction.verifier_capture(r, 3)

    def test_donnees_incoherentes(self):
        for key, value in (("quality", "NC_EVENT"), ("rejected", 1), ("stats", None),
                           ("start_us_u32", 2**32), ("duration_us", 1000000), ("elapsed_us", 2005001),
                           ("elapsed_us", 1999999), ("samples", 0), ("samples", 1), ("clipped_end", 0),
                           ("clipped_start", True), ("clipped_start", 2), ("edges_processed", 201)):
            with self.subTest(key=key, value=value):
                r = session()[0]
                r["data"][key] = value
                with self.assertRaises(ValueError):
                    direction.verifier_capture(r, 3)

    def test_couverture(self):
        for n in (15, 96, 101, 10000):
            r = session()[0]
            r["data"].update(samples=n, edges_processed=2 * n + 2)
            with self.assertRaises(ValueError):
                direction.verifier_capture(r, 3)
        for clip, n in ((0, 199), (0, 200), (1, 200), (1, 201)):
            r = session()[0]
            r["data"].update(clipped_start=clip, edges_processed=n)
            direction.verifier_capture(r, 3)

    def test_stats(self):
        for signal, key, value in (("high_us", "max", 19999), ("high_us", "mean", 1515),
                                   ("high_us", "mean", True), ("high_us", "min", 0),
                                   ("period_us", "max", 20301), ("period_us", "min", 19699),
                                   ("period_us", "mean", 19850), ("high_us", "min", 1488)):
            r = session()[0]
            r["data"]["stats"][signal][key] = value
            with self.assertRaises(ValueError):
                direction.verifier_capture(r, 3)

    def test_refus_ambiguite_et_retour(self):
        for widths in ((1514, 1500, 1200, 1514), (1514, 1101, 1514, 1514), (1514, 1512, 1700, 1514),
                       (1514, 1100, 1800, 1550), (1514, 1100, 1800, 150), (1514, 1200, 20001, 1514)):
            with self.assertRaises(ValueError):
                direction.analyser(session(widths), IDS)

    def test_rapport_sans_ecrasement(self):
        rapport = direction.analyser(session(), IDS)
        with tempfile.TemporaryDirectory() as d:
            chemin = Path(d) / "mesures.json"
            direction.enregistrer(rapport, chemin)
            self.assertEqual(json.loads(chemin.read_text(encoding="utf-8")), rapport)
            with self.assertRaises(FileExistsError):
                direction.enregistrer(rapport, chemin)


if __name__ == "__main__":
    unittest.main()
