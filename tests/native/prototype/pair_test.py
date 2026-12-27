"""Portable provisioning test. esptool and idf.py are never called on a board."""
from contextlib import redirect_stdout
from dataclasses import replace
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
import rc_pair as pair
import rc_prototype as proto
import rc_car_config as car_config

STATION = pair.mac("02:00:00:00:00:01")
CAR = pair.mac("02:00:00:00:00:02")
CYD = pair.mac("02:00:00:00:00:03")
PORTS = {"COM6": STATION, "COM7": CAR, "COM5": CYD}
FLASH = ["--build", "--flash", "--bench-isolated", "--car-port", "COM7"]
SETUP = ["--setup-imu", "bench-1", "--axes=+Y-X+Z", "--address", "0x6a"]


class Provisioning(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.out = Path(tmp.name).resolve()
        self.file = self.out / pair.HEADER

    def provision(self):
        return pair.provision(self.out, STATION, CAR, 6, True)

    def cli(self, *args):
        opts = proto.parameters().parse_args(["--out", str(self.out), *args])
        output = io.StringIO()
        with redirect_stdout(output), patch.object(proto, "idf_command", return_value=["idf.py"]):
            proto.run(opts)
        return output.getvalue()

    def test_isolation_identity_and_channel(self):
        with self.assertRaises(ValueError):
            pair.provision(ROOT / "build", STATION, CAR, 6, True)
        with self.assertRaises(ValueError):
            pair.provision(self.out, STATION, CAR, 6, False)
        for value in ("", "FF:FF:FF:FF:FF:FF", "03:00:00:00:00:01", "00:00:00:00:00:00"):
            with self.assertRaises(ValueError):
                pair.mac(value)
        for peer, channel in ((STATION, 6), (CAR, 0), (CAR, 12)):
            with self.assertRaises(ValueError):
                pair.provision(self.out, STATION, peer, channel, True)
        self.assertFalse(self.file.exists())
        known = self.provision()
        self.assertEqual(known, pair.load(self.out))
        self.assertEqual(known, self.provision())
        self.assertNotEqual(known.pmk, known.lmk)
        if os.name == "posix":
            self.assertEqual(self.file.stat().st_mode & 0o077, 0)
        for changes in (dict(station=CAR, car=STATION), dict(channel=11)):
            p = replace(known, **changes)
            with self.assertRaises(ValueError):
                pair.provision(self.out, p.station, p.car, p.channel, True)
            self.assertEqual(pair.load(self.out), known)
        for changes in (dict(lmk=known.pmk), dict(lmk=bytes(16)), dict(pmk=bytes(12))):
            with self.assertRaises(ValueError):
                pair.encode(replace(known, **changes))
        self.file.write_bytes(pair.encode(known).replace(b"true", b"false"))
        with self.assertRaises(ValueError):
            self.provision()

    @patch.object(subprocess, "run")
    def test_serial(self, run):
        report = "esptool.py v4.8.1\nChip is ESP32-S3 (QFN56)\nMAC: 02:00:00:00:00:01\n"
        run.return_value = subprocess.CompletedProcess([], 0, report * 2)
        self.assertEqual(pair.read_mac("COM6"), STATION)
        cmd = run.call_args.args[0]
        self.assertEqual(cmd[-6:], ["--chip", "esp32s3", "--port", "COM6", "--no-stub", "read_mac"])
        with self.assertRaises(ValueError):
            pair.read_mac("COM6", "esp32")
        run.return_value = subprocess.CompletedProcess([], 0, report.replace("ESP32-S3", "ESP32-D0WD-V3"))
        self.assertEqual(pair.read_mac("COM5", "esp32"), STATION)
        for rc, text in ((1, report), (0, "missing"), (0, report + "MAC: 02:00:00:00:00:02\n")):
            run.return_value = subprocess.CompletedProcess([], rc, text)
            with self.assertRaises(ValueError):
                pair.read_mac("COM6")
        with self.assertRaises(ValueError):
            pair.read_mac("socket://remote:1234")
        with self.assertRaises(ValueError):
            pair.read_mac("@other_args.txt")

    @patch.object(subprocess, "run")
    def test_idf_release(self, run):
        sdk = self.out / "tools" / "idf.py"
        sdk.parent.mkdir()
        sdk.touch()
        with patch.dict(os.environ, {"IDF_PATH": str(self.out)}):
            run.return_value = subprocess.CompletedProcess([], 0, "ESP-IDF v5.4.2\n")
            self.assertEqual(proto.idf_command(), [sys.executable, str(sdk)])
            run.return_value = subprocess.CompletedProcess([], 0, "ESP-IDF v5.4.20\n")
            with self.assertRaises(ValueError):
                proto.idf_command()

    @patch.object(pair, "read_mac")
    @patch.object(subprocess, "run")
    def test_offline(self, run, read):
        self.cli("--unpaired", "--build")
        commands = [c.args[0] for c in run.call_args_list]
        self.assertEqual([cmd[-1] for cmd in commands], ["build"] * 3)
        self.assertFalse(self.file.exists())
        self.assertNotIn("RC_PROTOTYPE=ON", commands[0])
        self.assertIn("IDF_TARGET=esp32", commands[0])
        for cmd in commands[1:]:
            self.assertIn("RC_PAIRING_DIR=", cmd)
            self.assertIn("RC_PROTOTYPE=ON", cmd)
        self.provision()
        self.cli("--build", "--only", "station", "--controls-qualified")
        cmd = run.call_args.args[0]
        self.assertIn("RC_CONTROLS_QUALIFIED=ON", cmd)
        self.assertIn("RC_FFB_QUALIFIED=OFF", cmd)
        self.cli("--build", "--only", "station", "--ffb-qualified", "--controls-qualified")
        self.assertIn("RC_FFB_QUALIFIED=ON", run.call_args.args[0])
        self.assertIn("RC_CONTROLS_QUALIFIED=ON", run.call_args.args[0])
        read.assert_not_called()

    @patch.object(pair, "read_mac")
    @patch.object(subprocess, "run")
    def test_no_implicit_hardware(self, run, read):
        for opts in ([], ["--build"], ["--flash", "--build"], ["--flash", "--bench-isolated"],
                     ["--build", "--only", "car", "--controls-qualified"],
                     ["--build", "--unpaired", "--ffb-qualified"], [*FLASH, "--unpaired"],
                     ["--bench-isolated", "--car-port", "com6"]):
            with self.assertRaises(ValueError):
                self.cli(*opts)
        read.assert_not_called()
        run.assert_not_called()

    @patch.object(pair, "read_mac", side_effect=lambda port, *a: PORTS[port])
    @patch.object(subprocess, "run")
    def test_private_build_and_flash(self, run, read):
        output = self.cli(*FLASH)
        known = pair.load(self.out)
        for key in (known.pmk, known.lmk):
            self.assertNotIn(",".join(map(str, key)), output)
            self.assertNotIn(key.hex(), output)
        commands = [c.args[0] for c in run.call_args_list]
        self.assertEqual([c[-1] for c in commands], ["build"]*3 + ["flash"]*3)
        self.assertEqual([c[-2] for c in commands[3:]], ["COM5", "COM6", "COM7"])
        self.assertIn("RC_FFB_QUALIFIED=OFF", commands[1])
        self.assertIn("RC_CONTROLS_QUALIFIED=OFF", commands[1])
        for cmd in commands[1:3]:
            self.assertIn("RC_PAIRING_DIR=" + self.out.as_posix(), cmd)
        dirs = {Path(c[c.index("-B")+1]) for c in commands}
        self.assertEqual(len(dirs), 3)
        for cmd in commands:
            build = Path(cmd[cmd.index("-B")+1])
            self.assertIn(self.out, build.parents)
            self.assertIn("SDKCONFIG=" + (build / "sdkconfig").as_posix(), cmd)
        run.reset_mock()
        read.reset_mock()
        self.cli(*FLASH, "--only", "car", *SETUP)
        self.assertEqual(pair.load(self.out), known)
        self.assertEqual(run.call_count, 2)
        self.assertEqual({c.args[0] for c in read.call_args_list}, {"COM7"})
        self.assertIn("car-paired-local", " ".join(run.call_args.args[0]))

    @patch.object(pair, "read_mac", side_effect=lambda port, *a: PORTS[port])
    @patch.object(subprocess, "run")
    def test_setup_imu_and_reuse(self, run, read):
        with patch.object(proto.rc_check, "watch") as check:
            output = self.cli(*FLASH, *SETUP, "--check")
            check.assert_called_once_with({"cyd":"COM5","station":"COM6","car":"COM7"})
            self.assertEqual([cmd.args[0][-1] for cmd in run.call_args_list], ["build"]*3+["flash"]*3)
        self.assertNotIn(CAR.hex().upper(), output)
        profile = car_config.load_profile(self.out)
        self.assertEqual(profile["board"], "S3-" + CAR.hex().upper())
        self.assertEqual(profile["address"], 0x6a)
        self.assertEqual(profile["axes"], "+Y-X+Z")
        for field in ("servo", "esc", "imu", "mounting", "qualification"):
            self.assertEqual(profile[field], field + "-bench-1")
        self.assertFalse(profile.get("qualify_pwm_50hz"))
        manifest = self.out / "rc_car_manifest.json"
        initial = manifest.read_bytes()
        with redirect_stdout(io.StringIO()):
            car_config.main(["--dir", str(self.out), "--reuse-manifest", "--qualify-pwm-50hz",
                             "--servo-us", "1100", "1500", "1700", "--esc-us", "1400", "1900",
                             "--cap-pct", "0", "--revision", "1"])
        self.assertEqual(initial, manifest.read_bytes())
        calibrated = car_config.load_profile(self.out)
        self.assertTrue(calibrated["qualify_pwm_50hz"])
        read.reset_mock()
        run.reset_mock()
        with self.assertRaisesRegex(ValueError, "Retirer --setup-imu"):
            self.cli(*FLASH, *SETUP)
        self.assertEqual(car_config.load_profile(self.out), calibrated)
        run.assert_not_called()
        read.assert_not_called()
        with self.assertRaisesRegex(ValueError, "sans autorisation PWM"):
            self.cli(*FLASH, "--check")
        run.assert_not_called()
        self.cli(*FLASH, "--only", "car")
        self.assertEqual(run.call_count, 2)

    @patch.object(pair, "read_mac")
    @patch.object(subprocess, "run")
    def test_setup_requires_full_input(self, run, read):
        for args in (SETUP[:2], SETUP[:-2], SETUP[2:], [*SETUP, "--only", "station"]):
            with self.assertRaises(ValueError):
                self.cli(*FLASH, *args)
        with self.assertRaises(ValueError):
            self.cli("--build", *SETUP)
        self.assertFalse(self.file.exists())
        read.assert_not_called()
        run.assert_not_called()

    @patch.object(pair, "read_mac", side_effect=lambda port, *a: PORTS[port])
    @patch.object(subprocess, "run")
    def test_incomplete_profile_and_swapped_board(self, run, read):
        self.cli("--bench-isolated", "--car-port", "COM7", *SETUP)
        for path in (self.out / name for name in proto.PROFILE):
            raw = path.read_bytes()
            path.unlink()
            with self.assertRaisesRegex(ValueError, "incomplet"):
                self.cli(*FLASH)
            with self.assertRaisesRegex(ValueError, "Retirer --setup-imu"):
                self.cli(*FLASH, *SETUP)
            self.assertFalse(path.exists())
            path.write_bytes(raw)
        self.file.unlink()
        pair.provision(self.out, STATION, CYD, 6, True)
        with self.assertRaisesRegex(ValueError, "S3 voiture"):
            self.cli("--build", "--flash", "--only", "car", "--car-port", "COM5", "--bench-isolated")
        run.assert_not_called()

    @patch.object(pair, "read_mac")
    @patch.object(subprocess, "run")
    def test_no_flash_after_failure(self, run, read):
        self.provision()
        read.return_value = CAR
        with self.assertRaises(ValueError):
            self.cli(*FLASH)
        run.assert_not_called()
        read.side_effect = [CAR, STATION]
        with self.assertRaises(ValueError):
            self.cli(*FLASH, "--only", "car")
        self.assertEqual([c.args[0][-1] for c in run.call_args_list], ["build"])
        run.reset_mock()
        read.side_effect = [STATION, CAR, CYD]
        run.side_effect = [None, subprocess.CalledProcessError(1, ["idf.py"])]
        with self.assertRaises(subprocess.CalledProcessError):
            self.cli(*FLASH)
        self.assertEqual([c.args[0][-1] for c in run.call_args_list], ["build", "build"])

    @patch.object(pair, "read_mac", return_value=CAR)
    @patch.object(subprocess, "run")
    def test_profile_changed_during_build(self, run, read):
        self.provision()
        run.side_effect = lambda *a, **k: (self.out / "rc_car_local.hpp").touch()
        with self.assertRaises(ValueError):
            self.cli(*FLASH, "--only", "car")
        self.assertEqual([c.args[0][-1] for c in run.call_args_list], ["build"])

    def test_cpp_boot(self):
        self.provision()
        for header in ("esp_event.h", "esp_mac.h", "esp_netif.h"):
            (self.out / header).touch()
        includes = [self.out, ROOT / "tests/native/radio/sdk_mock"]
        includes.extend(ROOT / "components" / p / "include" for p in ("contracts", "wire", "radio"))
        exe = self.out / ("probe.exe" if os.name == "nt" else "probe")
        cmd = ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic",
               *("-I" + str(path) for path in includes),
               str(Path(__file__).with_name("pair_start.cpp")), "-o", str(exe)]
        for opts in ([], ["-DRC_HAS_LOCAL_PAIRING=1"]):
            subprocess.run(cmd + opts, check=True)
            out = subprocess.check_output([str(exe)], text=True)
            self.assertEqual("RC unpaired" in out, not opts)
            self.assertEqual("RC radio: encrypted peer configured" in out, bool(opts))


if __name__ == "__main__":
    unittest.main()
