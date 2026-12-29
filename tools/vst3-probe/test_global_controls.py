#!/usr/bin/env python3
"""Tests for the hosted Global control probe."""

import math
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import global_controls as probe  # noqa: E402


class GlobalControlProbeTests(unittest.TestCase):
    def test_variant_changes_only_the_requested_records(self):
        source = probe.INIT.read_bytes()
        variant = probe.make_variant(
            source, {"Voice Mode": "2.0", "Portamento Sync": "1.0"},
            connections=[("Strike 1:0", "Effect 1:118", "0.5")])
        text, original = variant.decode("utf-8"), source.decode("utf-8")
        self.assertIn('<PARAM id="Voice Mode" value="2.0"/>', text)
        self.assertIn('<PARAM id="Portamento Sync" value="1.0"/>', text)
        self.assertIn('<CONNECTION source="Strike 1:0" dest="Effect 1:118" weight="0.5">', text)
        self.assertNotEqual(re.search(r'uuid="(\w+)"', text).group(1), re.search(r'uuid="(\w+)"', original).group(1))
        restored = re.sub(r'uuid="\w+"', "", text).replace('"Voice Mode" value="2.0"', '"Voice Mode" value="0.0"')
        restored = restored.replace('"Portamento Sync" value="1.0"', '"Portamento Sync" value="0.0"')
        restored = re.sub(r'\s*<CONNECTION source="Strike 1:0" dest="Effect 1:118".*?</CONNECTION>', "", restored, flags=re.S)
        self.assertEqual(restored, re.sub(r'uuid="\w+"', "", original))

    def test_variant_rejects_a_missing_field(self):
        with self.assertRaises(ValueError):
            probe.make_variant(probe.INIT.read_bytes(), {"No Such Field": "1.0"})

    def test_cases_use_overlapping_notes_and_each_tempo(self):
        cases = probe.plan()
        glide = cases["glide-legato-0.5"]["notes"]
        self.assertLess(glide[1][0], glide[0][1])
        self.assertEqual({cases[f"sync-retrigger-0.5-{t}"]["tempo"] for t in ("0", "60", "120")}, {0.0, 60.0, 120.0})
        self.assertEqual(sorted(name for name in cases if name.startswith("fxmod-")),
                         ["fxmod-0.0", "fxmod-1.0", "fxmod-2.0", "fxmod-3.0"])
        command = probe.probe_arguments(Path("probe.exe"), Path("a"), Path("b"), Path("c"), cases["sync-legato-0.5-60"])
        self.assertEqual(command[command.index("--tempo") + 1], "60")
        self.assertEqual(command.count("--note"), 2)
        self.assertIn("24000:216000:72:3:100", command)
        self.assertNotIn("--tempo", probe.probe_arguments(Path("p"), Path("a"), Path("b"), Path("c"), cases["glide-legato-0.5"]))

    def test_glide_metrics_find_a_linear_glide(self):
        import numpy

        rate, start, seconds = probe.RATE, probe.GLIDE_START, 0.5
        frames = numpy.arange(start + 2 * rate)
        elapsed = numpy.clip((frames - start) / (seconds * rate), 0.0, 1.0)
        note = 60.0 + 12.0 * elapsed
        frequency = 440.0 * 2.0 ** ((note - 69.0) / 12.0)
        samples = numpy.sin(2.0 * math.pi * numpy.cumsum(frequency) / rate)
        metrics = probe.glide_metrics(probe.pitch_track(samples, start - 4800, len(samples)))
        self.assertAlmostEqual(metrics["halfSeconds"], seconds / 2.0, delta=0.03)
        self.assertAlmostEqual(metrics["settleSeconds"], seconds, delta=0.05)

    def test_unfinished_glide_has_no_settle_time(self):
        track = [(probe.GLIDE_START + 480 * index, 60.0 + 0.01 * index) for index in range(100)]
        self.assertIsNone(probe.glide_metrics(track)["settleSeconds"])

    def test_work_folder_stays_outside_the_repository(self):
        with self.assertRaises(SystemExit):
            probe.check_work(probe.ROOT / "probe-output")


if __name__ == "__main__":
    unittest.main()
