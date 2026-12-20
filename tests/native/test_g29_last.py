"""Aucun accès série réel. python -B tests/native/test_g29_last.py"""
import io
import json
from pathlib import Path
import sys
import types
import unittest
from contextlib import redirect_stderr, redirect_stdout
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from g29_last import PROFILE, PROFILE_51, ReadError, main, read_last

BASE = dict(profile=PROFILE, phase="done", method="offset", trial_id=1,
            healthy=1, output_enabled=False, locked=True, play_ack=1,
            stop_ack=1, stop_request_ms=1920, stop_ack_ms=1940, stop_ok=1,
            min_delta_raw=-3, max_delta_raw=10, cap=6, peak=12, updates=95)


def line(**fields):
    return json.dumps(dict(BASE, **fields)).encode("ascii") + b"\r\n"


class FakeSerial:
    def __init__(self, *chunks):
        self.chunks = iter(chunks)
        self.writes = []
        self.closed = False

    def open(self):
        self.open_args = (self.port, self.dtr, self.rts)

    def close(self):
        self.closed = True

    def write(self, data):
        self.writes.append(data)
        return len(data)

    def read_until(self, delimiter, size):
        assert delimiter == b"\n" and size <= 2048
        return next(self.chunks, b"")


class TestReader(unittest.TestCase):
    def cli(self, port):
        def factory(**settings):
            self.assertIsNone(settings["port"])
            self.assertEqual(settings["baudrate"], 115200)
            return port

        out, err = io.StringIO(), io.StringIO()
        with patch.dict(sys.modules, {"serial": types.SimpleNamespace(Serial=factory)}), \
                patch.object(sys, "argv", ["g29_last.py", "--port", "COM6"]), \
                redirect_stdout(out), redirect_stderr(err):
            code = main()
        self.assertEqual(port.open_args, ("COM6", False, False))
        self.assertEqual(port.writes, [b"sv_status\n"])
        self.assertTrue(port.closed)
        return code, out.getvalue(), err.getvalue()

    def test_v5_fragmented_noise_and_private_fields(self):
        packet = line(token="PRIVATE", reason="PRIVATE", other="PRIVATE", sign="PRIVATE")
        port = FakeSerial(b"boot\r\n", b"[]\n", b"{bad}\n",
                          b'{"drive":"prepared","token":"PRIVATE"}\n',
                          packet[:25], b"", packet[25:])
        code, out, err = self.cli(port)
        self.assertEqual(code, 0)
        self.assertEqual(len(out.splitlines()), 1)
        self.assertEqual(json.loads(out), BASE)
        self.assertNotIn("PRIVATE", out + err)

    def test_v51_status(self):
        status = dict(BASE, profile=PROFILE_51, requested_permille=175, peak_permille=172,
                      limits=[75, 200, 125, 75])
        code, out, _ = self.cli(FakeSerial(line(**status)))
        self.assertEqual(code, 0)
        self.assertEqual(json.loads(out), status)

    def test_v51_invalid_limits(self):
        packet = line(profile=PROFILE_51, limits=[75, "PRIVATE", 125, 75])
        self.assertNotIn("limits", read_last(FakeSerial(packet)))

    def test_reset(self):
        for msg in (b"ESP-ROM:esp32s3-20210327\n", b"rst:0x1 (POWERON)\n"):
            code, out, err = self.cli(FakeSerial(msg, line()))
            self.assertEqual((code, out), (1, ""))
            self.assertIn("redémarré", err)

    def test_new_prepare_overwrites_previous_trial(self):
        for fields in (dict(trial_id=0), dict(phase="ready"), dict(phase="abort", method="none")):
            code, out, err = self.cli(FakeSerial(line(**fields)))
            self.assertEqual(code, 2)
            self.assertIn("Aucun bilan moteur", err)
            self.assertIn("trial_id", json.loads(out))

    def test_active(self):
        for packet in (line(phase="playing", output_enabled=True), line(phase="abort", stop_ack=0)):
            code, out, err = self.cli(FakeSerial(packet))
            self.assertEqual(code, 2)
            self.assertIn("24 V", err)
            self.assertIn("trial_id", json.loads(out))

    def test_incompatible(self):
        code, out, err = self.cli(FakeSerial(line(profile="PRIVATE")))
        self.assertEqual((code, out), (1, ""))
        self.assertIn("incompatible", err)
        self.assertNotIn("PRIVATE", err)

    def test_oversize_and_timeout(self):
        with self.assertRaises(ReadError):
            read_last(FakeSerial(b"x"*2048, b"y"))
        with self.assertRaises(ReadError):
            read_last(FakeSerial(), timeout=0)

    def test_busy_port(self):
        out, err = io.StringIO(), io.StringIO()
        port = FakeSerial()
        with patch.object(port, "open", side_effect=OSError("PRIVATE")), \
                patch.dict(sys.modules, {"serial": types.SimpleNamespace(Serial=lambda **kw: port)}), \
                patch.object(sys, "argv", ["g29_last.py"]), redirect_stdout(out), redirect_stderr(err):
            self.assertEqual(main(), 1)
        self.assertIn("indisponible", err.getvalue())
        self.assertNotIn("PRIVATE", err.getvalue())
        self.assertEqual((out.getvalue(), port.writes), ("", []))


if __name__ == "__main__":
    unittest.main()
