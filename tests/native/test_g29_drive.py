"""Tests sans écran ni port série. python -B tests/native/test_g29_drive.py"""
from pathlib import Path
import json
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from g29_drive import Drive, EFFECTS, PROFILE, PROFILE_51, TrialLog, sanitized_summary

TOKEN = "ab" * 16


class DriveTests(unittest.TestCase):
    def setUp(self):
        self.lines = []
        self.s = Drive(self.lines.append)
        self.s.receive(dict(profile=PROFILE, fault="none", healthy=1, checked=0), 0)

    def prepare(self):
        self.assertTrue(self.s.prepare("check", 0, True, False))
        self.s.receive(dict(drive="prepared", token=TOKEN), 10)
        self.assertNotIn(TOKEN, self.s.label(10))

    def start(self):
        self.prepare()
        self.s.poll(20, True, False)
        self.s.poll(30, True, True)
        self.assertEqual(self.lines, ["drive prepare check", "drive confirm " + TOKEN, "drive hold " + TOKEN + " 1"])

    def acknowledge(self, now):
        while self.s.pending:
            seq = self.s.pending[0][0]
            self.s.receive(dict(drive="active" if seq == 1 else "held", seq=seq), now)

    def hold_for_check(self):
        self.start()
        for t in range(30, 1540, 10):
            self.s.poll(t, True, True)
            self.acknowledge(t)
        self.assertEqual(self.s.seq, 31)

    def test_release_then_press(self):
        self.assertFalse(self.s.prepare("check", 0, False, False))
        self.assertFalse(self.s.prepare("check", 0, True, True))
        self.prepare()
        for t in (11, 50, 100):
            self.s.poll(t, True, True)
        self.assertEqual(self.lines, ["drive prepare check"])
        self.s.poll(110, True, False)
        self.s.poll(120, True, True)
        for t in range(130, 1630, 10):
            self.s.poll(t, True, True)
            self.acknowledge(t)
        holds = [line for line in self.lines if "hold" in line]
        self.assertEqual(holds, [f"drive hold {TOKEN} {i}" for i in range(1, 32)])
        self.s.poll(1630, True, False)
        self.assertEqual(self.lines[-1], holds[-1])
        self.s.poll(1632, True, False, key_up=True)
        self.assertEqual(self.lines[-1], "drive checked " + TOKEN)
        self.assertFalse(self.s.token)
        self.assertFalse(self.s.checked)
        self.s.receive(dict(drive="checked"), 1650)
        self.assertTrue(self.s.checked)

    def test_no_rearm(self):
        self.start()
        self.s.poll(55, False, True)
        size = len(self.lines)
        for down in (True, False, True):
            self.s.poll(75, True, down)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertEqual(len(self.lines), size)
        self.assertFalse(self.s.mode)

    def test_poll_stalled(self):
        self.start()
        self.s.poll(110, True, True)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.s.mode)

    def test_total_limit(self):
        self.start()
        for t in range(40, 5100, 10):
            self.s.poll(t, True, True)
            self.acknowledge(t)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertEqual(self.lines.count("STOP"), 1)
        self.assertGreater(len(self.lines), 90)
        self.assertFalse(self.s.mode)

    def test_prepare_expiry(self):
        self.prepare()
        self.s.poll(20, True, False)
        self.s.poll(10000, True, True)
        self.assertEqual(self.lines, ["drive prepare check", "STOP"])

    def test_bad_token(self):
        for value in (None, 42, "a", "0"*32, "z"*32, "A"*32, TOKEN+" ", TOKEN+"\n"):
            self.assertTrue(self.s.prepare("check", 0, True, False))
            self.s.receive(dict(drive="prepared", token=value), 5)
            self.assertEqual(self.lines[-1], "STOP")
            self.assertFalse(self.s.token)
        self.assertNotIn(TOKEN, self.s.info)

    def test_duplicate_and_late(self):
        self.prepare()
        self.s.receive(dict(drive="prepared", token=TOKEN), 15)
        self.s.receive(dict(drive="prepared", token=TOKEN), 20)
        self.assertFalse(self.s.mode)
        self.assertFalse(self.s.token)
        self.assertEqual(self.lines, ["drive prepare check", "STOP", "STOP"])

    def test_profile_reset(self):
        self.start()
        self.s.receive(dict(profile="G29_FFB_SUPERVISED_V4_6"), 40)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.s.prepare("check", 50, True, False))

    def test_driver_fault(self):
        self.start()
        self.s.receive(dict(drive="refused"), 40)
        self.assertFalse(self.s.seq)
        self.assertEqual(self.lines[-1], "STOP")

    def test_guide_required(self):
        for mode in ("positive", "negative", "spring", "offset"):
            self.assertFalse(self.s.prepare(mode, 100, True, False))
            self.s.receive(dict(profile=PROFILE, fault="none", healthy=1, checked=1), 105)
            self.assertFalse(self.s.prepare(mode, 110, True, False))
            self.s.guide = "waiting"
            for phase in ("turn_left", "turn_right", "center", "ready"):
                self.s.receive(dict(phase=phase, delta_raw=32, remaining_ms=29990), 120)
            self.assertFalse(self.s.prepare(mode, 30110, True, False))
            self.assertTrue(self.s.prepare(mode, 130, True, False))
            self.s.receive(dict(drive="prepared", token=TOKEN), 140)
            self.s.poll(150, True, False)
            self.s.poll(160, True, True)
            self.assertEqual(self.lines[-1], "drive hold " + TOKEN + " 1")
            self.s.receive(dict(trial_id=1, min_delta_raw=-3, max_delta_raw=5, stop_ack=1), 200)
            self.assertEqual(self.s.result["min_delta_raw"], -3)
            self.assertFalse(self.s.mode)
            self.assertFalse(self.s.prepare(mode, 215, True, False))

    def test_wire_levels(self):
        for mode in ("check", "positive", "negative", "spring", "offset"):
            for level in range(1, 7):
                self.s.checked = True
                self.s.ready_until = 100
                self.assertTrue(self.s.prepare(mode, 5, True, False, level))
                suffix = "" if level == 6 or mode == "check" else f" {level}"
                self.assertEqual(self.lines[-1], f"drive prepare {mode}{suffix}")
                self.assertEqual(self.s.level, 0 if mode == "check" else level)
                self.assertFalse(self.s.prepare(mode, 10, True, False, 1))
                self.s.stop("STOP")

    def test_reject_invalid_level(self):
        self.s.checked = True
        self.s.ready_until = 100
        for level in (0, 7, -1, 1.0, False, True, None, "1", "3 4"):
            self.assertFalse(self.s.prepare("offset", 5, True, False, level))
        self.assertEqual(self.lines, [])

    def test_stop_requested_not_acknowledged(self):
        self.start()
        self.s.poll(40, True, False)
        self.s.receive(dict(drive="stopped"), 42)
        self.assertTrue(self.s.stop_pending)
        self.assertIn("non confirmé", self.s.label(50))
        self.s.receive(dict(trial_id=1, min_delta_raw=-3, max_delta_raw=5, stop_ack=1), 200)
        self.assertFalse(self.s.stop_pending)
        self.assertIn("acquitté", self.s.label(210))

    def test_stop_failure_no_renewal(self):
        self.start()

        def throwing(line):
            raise OSError("closed")

        self.s.write = throwing
        with self.assertRaises(OSError):
            self.s.stop("STOP")
        self.assertFalse(self.s.mode)
        self.assertFalse(self.s.token)
        self.s.poll(90, True, True)

    def test_expired_on_station(self):
        self.start()
        self.s.receive(dict(drive="expired"), 56)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.s.mode)

    def test_combined_stop_and_summary(self):
        self.start()
        self.s.receive(dict(drive="stopped", trial_id=5, min_delta_raw=-3, max_delta_raw=5,
                            stop_ack=0, stop_ack_ms=0, updates=32, peak=6, reason="timeout"), 95)
        self.assertTrue(self.s.stop_pending)
        self.assertIn("24 V", self.s.label(100))
        self.assertEqual(self.s.result["reason"], "timeout")
        self.assertFalse(self.s.mode)

    def test_abort_never_qualifies(self):
        for abort in ("focus", "manual", "state_only", "down_again", "stall"):
            with self.subTest(abort=abort):
                self.setUp()
                self.hold_for_check()
                if abort == "focus":
                    self.s.poll(1540, False, False, key_up=True)
                elif abort == "manual":
                    self.s.stop("Échap")
                elif abort == "state_only":
                    self.s.poll(1540, True, False)
                    self.s.poll(1580, True, False)
                elif abort == "down_again":
                    self.s.poll(1540, True, True, key_up=True)
                else:
                    self.s.poll(1610, True, False, key_up=True)
                self.assertEqual(self.lines[-1], "STOP")
                self.assertFalse(any(line.startswith("drive checked ") for line in self.lines))
                self.s.receive(dict(drive="checked"), 1620)
                self.assertFalse(self.s.checked)

    def test_check_duration_from_last_hold(self):
        self.start()
        for t in range(40, 1030, 10):
            self.s.poll(t, True, True)
            self.acknowledge(t)
        self.s.poll(1030, True, False, key_up=True)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.s.checked)

    def test_release_of_motor_always_stops(self):
        self.s.checked = True
        self.s.ready_until = 30000
        self.assertTrue(self.s.prepare("offset", 0, True, False, 4))
        self.s.receive(dict(drive="prepared", token=TOKEN), 10)
        self.s.poll(20, True, False)
        for t in range(30, 1540, 10):
            self.s.poll(t, True, True)
            self.acknowledge(t)
        self.s.poll(1540, True, False, key_up=True)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.s.mode)

    def test_reply_missing(self):
        self.start()
        for t in range(40, 210, 10):
            self.s.poll(t, True, True)
        self.assertTrue(self.s.mode)
        self.s.poll(210, True, True)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.s.mode)

    def test_delayed_reply_does_not_mask_oldest_gap(self):
        self.start()
        for t in range(40, 260, 10):
            self.s.poll(t, True, True)
            if t == 190:
                self.s.receive(dict(drive="active", seq=1), 190)
        self.assertTrue(self.s.mode)
        self.s.receive(dict(drive="held", seq=2), 260)
        self.assertEqual(self.lines[-1], "STOP")

    def test_invalid_reply(self):
        for event, seq in (("active", 2), ("held", 1), ("active", True), ("active", 1.0),
                           ("active", None), ("active", "1"), ("active", 0)):
            with self.subTest(event=event, seq=seq):
                self.setUp()
                self.start()
                self.s.receive(dict(drive=event, seq=seq), 39)
                self.assertEqual(self.lines[-1], "STOP")
                self.assertFalse(self.s.mode)

    def test_duplicate_reply(self):
        self.start()
        self.s.receive(dict(drive="active", seq=1), 39)
        self.s.poll(80, True, True)
        self.s.receive(dict(drive="active", seq=1), 90)
        self.assertEqual(self.lines[-1], "STOP")

    def test_in_flight_response_after_stop(self):
        for event, seq in (("active", 1), ("held", 2)):
            with self.subTest(event=event):
                self.setUp()
                self.s.checked = True
                self.s.ready_until = 30000
                self.assertTrue(self.s.prepare("spring", 0, True, False))
                self.s.receive(dict(drive="prepared", token=TOKEN), 10)
                self.s.poll(20, True, False)
                self.s.poll(30, True, True)
                if seq == 2:
                    self.s.receive(dict(drive="active", seq=1), 50)
                    self.s.poll(80, True, True)
                self.s.poll(85, True, False, key_up=True)
                self.s.receive(dict(drive=event, seq=seq), 90)
                self.assertTrue(self.s.stop_pending)
                self.assertFalse(self.s.mode)
                self.assertEqual(self.lines.count("STOP"), 1)

    def test_check_awaits_all_replies(self):
        self.hold_for_check()
        self.s.poll(1580, True, True)
        self.s.poll(1582, True, False, key_up=True)
        self.assertEqual(self.lines[-1], "drive checked " + TOKEN)
        self.s.poll(1590, True, False)
        self.assertEqual(self.lines[-1], "drive checked " + TOKEN)
        self.s.receive(dict(drive="held", seq=32), 1600)
        self.s.receive(dict(drive="checked"), 1620)
        self.assertTrue(self.s.checked)
        self.assertFalse(self.s.mode)

    def test_missing_check_confirmation(self):
        self.hold_for_check()
        self.s.poll(1540, True, False, key_up=True)
        self.s.poll(1720, True, False)
        self.assertEqual(self.lines[-1], "STOP")
        self.assertFalse(self.s.checked)

    def test_prepare_refused_and_direction_prompt(self):
        self.assertIn("Activer direction", self.s.label(0))
        self.s.guide = "waiting"
        self.s.ready_until = 9999
        self.s.receive(dict(prepare=False, reason="wheel_off_center"), 2)
        self.assertIn("wheel_off_center", self.s.label(2))
        self.assertFalse(self.s.guide)
        self.assertFalse(self.s.ready_until)


