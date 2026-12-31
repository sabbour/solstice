#!/usr/bin/env python3
"""Tests for the hosted Global control probe."""

import math
import re
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import global_controls as probe  # noqa: E402

BLOCK_SIZE = 512


def state_for(case, uuid_text="abc", writes=None, routes=None):
    """Returns a loaded state tree in the form of preset_tree."""
    values = dict(case["writes"], **(writes or {}))
    children = [("PARAM", {"id": field, "value": value}, []) for field, value in values.items() if value is not None]
    records = [("CONNECTION", {"source": s, "dest": d, "weight": w}, [])
               for s, d, w in (case.get("connections", []) if routes is None else routes)]
    children.append(("MODMATRIX", {}, records))
    return {"uuid": uuid_text}, children


def sine(frequencies, frames):
    import numpy

    time = numpy.arange(frames) / probe.RATE
    return sum(numpy.sin(2.0 * math.pi * f * time) for f in frequencies) / len(frequencies)


class GlobalControlProbeTests(unittest.TestCase):
    def test_variant_changes_only_the_requested_records(self):
        source = probe.INIT.read_bytes()
        variant = probe.make_variant(
            source, {"Voice Mode": "2.0", "Portamento Sync": "1.0"}, connections=[probe.FX_ROUTE])
        text, original = variant.decode("utf-8"), source.decode("utf-8")
        self.assertIn('<CONNECTION source="Strike 1:0" dest="Effect 1:118" weight="0.5">', text)
        self.assertNotEqual(re.search(r'uuid="(\w+)"', text).group(1), re.search(r'uuid="(\w+)"', original).group(1))
        restored = re.sub(r'uuid="\w+"', "", text).replace('"Voice Mode" value="2.0"', '"Voice Mode" value="0.0"')
        restored = restored.replace('"Portamento Sync" value="1.0"', '"Portamento Sync" value="0.0"')
        restored = re.sub(r'\s*<CONNECTION source="Strike 1:0" dest="Effect 1:118".*?</CONNECTION>', "", restored, flags=re.S)
        self.assertEqual(restored, re.sub(r'uuid="\w+"', "", original))

    def test_variant_rejects_a_missing_field(self):
        with self.assertRaises(ValueError):
            probe.make_variant(probe.INIT.read_bytes(), {"No Such Field": "1.0"})

    def test_every_note_falls_inside_its_render(self):
        for name, case in probe.plan().items():
            with self.subTest(name):
                for on, off, *_ in case["notes"]:
                    # The plugin drops MIDI in the first block of a render with a tempo.
                    self.assertGreaterEqual(on, BLOCK_SIZE)
                    self.assertLess(on, off)
                    self.assertLess(off, case["frames"])

    def test_glide_notes_hold_through_the_longest_glide(self):
        cases = probe.plan()
        free = [float(case["writes"]["Portamento Duration"]) for case in cases.values()
                if case["measure"] == "glide" and "Portamento Sync" not in case["writes"]]
        longest = int(10.0 * max(free) ** 3 * probe.RATE)
        delay = int(0.02 * probe.RATE)
        for name, case in cases.items():
            if case["measure"] != "glide":
                continue
            with self.subTest(name):
                (first_on, first_off, *_), (second_on, second_off, *_) = case["notes"]
                self.assertLess(first_on, second_on)
                self.assertEqual(second_on, probe.GLIDE_START)
                # Note 60 goes up only after the longest glide settles and the last pitch window ends.
                self.assertGreater(probe.GLIDE_MEASURE_END, second_on + delay + longest + probe.PITCH_WINDOW)
                self.assertLessEqual(probe.GLIDE_MEASURE_END + probe.PITCH_WINDOW, first_off)
                self.assertGreater(second_off, first_off)
                self.assertLess(second_off, case["frames"])

    def test_longest_glide_settles_inside_the_measurement(self):
        import numpy

        seconds, delay = 10.0 * 0.7 ** 3, 0.02
        frames = numpy.arange(probe.GLIDE_FRAMES)
        begin = probe.GLIDE_START + delay * probe.RATE
        note = 60.0 + 12.0 * numpy.clip((frames - begin) / (seconds * probe.RATE), 0.0, 1.0)
        phase = numpy.cumsum(440.0 * 2.0 ** ((note - 69.0) / 12.0)) / probe.RATE
        saw = 2.0 * (phase % 1.0) - 1.0
        track = probe.pitch_track(saw, probe.GLIDE_START - 4800, probe.GLIDE_MEASURE_END)
        metrics = probe.glide_metrics(track)
        self.assertEqual(probe.glide_errors(track, metrics), [])
        self.assertAlmostEqual(metrics["settleSeconds"], seconds + delay, delta=0.05)
        self.assertAlmostEqual(metrics["halfSeconds"], seconds / 2.0 + delay, delta=0.05)

    def test_cases_use_overlapping_notes_and_each_tempo(self):
        cases = probe.plan()
        glide = cases["glide-legato-0.5"]["notes"]
        self.assertLess(glide[1][0], glide[0][1])
        self.assertLess(probe.VOICE_WINDOW[1], glide[0][1] + 1)
        self.assertEqual({cases[f"sync-retrigger-0.5-{t}"]["tempo"] for t in ("0", "60", "120")}, {0.0, 60.0, 120.0})
        self.assertEqual([cases[f"voices-{m}"]["measure"] for m in ("poly", "retrigger", "legato")], ["poly", "mono", "mono"])
        command = probe.probe_arguments(Path("probe.exe"), Path("a"), Path("b"), Path("c"), cases["sync-legato-0.5-60"])
        self.assertEqual(command[command.index("--tempo") + 1], "60")
        self.assertEqual(command.count("--note"), 2)
        self.assertIn(f"{probe.GLIDE_START}:{probe.GLIDE_END}:72:3:100", command)
        self.assertNotIn("--tempo", probe.probe_arguments(Path("p"), Path("a"), Path("b"), Path("c"), cases["glide-legato-0.5"]))

    def test_readback_accepts_kept_values_and_route(self):
        case = probe.plan()["fxmod-2.0"]
        root, children = state_for(case, writes={"Effect 1 Type": 16.0})
        self.assertEqual(probe.readback_errors(case, root, children, "abc"), [])

    def test_readback_rejects_a_clamped_or_missing_value(self):
        case = probe.plan()["glide-legato-0.7"]
        root, children = state_for(case, writes={"Portamento Duration": "0.5"})
        self.assertEqual(probe.readback_errors(case, root, children, "abc"),
                         ["Portamento Duration reads 0.5, expected 0.7."])
        root, children = state_for(case, writes={"Voice Mode": None})
        self.assertEqual(probe.readback_errors(case, root, children, "abc"), ["Voice Mode is missing."])
        root, children = state_for(case, uuid_text="other")
        self.assertEqual(probe.readback_errors(case, root, children, "abc"), ["The state does not hold the loaded preset."])

    def test_readback_rejects_a_missing_or_changed_route(self):
        case = probe.plan()["fxmod-1.0"]
        root, children = state_for(case, routes=[])
        self.assertEqual(probe.readback_errors(case, root, children, "abc"), ["Route Strike 1:0 to Effect 1:118 is missing."])
        root, children = state_for(case, routes=[("Strike 1:0", "Effect 1:118", "0.25")])
        self.assertEqual(probe.readback_errors(case, root, children, "abc"),
                         ["Route Strike 1:0 to Effect 1:118 has weight 0.25, expected 0.5."])

    def test_voice_check_tells_one_voice_from_two(self):
        frames = probe.VOICE_WINDOW[1] + 1000
        mono, poly = sine([523.25], frames), sine([261.63, 523.25], frames)
        self.assertTrue(probe.voice_check(mono, "mono")["pass"])
        self.assertFalse(probe.voice_check(poly, "mono")["pass"])
        self.assertTrue(probe.voice_check(poly, "poly")["pass"])
        self.assertFalse(probe.voice_check(mono, "poly")["pass"])

    def test_glide_metrics_find_a_linear_glide(self):
        import numpy

        rate, start, seconds = probe.RATE, probe.GLIDE_START, 0.5
        frames = numpy.arange(start + 2 * rate)
        note = 60.0 + 12.0 * numpy.clip((frames - start) / (seconds * rate), 0.0, 1.0)
        samples = numpy.sin(2.0 * math.pi * numpy.cumsum(440.0 * 2.0 ** ((note - 69.0) / 12.0)) / rate)
        metrics = probe.glide_metrics(probe.pitch_track(samples, start - 4800, len(samples)))
        self.assertAlmostEqual(metrics["halfSeconds"], seconds / 2.0, delta=0.03)
        self.assertAlmostEqual(metrics["settleSeconds"], seconds, delta=0.05)

    def test_pitch_track_reads_a_saw_at_its_fundamental(self):
        import numpy

        time = numpy.arange(probe.RATE) / probe.RATE
        for note in (60, 72):
            frequency = 440.0 * 2.0 ** ((note - 69) / 12.0)
            saw = 2.0 * (time * frequency % 1.0) - 1.0
            track = probe.pitch_track(saw, 0, len(saw))
            self.assertTrue(track)
            self.assertTrue(all(abs(value - note) < 0.05 for _, value in track), (note, track[:3]))

    def test_ramp_separates_offset_from_duration_and_detects_ignored_tempo(self):
        cases = probe.plan()
        track = [(probe.GLIDE_START + 960 + 480 * step, 60 + 12 * step / 100 * 3)
                 for step in range(34)]
        for name, passes in (("sync-legato-0.5-120", True), ("sync-legato-0.5-60", False),
                             ("glide-legato-0.5", False)):
            with self.subTest(name):
                record = {"errors": []}
                probe.check_ramp(cases[name], track, record)
                self.assertAlmostEqual(record["rampSeconds"], 1 / 3)
                self.assertAlmostEqual(record["rampOffsetSeconds"], 0.020)
                self.assertEqual(not record["errors"], passes)

    def test_ramp_rejects_a_step_unless_duration_is_zero(self):
        cases = probe.plan()
        track = [(probe.GLIDE_START + 480 * step, 72) for step in range(5)]
        for duration, settle, passes in (("0.25", 0.011, False), ("0.0", 0.011, True), ("0.0", 0.050, False)):
            with self.subTest(duration=duration, settle=settle):
                record = {"errors": [], "settleSeconds": settle}
                probe.check_ramp(cases[f"sync-retrigger-{duration}-120"], track, record)
                self.assertEqual(not record["errors"], passes)

    def test_clock_sequence_removes_the_playhead_without_restarting_the_plugin(self):
        cases = probe.clock_sequence()
        with tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parent) as owned:
            records = dict(probe.run_cases(Path("probe.exe"), Path(owned), cases, probe.INIT.read_bytes(), run=False))
        command = records["clock-0"]["command"]
        self.assertTrue(all(record["command"] == command for record in records.values()))
        self.assertEqual(command.count("--load-preset"), 6)
        self.assertEqual([command[i + 1] for i, flag in enumerate(command) if flag == "--tempo"],
                         ["93.5", "145.25", "93.5"])
        fallback = [(probe.GLIDE_START + 480 * step, 60 + 0.36 * step) for step in range(34)]
        for index in (0, 2, 4):
            record = {"errors": []}
            probe.check_ramp(cases[f"clock-{index}"], fallback, record)
            self.assertEqual(not record["errors"], index == 0)

    def test_running_clock_changes_validity_in_one_render(self):
        case = probe.running_clock_sequence()["running-clock"]
        command = probe.probe_arguments("probe", "preset", "state", "render", case)
        self.assertEqual(command.count("--load-preset"), 1)
        self.assertEqual(command.count("--render"), 1)
        self.assertNotIn("--tempo", command)
        changes = [command[i + 1:i + 4] for i, arg in enumerate(command) if arg == "--transport"]
        self.assertEqual([(mode, tempo) for _, mode, tempo in changes],
                         [("stopped", "none"), ("stopped", "93.5"), ("running", "93.5"),
                          ("running", "145.25"), ("running", "none"), ("running", "93.5")])
        offsets = [int(frame) for frame, _, _ in changes] + [case["frames"]]
        self.assertEqual(offsets[0], 0)
        for start, end in zip(offsets, offsets[1:]):
            self.assertEqual(start % BLOCK_SIZE, 0)
            self.assertGreaterEqual(end - start, probe.GLIDE_FRAMES)
            notes = [(on - start, off - start, *note) for on, off, *note in case["notes"] if start <= on < end]
            self.assertEqual(notes, probe.GLIDE_NOTES)

    def test_running_clock_rejects_a_reset_to_120_after_losing_tempo(self):
        case = probe.running_clock_sequence()["running-clock"]
        samples = range(case["frames"])

        def track(block, *_):
            # Simulate a player that uses 120 BPM whenever the host drops the tempo.
            tempo = next(bpm for offset, _, bpm in case["transport"] if offset == block.start) or 120
            return [(probe.GLIDE_START + 480 * i, 60 + min(12, max(0, i * tempo * 0.003)))
                    for i in range(-5, 60)]

        record = {"errors": []}
        with patch.object(probe, "pitch_track", track):
            probe.measure_transport(samples, case, record)
        self.assertEqual([i for i, step in enumerate(record["steps"]) if step["errors"]], [4])
        self.assertEqual(len(record["errors"]), 1)
        self.assertAlmostEqual(record["steps"][4]["expectedRampSeconds"], 40 / 145.25)

    def test_unfinished_glide_has_no_settle_time(self):
        track = [(probe.GLIDE_START + 480 * index, 60.0 + 0.01 * index) for index in range(100)]
        self.assertIsNone(probe.glide_metrics(track)["settleSeconds"])

    def test_work_folder_must_be_outside_the_repository(self):
        with self.assertRaises(SystemExit):
            probe.check_work(probe.ROOT / "probe-output")

    def test_work_folder_must_be_new_or_empty(self):
        # The owned folder stands for a folder outside the repository, so the test passes a different root.
        with tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parent) as owned:
            owned = Path(owned)
            other_root = owned / "other-root"
            self.assertEqual(probe.check_work(owned / "new", other_root), (owned / "new").resolve())
            self.assertEqual(probe.check_work(owned, other_root), owned.resolve())
            (owned / "summary.json").write_text("{}", encoding="utf-8")
            with self.assertRaises(SystemExit):
                probe.check_work(owned, other_root)
            self.assertEqual((owned / "summary.json").read_text(encoding="utf-8"), "{}")

    def test_silent_or_unfinished_glide_fails(self):
        import numpy

        silent = numpy.zeros(probe.GLIDE_END)
        track = probe.pitch_track(silent, probe.GLIDE_START - 4800, probe.GLIDE_END)
        self.assertEqual(probe.glide_errors(track, probe.glide_metrics(track)),
                         ["The glide render has no pitch. It is silent or not periodic."])
        stuck = [(probe.GLIDE_START + 480 * index, 60.0) for index in range(-10, 100)]
        self.assertEqual(probe.glide_errors(stuck, probe.glide_metrics(stuck)), [
            "The glide does not reach the halfway pitch.",
            "The glide does not settle on the target note in the render."])
        wrong_start = [(probe.GLIDE_START - 2400, 64.0), (probe.GLIDE_START - 480, 60.0), (probe.GLIDE_START, 72.0)]
        self.assertEqual(probe.glide_errors(wrong_start, probe.glide_metrics(wrong_start)),
                         ["The glide starts at note 64.00, expected 60."])
        good = [(probe.GLIDE_START - 2400, 60.0), (probe.GLIDE_START - 480, 66.0), (probe.GLIDE_START, 72.0)]
        self.assertEqual(probe.glide_errors(good, probe.glide_metrics(good)), [])

    def test_silent_or_non_finite_level_fails(self):
        self.assertEqual(probe.level_errors(0.0), ["The FX MOD render is silent."])
        self.assertEqual(probe.level_errors(float("nan")), ["The FX MOD level is not finite."])
        self.assertEqual(probe.level_errors(float("inf")), ["The FX MOD level is not finite."])
        self.assertEqual(probe.level_errors(0.05), [])

    def test_glides_need_the_voice_preflight(self):
        chosen = list(probe.selected_cases(probe.plan(), "^sync-legato-0.5-60$"))
        self.assertEqual(chosen, ["voices-poly", "voices-retrigger", "voices-legato", "sync-legato-0.5-60"])
        self.assertEqual(list(probe.selected_cases(probe.plan(), "^fxmod-1")), ["fxmod-1.0"])
        passed = {f"voices-{m}": {"measure": m2, "errors": []}
                  for m, m2 in (("poly", "poly"), ("retrigger", "mono"), ("legato", "mono"))}
        self.assertEqual(probe.preflight_errors(passed), [])
        failed = dict(passed, **{"voices-legato": {"measure": "mono", "errors": ["two voices"]}})
        self.assertEqual(len(probe.preflight_errors(failed)), 1)
        self.assertEqual(len(probe.preflight_errors({})), 1)


if __name__ == "__main__":
    unittest.main()
