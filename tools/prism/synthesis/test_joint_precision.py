import unittest

import numpy as np

import joint_precision as joint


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
