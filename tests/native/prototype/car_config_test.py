"""Synthetic local car configurations only. No board is contacted."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
import rc_car_config as config


class CarConfigTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.args = ["--dir", str(self.folder), "--board", "test1", "--imu", "test2",
                     "--mounting", "test3", "--servo", "test4", "--esc", "test5",
                     "--qualification", "test6", "--address", "0x6a", "--axes", "+X+Y+Z"]
        self.pwm = ["--qualify-pwm-50hz", "--servo-us", "1050", "1410", "1650",
                    "--esc-us", "1540", "950", "--cap-pct", "6", "--revision", "1"]

    def run_config(self, *extra):
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            config.main(self.args + list(extra))
        return (self.folder / "rc_car_local.hpp").read_text(encoding="ascii")

    def test_identity(self):
        header = self.run_config()
        self.assertNotIn("RC_CAR_REVISION", header)
        manifest = (self.folder / "rc_car_manifest.json").read_bytes()
        self.assertEqual(json.dumps(json.loads(manifest), separators=(",", ":"), sort_keys=True).encode(),
                         manifest)
        digest = hashlib.sha256(manifest).digest()
        expected = ", ".join(f"0x{b:02x}" for b in digest)
        self.assertIn(expected, header)
        self.args[-1] = "-X-Y+Z"
        self.args[-2:] = ["--axes=-X-Y+Z"]
        self.assertNotIn(expected, self.run_config())

    def test_measurements(self):
        header = self.run_config(*self.pwm)
        self.assertIn("RC_CAR_REVISION 1u", header)
        self.assertIn("RC_CAR_CAP_PCT 6", header)
        self.assertIn("RC_CAR_SERVO_US 1050, 1410, 1650", header)
        self.assertIn("RC_CAR_ESC_US 1540, 950", header)
        self.assertNotIn("RC_CAR_ESC_US", self.run_config())

    def test_rejections(self):
        for bad in [
            self.pwm[1:], self.pwm[:-2],
            ["--address", "0x69"], ["--axes", "+Y+X+Z"], ["--axes", "+X+Y+Y"],
            ["--servo", "bad id"], ["--dir", str(ROOT)],
        ]:
            with self.assertRaises(SystemExit):
                self.run_config(*bad)
        for i, bad in [(2, "399"), (3, "1700"), (7, "1540"), (9, "21"), (11, "0")]:
            attempt = self.pwm.copy()
            attempt[i] = bad
            with self.assertRaises(SystemExit):
                self.run_config(*attempt)
        self.assertFalse((self.folder / "rc_car_local.hpp").exists())


if __name__ == "__main__":
    unittest.main()
