"""Simulated V5.3 serial dialogue, no Tk or serial port required."""
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from g29_center import Center, PROFILE

TOKEN = "a"*32
STATUS = dict(profile=PROFILE, healthy=1, stop_ok=1, fault="none", phase="idle", qualified=1,
              output_enabled=False, angle10=0, epoch=3)


class TestCenter(unittest.TestCase):
    def setUp(self):
        self.lines = []
        self.c = Center(self.lines.append)
        self.c.poll(0, True)
        self.c.receive(STATUS, 8, True)

    def send(self, t, **data):
        self.c.receive(data, t, True)

    def prepare(self):
        self.assertTrue(self.c.start(10, True))
        self.assertEqual(self.lines[-1], "pulse_prepare")
        self.send(25, queued=True)
        self.send(40, phase="center")
        for t in range(50, 551, 50):
            self.c.poll(t, True)
        self.send(550, phase="ready")
        self.assertEqual(self.lines[-1], "drive prepare center 10")

    def launch(self):
        self.prepare()
        self.send(565, drive="prepared", token=TOKEN)
        self.assertEqual(self.lines[-2:], ["drive confirm "+TOKEN, f"drive hold {TOKEN} 1 10"])

    def reply(self, expected, t, **fields):
        d = dict(drive="active" if expected == 1 else "held", seq=expected, angle10=18, clip=0, live=0)
        self.send(t, **dict(d, **fields))

    def test_wait_for_usb_before_prompting(self):
        self.launch()
        self.reply(1, 575)
        self.assertNotIn("Tourner doucement", self.c.caption(590))
        self.c.poll(615, True)
        self.reply(2, 635, clip=1)
        self.assertIn("Tourner doucement", self.c.caption(640))

    def test_stop_change_during_confirmation(self):
        self.prepare()
        self.c.set_gain(30, 551)
        self.send(565, drive="prepared", token=TOKEN)
        self.assertEqual(self.lines[-1], "STOP")

    def test_off_center(self):
        self.c.receive(dict(STATUS, steer_raw=33000, axis_center=32672), 10, True)
        self.assertFalse(self.c.start(11, True))
        self.assertIn("centre", self.c.caption(12))

    def test_idle_only(self):
        self.assertTrue(self.c.can_start(20))
        self.c.poll(301, True)
        self.assertFalse(self.c.start(302, False))
        self.assertEqual(self.lines, ["sv_status", "sv_status"])
        self.assertFalse(self.c.start(700, True))

    def test_prerequisites(self):
        for blocked in (dict(healthy=0), dict(stop_ok=0), dict(qualified=0), dict(fault="reset"),
                        dict(epoch=0), dict(profile="G29_FFB_DRIVE_V5_2"), dict(angle10=None),
                        dict(phase="playing"), dict(output_enabled=True)):
            self.setUp()
            self.c.receive(dict(STATUS, **blocked), 9, True)
            self.assertFalse(self.c.start(10, True))

    def test_enable_direction(self):
        self.c.receive(dict(STATUS, qualified=0), 9, True)
        self.assertEqual(self.lines[-1], "steer_display_on")
        self.assertFalse(self.c.can_start(12))

    def test_ack_only_explicit(self):
        for fault in ("usb", "reset", "none", "storage", "trial"):
            self.c.receive(dict(STATUS, fault=fault), 9, True)
            self.assertNotIn("sv_ack", self.lines)
            self.c.ack(12)
            self.assertEqual("sv_ack" in self.lines, fault in ("usb", "reset"))
            self.setUp()

    def test_in_flight_status(self):
        self.c.poll(300, True)
        self.assertTrue(self.c.start(310, True))
        self.assertEqual(self.lines[-1], "sv_status")
        self.c.receive(STATUS, 333, True)
        self.assertEqual(self.lines[-1], "pulse_prepare")

    def test_epoch_change(self):
        self.c.poll(300, True)
        self.assertTrue(self.c.start(310, True))
        self.c.receive(dict(STATUS, epoch=8), 311, True)
        self.assertEqual(self.lines[-1], "STOP")

    def test_invalid_token(self):
        for token in ("0"*32, "abc", TOKEN+"f", 1, None):
            self.setUp()
            self.prepare()
            self.send(565, drive="prepared", token=token)
            self.assertEqual(self.lines[-1], "STOP")

    def test_gain(self):
        self.launch()
        self.reply(1, 579, clip=1)
        self.assertIn("Tourner doucement", self.c.caption(580))
        self.c.set_gain(100, 585)
        self.c.poll(615, True)
        self.assertEqual(self.lines[-1], f"drive hold {TOKEN} 2 100")
        self.reply(2, 635, live=1, clip=5, angle10=-30)
        self.assertTrue(self.c.live)
        self.assertEqual((self.c.angle, self.c.clip), (-30, 5))
        self.c.set_gain(1, 644)
        self.c.poll(665, True)
        self.assertEqual(self.lines[-1], f"drive hold {TOKEN} 3 1")
        self.c.set_gain(0, 670)
        self.assertEqual(self.lines[-1], "STOP")
        self.c.set_gain(42, 680)
        self.reply(3, 695, live=1)
        self.assertFalse(self.c.busy)
        self.assertEqual(self.lines[-1], "STOP")

    def test_invalid_gain(self):
        for n in (False, None, "99", -1, 0, 101, 2.5):
            self.c.set_gain(n, 12)
            self.assertFalse(self.c.start(13, True))

    def test_keyboard_focus(self):
        self.launch()
        self.c.poll(580, False)
        self.c.poll(590, True)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.c.busy)

    def test_lost_focus_before_handshake(self):
        self.prepare()
        self.c.receive(dict(drive="prepared", token=TOKEN), 565, False)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.c.busy)

    def test_expired_reply(self):
        self.launch()
        for t in (615, 665, 715):
            self.c.poll(t, True)
        self.reply(1, 745)
        self.assertEqual(self.lines[-1], "STOP")

    def test_ui_lag(self):
        self.launch()
        self.reply(1, 575)
        self.c.poll(720, True)
        self.assertEqual(self.lines[-1], "STOP")

    def test_malformed(self):
        for msg in (dict(seq=2), dict(seq=False), dict(drive="held"), dict(clip=256),
                    dict(angle10=-1351), dict(live=2), dict(error="unknown_cmd")):
            self.setUp()
            self.launch()
            self.reply(1, 575, **msg)
            self.assertEqual(self.lines[-1], "STOP")

    def test_no_late_ready(self):
        self.c.start(10, True)
        self.send(25, queued=True)
        for t in range(50, 2100, 50):
            self.c.poll(t, True)
        self.send(2100, phase="ready")
        self.assertEqual(self.lines[-1], "STOP")

    def test_session_limit_and_no_status_during_effect(self):
        self.launch()
        for seq in range(1, 581):
            t = 565+(seq-1)*50
            self.reply(seq, t+10, live=int(seq>30))
            self.c.poll(t+50, True)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertEqual(self.lines.count("sv_status"), 1)
        self.assertFalse(self.c.busy)
        self.assertEqual(sum(m.startswith("drive hold ") for m in self.lines), 580)

    def test_step_limit_summary(self):
        self.launch()
        self.reply(1, 575)
        self.send(605, trial_id=1, phase="abort", reason="step_limit", stop_ack=1,
                  step_raw=901, step_dt_ms=10, step_limit_raw=900, max_gap_ms=20)
        self.assertEqual(self.lines[-1], "STOP")
        for key, value in (("step_raw", 901), ("step_dt_ms", 10), ("step_limit_raw", 900),
                           ("max_gap_ms", 20), ("reason", "step_limit")):
            self.assertEqual(self.c.result[key], value)

    def test_stop_and_result(self):
        self.launch()
        self.reply(1, 575)
        self.c.stop(590, "STOP")
        self.send(605, drive="stopped")
        self.send(840, trial_id=1, stop_ack=1, stop_ack_ms=270, reason="none",
                  token=TOKEN, unexpected=TOKEN, method=TOKEN)
        self.assertNotIn(TOKEN, json.dumps(self.c.result))
        self.assertEqual(self.c.result["stop_ack_ms"], 270)
        self.assertFalse(self.c.can_start(860))
        self.c.poll(910, True)
        self.assertEqual(self.lines[-1], "sv_status")
        self.c.receive(dict(STATUS, phase="done"), 930, True)
        self.assertFalse(self.c.busy)
        self.assertTrue(self.c.can_start(1200))


if __name__ == "__main__":
    unittest.main()
