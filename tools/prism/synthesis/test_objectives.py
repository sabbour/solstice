"""Focused score and search checks. Run with python -m unittest discover -s tools/prism/synthesis."""
import os
import unittest
from unittest.mock import patch

import numpy as np

import exp_search
import lab
import objectives as ob
import targets


class FakeRenderer:
    def render_many(self, jobs):
        return [np.full((1, 2), 0 if not ops else 1.0) for ops, _, _ in jobs]


class SharedPartsTests(unittest.TestCase):
    def test_blank_and_parameter_encoding(self):
        self.assertEqual(lab.ops_from(lab.blank_theta()), [])
        self.assertEqual(lab.ops_from(dict(lab.blank_theta(), wave="square")), [])
        theta = dict(lab.default_theta(), wave="triangle", unison=3, octave=-1, filter="LP24",
                     cutoff=.7, noise=.2, fenv=.4, lfo="pitch", lfodepth=.5,
                     chorus=.2, delay=.2, reverb=.2)
        ops = lab.ops_from(theta)
        for op in (["wavetable", 1, "triangle"], ["param", "Source 1 Coarse", "-0.2500000"],
                   ["param", "Source 1 Wavetable Unison", "0.2222222"],
                   ["source", 2, "Noise"], ["param", "Filter 1 Type", "1.0"],
                   ["route", "Envelope 2:0", "Filter 1:0", "0.4000000"],
                   ["route", "LFO 1:0", "Source 1:2", "0.3000000"],
                   ["effect", 1, "Chorus"], ["effect", 2, "SimpleDelay"],
                   ["effect", 3, "RoomReverb"]):
            self.assertIn(op, ops)

    def test_gap_uses_exact_and_blank_distances(self):
        with patch.object(ob, "auditory_distance", side_effect=[.6, .1, .25]):
            self.assertAlmostEqual(exp_search.gap("ref", "exact", "candidate", "blank"), .7)

    def test_scoring_rejects_invalid_audio(self):
        ref = np.sin(2 * np.pi * 440 * np.arange(24000) / lab.RATE)
        ref = np.column_stack((ref, ref))
        notes = [[69, .01, .08]]
        self.assertEqual(ob.evaluate(ref, ref.copy(), notes)["score"], 100)
        self.assertEqual(ob.evaluate(ref, ref.copy(), notes)["distance"], 0)
        with self.assertRaises(ValueError):
            ob.evaluate(np.zeros_like(ref), ref, notes)


class ObjectiveTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.renderer = lab.Renderer(workers=1)

    @classmethod
    def tearDownClass(cls):
        cls.renderer.close()

    def test_five_known_sounds(self):
        rng = np.random.default_rng(12)
        for name, truth, notes, _ in exp_search.test_set(0):
            with self.subTest(name=name):
                ref = lab.render_theta(self.renderer, truth, notes, targets.FRAMES)
                replay = lab.render_theta(self.renderer, truth, notes, targets.FRAMES)
                exact = ob.evaluate(ref, replay, notes)
                self.assertGreaterEqual(exact["score"], 98)
                self.assertGreaterEqual(100 * (1 - exact["distance"]), 98)
                silence = ob.evaluate(ref, np.zeros_like(ref), notes)
                self.assertLessEqual(silence["score"], 5)
                self.assertLessEqual(100 * (1 - silence["distance"]), 5)
                noise = rng.normal(0, np.std(ref), ref.shape)
                noise = ob.evaluate(ref, noise, notes)
                self.assertLessEqual(noise["score"], 5)
                self.assertLessEqual(100 * (1 - noise["distance"]), 5)
                for gain in (0.25, 4):
                    changed = ob.evaluate(ref, ref * gain, notes)
                    self.assertGreaterEqual(changed["score"], exact["score"] - 1)
                    self.assertGreaterEqual(100 * (1 - changed["distance"]),
                                            100 * (1 - exact["distance"]) - 1)
                shifted = np.zeros_like(ref)
                shifted[480:] = ref[:-480]
                changed = ob.evaluate(ref, shifted, notes)
                self.assertGreaterEqual(changed["score"], exact["score"] - 3)
                self.assertGreaterEqual(100 * (1 - changed["distance"]),
                                        100 * (1 - exact["distance"]) - 3)
                slow = dict(truth, attack=0.3)
                if truth["attack"] >= 0.25:
                    slow["attack"] = 0.0
                audio = lab.render_theta(self.renderer, slow, notes, targets.FRAMES)
                changed = ob.evaluate(ref, audio, notes)
                self.assertLess(changed["score"], exact["score"])
                self.assertGreater(changed["distance"], exact["distance"])

    def test_held_notes_and_invalid_audio(self):
        notes = [[60, 0.1, 0.4], [64, 0.6, 0.9]]
        self.assertEqual(exp_search.held_notes(notes), [[65, 0.1, 0.475], [69, 0.6, 0.975]])
        self.assertEqual(exp_search.analysis_notes(notes, {"octave": -1}),
                         [[48, 0.1, 0.4], [52, 0.6, 0.9]])
        with self.assertRaises(ValueError):
            ob.evaluate(np.zeros((100, 2)), np.zeros((100, 2)), notes)
        with self.assertRaises(ValueError):
            ob.evaluate(np.full((100, 2), np.nan), np.zeros((100, 2)), notes)

    def test_search_keeps_blank_if_trials_are_worse(self):
        theta, used = exp_search.run("explore+coord", FakeRenderer(), np.zeros((1, 2)),
                                     [[60, 0, 1]], lambda r, c, n: c[0, 0], 12, None, 4)
        self.assertTrue(theta["blank"])
        self.assertEqual(used, 12)


if __name__ == "__main__":
    unittest.main()