class Drive51Tests(unittest.TestCase):
    def setUp(self):
        self.lines = []
        self.s = Drive(self.lines.append)
        self.status = dict(profile=PROFILE_51, fault="none", healthy=1, checked=1,
                           limits=[75, 75, 75, 75], phase="idle", stop_ok=1)
        self.s.receive(self.status, 0)
        self.s.ready_until = 30000

    def start(self):
        self.assertTrue(self.s.prepare("positive", 10, True, False, 75))
        self.s.receive(dict(drive="prepared", token=TOKEN), 20)
        self.s.poll(30, True, False)
        self.s.poll(40, True, True)
        self.s.receive(dict(drive="active", seq=1), 50)

    def test_wire_default_check_and_all_levels(self):
        self.assertTrue(self.s.prepare("positive", 1, True, False))
        self.assertEqual(self.lines[-1], "drive prepare positive 5%")
        self.s.stop("STOP")
        self.assertTrue(self.s.prepare("check", 2, True, False, 75))
        self.assertEqual(self.lines[-1], "drive prepare check")
        self.s.stop("STOP")
        self.s.receive(dict(self.status, limits=[300]*4), 4)
        for mode in EFFECTS:
            for step, text in enumerate(("2.5", "5", "7.5", "10", "12.5", "15", "17.5", "20", "22.5", "25", "27.5", "30"), 1):
                self.s.ready_until = 200
                self.assertTrue(self.s.prepare(mode, 5, True, False, step*25))
                self.assertEqual(self.lines[-1], f"drive prepare {mode} {text}%")
                self.assertFalse(self.s.prepare(mode, 6, True, False, 100))
                self.s.stop("STOP")

    def test_limits_are_independent(self):
        self.s.receive(dict(self.status, limits=[75, 100, 125, 150]), 1)
        for mode, maximum in zip(("spring", "offset", "positive", "negative"), (75, 100, 125, 150)):
            self.assertTrue(self.s.level_allowed(mode, maximum))
            self.assertFalse(self.s.level_allowed(mode, maximum + 25))
            self.assertFalse(self.s.prepare(mode, 2, True, False, maximum + 25))
        self.assertEqual(self.lines, [])

    def test_levels_deny_unknown_or_out_of_range(self):
        for level in (1, 6, 74, 76, False, 75.0, "7.5%", None, 325, -25):
            self.assertFalse(self.s.prepare("positive", 1, True, False, level))
        for bad in (None, {}, [200], [75]*5, [25,75,75,76], [200,200,200,325],
                    [75,75,False,75], [75,75,"200",75], [75,75,50.0,75]):
            self.s.receive(dict(self.status, limits=bad), 3)
            self.assertFalse(self.s.prepare("positive", 4, True, False, 25))
        self.assertEqual(self.lines, [])

    def test_legacy_and_v51_are_not_interchangeable(self):
        self.assertFalse(self.s.prepare("spring", 1, True, False, 6))
        self.s.receive(dict(self.status, profile=PROFILE), 2)
        self.assertFalse(self.s.prepare("spring", 3, True, False, 50))
        self.assertTrue(self.s.prepare("spring", 4, True, False, 6))
        self.assertEqual(self.lines[-1], "drive prepare spring")

    def test_release_is_distinct_from_stop(self):
        for polled_first in (True, False):
            self.setUp()
            self.start()
            self.assertIn("7,5 %", self.s.label(50))
            if polled_first:
                self.s.poll(60, True, False)
                self.assertEqual(self.lines[-1], "drive hold " + TOKEN + " 1")
            self.s.poll(99, True, False, key_up=True)
            self.assertEqual(self.lines[-1], "drive release " + TOKEN)
            self.assertTrue(self.s.stop_pending)
            self.assertFalse(self.s.token)
            self.s.receive({"drive": "stopped"}, 62)
            self.assertFalse(self.s.mode)
            self.assertTrue(self.s.stop_pending)

    def test_unconfirmed_key_up_never_renews_or_advances(self):
        for event, down, focus in ((False, False, True), (True, False, True),
                                   (False, True, True), (True, False, False)):
            self.setUp()
            self.start()
            count = len(self.lines)
            self.s.poll(60, True, False)
            self.s.poll(99, True, False)
            self.assertEqual(len(self.lines), count)
            self.s.poll(100 if not down and focus else 99, focus, down, key_up=event)
            self.assertEqual(self.lines[count:], ["STOP"])

    def test_abort_echo_preserves_ack_after_trial_only(self):
        for profile in (PROFILE_51, PROFILE):
            self.setUp()
            self.s.receive(dict(self.status, profile=profile), 1)
            trial = dict(trial_id=1, min_delta_raw=-3, max_delta_raw=5, stop_ack=1,
                         method="positive", reason="travel_limit")
            if profile == PROFILE_51:
                trial.update(phase="abort", limits=[75]*4)
            self.s.receive(trial, 2)
            echo = dict(phase="abort", delta_raw=5, remaining_ms=0, reason="travel_limit")
            self.s.receive(echo, 3)
            self.assertFalse(self.lines)
            self.assertFalse(self.s.stop_pending)
            self.assertIn("STOP USB acquitté", self.s.label(3))
            self.s.receive(echo, 4)
            self.assertEqual(self.lines, ["STOP"])
            self.s.receive(trial, 5)
            self.s.guide = "waiting"
            self.s.receive(echo, 6)
            self.assertEqual(self.lines, ["STOP", "STOP"])

    def test_interrupt_never_releases_for_progression(self):
        for reason in ("focus", "manual", "lag", "timeout", "ambiguous", "error"):
            self.setUp()
            self.start()
            if reason == "focus":
                self.s.poll(60, False, False, key_up=True)
            elif reason == "manual":
                self.s.stop("Échap")
            elif reason == "lag":
                self.s.poll(120, True, False)
            elif reason == "timeout":
                self.s.last = self.s.progress = 4930
                self.s.poll(4940, True, False, key_up=True)
            elif reason == "ambiguous":
                self.s.poll(60, True, True, key_up=True)
            else:
                self.s.receive({"error": "protocol"}, 60)
            self.assertEqual(self.lines[-1], "STOP")
            self.assertFalse(any(x.startswith("drive release") for x in self.lines))

    def test_completed_trial_upgrades_only_explicit_limit(self):
        self.start()
        self.s.poll(60, True, False, key_up=True)
        self.s.receive(dict(trial_id=1, method="positive", limits=[75, 75, 100, 75],
                            stop_ack=1, min_delta_raw=-1, max_delta_raw=0, peak=9, peak_permille=70,
                            requested_permille=75, origin_raw=32672, samples=250, max_gap_ms=10), 80)
        self.assertEqual(self.s.result["method"], "positive")
        self.assertEqual(self.s.result["requested_permille"], 75)
        self.assertEqual(self.s.result["peak_permille"], 70)
        self.assertFalse(self.s.level_allowed("negative", 100))
        self.assertTrue(self.s.level_allowed("positive", 100))
        self.assertFalse(self.s.prepare("positive", 100, True, False, 100))
        self.assertEqual(self.lines[-1], "drive release " + TOKEN)
        self.s.receive(dict(trial_id=2, stop_ack=1, min_delta_raw=-1, max_delta_raw=0), 120)
        self.assertFalse(self.s.level_allowed("positive", 75))

    def test_status_recovers_only_a_finished_trial(self):
        for profile in (PROFILE, PROFILE_51):
            self.setUp()
            status = dict(self.status, profile=profile, trial_id=7, phase="playing", method="offset",
                          peak=12, updates=71, min_delta_raw=-15, max_delta_raw=4, reason="none")
            self.s.receive(status, 1)
            self.assertIsNone(self.s.result)
            self.s.receive(dict(status, phase="done", stop_ack=1), 2)
            self.assertEqual(self.s.result["trial_id"], 7)
            self.assertEqual(self.s.result["profile"], profile)
            self.assertIn("received_utc", self.s.result)
            self.s.receive(dict(status, phase="abort", method="none", reason="step_timeout"), 3)
            self.assertEqual(self.s.result["phase"], "done")

    def test_only_safe_fields_reach_file_or_clipboard(self):
        summary = dict(trial_id=7, min_delta_raw=-8, max_delta_raw=0, stop_ack=1, method="offset",
                       phase="done", limits=[75]*4, raw="drive confirm " + TOKEN, updates=TOKEN,
                       reason=TOKEN, peak=False, locked=True, checked=1, errors=0, epoch=3,
                       output_enabled=False, samples=22, state=0, peak_permille=45)
        self.s.receive(summary, 10)
        clean = self.s.result
        self.assertNotIn(TOKEN, json.dumps(clean))
        self.assertNotIn("peak", clean)
        self.assertNotIn("reason", clean)
        self.assertIn("limits", clean)
        self.assertEqual(clean["peak_permille"], 45)
        self.assertFalse(clean["output_enabled"])
        self.assertEqual(sanitized_summary(summary, TOKEN), {})
        self.assertNotIn(TOKEN, json.dumps(sanitized_summary(dict(summary, token=TOKEN), PROFILE_51)))
        with tempfile.TemporaryDirectory() as tmp:
            history = TrialLog(Path(tmp) / "new")
            self.assertFalse(history.path.exists())
            history.append(clean)
            history.append(clean)
            history.append(dict(clean, trial_id=8, token=TOKEN, received_utc=TOKEN))
            records = history.path.read_text(encoding="utf-8").splitlines()
            self.assertEqual([json.loads(r)["trial_id"] for r in records], [7, 8])
            self.assertIn("logged_utc", json.loads(records[1]))
            self.assertNotIn(TOKEN, "".join(records))


class DynamicPanel(unittest.TestCase):
    def test_dynamic_packet(self):
        for mode, wire in (("spring", "dynamic"), ("offset", "return")):
            lines = []
            d = Drive(lines.append)
            d.receive(dict(profile="G29_FFB_DRIVE_V5_2", limits=[300,300,75,75],
                           checked=1, healthy=1, stop_ok=1, fault="none"), 0)
            d.ready_until = 30000
            d.tune = (6,3,0)
            self.assertFalse(d.prepare("positive", 1, True, False, 300))
            self.assertFalse(d.prepare(mode, 2, True, False, 325))
            self.assertTrue(d.prepare(mode, 3, True, False, 300))
            self.assertEqual(lines, ["drive prepare " + wire + " 630 30%"])


if __name__ == "__main__":
    unittest.main()
