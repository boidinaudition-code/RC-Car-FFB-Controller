"""No device access. Test USB console fragments, clocks and the installer's read-only path."""
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch
import io
import sys
import types
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[3] / "tools"))
import rc_check
import rc_prototype


class Stream:
    def __init__(self, **kw):
        self.opened = False
        self.cleared = False
        self.next = 0

    def open(self):
        assert self.dtr is False and self.rts is False
        self.opened = True

    def close(self):
        self.opened = False

    def reset_input_buffer(self):
        self.cleared = True

    def read(self, n):
        assert self.opened and self.cleared and n > 40
        if clock[0] < self.next:
            return b""
        self.next += 1
        role = "S" if self.port == "COM6" else "C"
        return f"RCCHK1 {role} {self.next*1000} 7\r\n".encode()


clock = [0.]


class Check(unittest.TestCase):
    def test_fragmented_and_stale(self):
        w = rc_check.Window("C")
        w.feed(b"boot\xff\nRCCHK1 C 1", 0)
        w.feed(b"000 7\r\n", .1)
        self.assertFalse(w.ready(.1))
        w.feed(b"RCCHK1 C 2000 7\n", 1.1)
        self.assertTrue(w.ready(1.1))
        self.assertFalse(w.optional)
        self.assertFalse(w.ready(2.6))
        w.feed(b"RCCHK1 C 3000 15\n", 3)
        self.assertFalse(w.ready(3))
        w.feed(b"RCCHK1 C 4000 15\n", 4)
        self.assertTrue(w.optional)
        self.assertTrue(w.ready(4))
        w.feed(b"RCCHK1 C 5000 3\n", 5)
        self.assertFalse(w.ready(5))
        self.assertEqual(w.report(5), ["Acquisition IMU"])

    def test_backlog_reboot_and_wrap(self):
        w=rc_check.Window("S")
        w.feed(b"RCCHK1 S 1000 7\nRCCHK1 S 2000 7\n",1)
        self.assertFalse(w.ready(1))
        w.feed(b"RCCHK1 S 1000 7\n",2)
        self.assertFalse(w.ready(2))
        w.feed(b"RCCHK1 S 4294967200 7\n",3)
        w.feed(b"RCCHK1 S 904 7\n",4)
        self.assertTrue(w.ready(4))
        with self.assertRaises(ValueError):
            w.feed(b"RCCHK1 C 1904 15\n",5)

    def test_passive_only(self):
        parser=rc_prototype.parameters()
        args=["--bench-isolated","--car-port","COM7","--check"]
        with patch.object(rc_prototype.pair, "read_mac") as mac, patch.object(rc_prototype,"idf_command") as idf:
            for flags in (["--only","car"],["--build"],["--unpaired"],["--channel","5"],
                          ["--build","--flash","--controls-qualified"],["--car-port","COM6"]):
                with self.assertRaises(ValueError):
                    rc_prototype.run(parser.parse_args(args+flags))
            with self.assertRaises(ValueError):
                rc_prototype.run(parser.parse_args(args[1:]))
            clock[0]=0
            serial=types.SimpleNamespace(Serial=Stream)
            timer=types.SimpleNamespace(monotonic=lambda:clock[0],
                sleep=lambda s:clock.__setitem__(0,clock[0]+s))
            out=io.StringIO()
            with patch.dict(sys.modules,serial=serial), patch.object(rc_check,"time",timer), redirect_stdout(out):
                rc_prototype.run(parser.parse_args(args))
            self.assertIn("Radio aller-retour",out.getvalue())
            mac.assert_not_called()
            idf.assert_not_called()


if __name__ == "__main__":
    unittest.main()
