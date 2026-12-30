import unittest

import numpy as np

import joint_precision as joint
import joint_report


class JointPrecisionTests(unittest.TestCase):
    def test_native_topology_precedes_parameters(self):
        ops = joint.scratch_ops({
            "Source 1 Wavetable Asset": "pulse", "Source 1 Type": 0,
            "Effect 2 Enabled": 1, "Effect 2 Type": 5,
            "route:enabled:LFO 1:0->Filter 1:0": "1", "LFO 1:0->Filter 1:0": .25,
        })
        self.assertLess(ops.index(["source", 1, "Wavetable"]), ops.index(["wavetable", 1, "pulse"]))
        self.assertLess(ops.index(["effect", 2, "SimpleDelay"]),
                        ops.index(["param", "Effect 2 Enabled", "1.0000000"]))
        self.assertIn(["route", "LFO 1:0", "Filter 1:0", "0.2500000"], ops)

    def test_gain_and_stereo_tail(self):
        audio = np.sin(np.arange(9600)[:, None] * .1) * np.ones((1, 2))
        np.testing.assert_allclose(joint.distances(audio, audio / 2), [0, 0], atol=1e-8)
        candidate = audio.copy()
        candidate[-3000:, 1] = 0
        self.assertTrue(all(d > 0 for d in joint.distances(audio, candidate)))

    def test_bootstrap_pairs_whole_patches_and_counts_missing_families(self):
        truth = np.broadcast_to(np.arange(6)[:, None, None], (6, 2, 3))
        guesses = truth.copy()
        guesses[3] = 2
        stats = joint_report.waveform_stats(
            {"scratch_7500": truth, "scratch_1": guesses}, joint_report.bootstrap(2, 100))
        self.assertIsNone(stats["pulse"]["precision"]["scratch_1"]["value"])
        self.assertEqual(stats["square"]["precision"]["scratch_1"]["value"]["estimate"], .5)
        self.assertAlmostEqual(stats["macro"]["recall"]["scratch_1"]["delta"]["estimate"], -1/6)
        self.assertEqual(stats["pulse"]["recall"]["scratch_1"]["delta"]["ci95"], [-1, -1])

    def test_audio_delta_uses_paired_patch_means(self):
        rows = [{"scores": {"factory_new": [i, i], "factory_old": [i + 1, i - 1],
                            "scratch_7500": [i, i]}} for i in range(36)]
        stats = joint_report.audio_stats(rows, joint_report.bootstrap(2, 100))
        self.assertEqual(stats["sine"]["factory_spectral"]["factory_new"]["value"]["estimate"], 10)
        np.testing.assert_allclose(stats["macro"]["factory_log_mel"]["factory_old"]["delta"]["ci95"], -1)
