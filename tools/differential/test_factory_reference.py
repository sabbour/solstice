"""Checks for the Factory reference protocol. No plug-in or presets required."""

import io
import json
import unittest
from types import SimpleNamespace
from unittest.mock import patch

import numpy as np

import factory_reference as factory


class FactoryReferenceTests(unittest.TestCase):
    def test_capture_reapplies_preset_without_changing_frozen_request(self):
        request = dict(preset="pad", frames=5000, notes=[[48, .1, .104]],
                       velocity=100, probeNote=60, out="frozen.f32")
        original = json.dumps(request)
        process = SimpleNamespace(stdin=io.StringIO(), stdout=['ok {"settled":true,"readyAttempts":3}'])
        samples = np.zeros((5000, 2), dtype="<f4")
        samples[4800, 1] = .25
        with patch.object(np, "fromfile", return_value=samples):
            audio, _ = factory.record(process, request, "new.f32")
        self.assertEqual(json.loads(process.stdin.getvalue()),
                         dict(request, out="new.f32", settle=True))
        self.assertEqual(json.dumps(request), original)
        self.assertEqual(factory.measure(audio, request["notes"], 48000),
                         dict(preNotePeak=0, noteGroupPeaks=[.25]))

    def test_rejects_a_probe_that_ignores_the_reset(self):
        process = SimpleNamespace(stdin=io.StringIO(), stdout=['ok {"readyAttempts":3}'])
        with self.assertRaisesRegex(RuntimeError, "preset reset"):
            factory.record(process, {}, "new.f32")

    def test_last_sample_before_note_is_measured_not_trimmed(self):
        audio = np.zeros((72000, 2), dtype="<f4")
        audio[4799, 1] = -.125
        audio[4800, 0] = .25
        audio[48000, 1] = -.5
        notes = [[48, .1, .9], [60, 1, 1.5], [64, 1, 1.5], [67, 1, 1.5]]
        self.assertEqual(factory.measure(audio, notes, 48000),
                         dict(preNotePeak=.125, noteGroupPeaks=[.25, .5]))


if __name__ == "__main__":
    unittest.main()
