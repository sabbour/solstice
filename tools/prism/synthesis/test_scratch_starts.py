import unittest

import numpy as np

import scratch_starts as starts


class ScratchStartsTests(unittest.TestCase):
    def test_balanced_fit_recovers_minority_and_rejects_missing_family(self):
        waves = starts.data.WAVES
        examples = list(zip(np.eye(len(waves)), waves))
        weights, counts = starts.fit(examples + examples[:1] * 20)
        self.assertEqual(counts["sine"], 21)
        np.testing.assert_array_equal(weights.argmax(1), np.arange(len(waves)))
        np.testing.assert_allclose(weights.diagonal(), weights[0, 0])
        with self.assertRaisesRegex(ValueError, "all six"):
            starts.fit(examples[:-1])

    def test_distinct_starts_keep_pulse_and_respect_pins(self):
        scores = np.arange(6.)
        values = {starts.ASSET: "scratch-morph", starts.POSITION: .2}
        self.assertEqual(starts.starts(values, scores), ["scratch-morph", "pulse", "sawtooth"])
        self.assertEqual(starts.starts({starts.ASSET: "pulse"}, scores), ["pulse", "scratch-morph", "sawtooth"])
        for pin in (starts.ASSET, "Source 1 Wavetable", starts.POSITION):
            self.assertEqual(starts.starts(values, scores, [pin]), ["scratch-morph"])
        self.assertFalse(any(op[1] == starts.POSITION for op in starts.operations(values, "pulse")))
        self.assertIn(["param", starts.POSITION, "0.2000000"], starts.operations(values, "scratch-morph"))

    def test_replay_cannot_change_winner_or_spend_duplicate_renders(self):
        calls = []

        def score(plan, wave):
            calls.append((plan, wave))
            return [int((wave == "sine") != bool(plan)), 0]

        result = starts.compare({"single": ["sine"], "trained": ["sine", "pulse", "square"]}, score)
        self.assertEqual(calls, [(0, "sine"), (0, "pulse"), (0, "square"), (1, "sine"), (1, "pulse")])
        self.assertEqual(result["trained"]["winner"], "pulse")
        self.assertGreater(result["trained"]["replay"], result["single"]["replay"])
