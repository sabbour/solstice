import unittest
from unittest.mock import Mock, mock_open, patch

import numpy as np

import factory_retrieval as search


class FactoryRetrievalTests(unittest.TestCase):
    def test_query_identities_change_gallery_but_not_fit(self):
        rows = np.repeat([12, 30, 41], 9)
        vectors = np.arange(54, dtype=float).reshape(-1, 2)
        before = search.fit_metric(rows, vectors, [30])
        vectors[rows == 30] *= 100
        after = search.fit_metric(rows, vectors, [30])
        np.testing.assert_array_equal(before[2], after[2])
        np.testing.assert_array_equal(before[3], after[3])
        self.assertFalse(np.array_equal(before[1], after[1]))
        with self.assertRaisesRegex(ValueError, "nine performances"):
            search.fit_metric(rows[1:], vectors[1:], [30])

    def test_metric_discounts_variation_between_strikes_of_the_same_instrument(self):
        rows = np.repeat([1, 2, 3, 4], 9)
        vectors = np.repeat([[0., 1.], [0., -1.], [1., 1.], [6., -1.]], 9, axis=0)
        vectors[:18, 0] = np.tile(np.arange(-4, 5), 2)
        metric = search.fit_metric(rows, vectors, [3, 4])
        raw, trained = search.metric_rank(metric, np.array([6., 1.]))
        self.assertEqual(raw[0], 4)
        self.assertEqual(trained[0], 3)

    def test_metric_only_compares_four_starts_and_shares_overlapping_renders(self):
        renderer = Mock()
        keys = list(range(20))
        notes = [[60, .1, .5]]
        with patch.object(search, "compare", return_value=(keys, keys[3:])), \
                patch.object(search, "score", return_value=None):
            report = search.evaluate(None, keys, renderer, np.ones((24000, 2)), notes,
                                     None, learned=keys[6:])
        self.assertEqual(report["starts"], {"classifier4": keys[:4], "feature4": keys[3:7],
                                            "learned4": keys[6:10]})
        self.assertEqual(renderer.render.call_count, 10)

    def test_replay_opens_one_copy_per_frozen_winner_and_rejects_clipping(self):
        renderer = Mock()
        renderer.render.side_effect = [np.full((168000, 2), .3), np.full((168000, 2), 1.2)]
        winners = {"first": {"best": 5}, "second": {"best": 5}, "invalid": None}
        paths = {3: Mock(), 5: Mock()}
        with patch.object(search.Path, "open", mock_open()) as opened, \
                patch.object(search.Path, "unlink") as removed:
            self.assertEqual(search.replay(paths, renderer, 3, winners), {5: None})
        opened.assert_called_once_with("xb")
        opened().write.assert_called_once_with(paths[5].read_bytes.return_value)
        removed.assert_called_once()
        self.assertEqual(renderer.render.call_count, 2)
        self.assertNotEqual(renderer.render.call_args.kwargs["preset"], paths[5])

    def test_distinct_presets_keep_best_performance(self):
        rows = np.array([9, 7, 7, 9, 3])
        vectors = np.array([[4], [1], [2], [0], [3]])
        self.assertEqual(search.ranked(rows, vectors, np.array([0])), [9, 7, 3])

    def test_same_pitch_distinguishes_decay_and_bright_attack_from_gain(self):
        notes = [[60, .1, .7], [64, .1, .7]]
        self.assertEqual(len(list(search.strikes(notes))), 1)
        t = np.arange(48000) / 48000 - .1
        core = np.sin(2 * np.pi * 260 * t) * (t >= 0)
        attack = .2 * np.sin(2 * np.pi * 4200 * t) * ((t >= 0) & (t < .08))
        pluck = core * np.exp(-12 * t)

        def describe(x):
            audio = np.column_stack((x, -x))
            return search.describe(search.data.pooled(audio, 64, 4800, 1200), notes)

        target = describe(pluck + attack)
        vectors = np.stack([describe(core + attack), describe(pluck), describe(.2 * (pluck + attack))])
        self.assertEqual(search.ranked(np.arange(3), vectors, target)[0], 2)
        self.assertGreater(vectors[0, -1], target[-1])
        self.assertLess(vectors[1, -3], target[-3])

    def test_overload_cannot_win_and_wider_winner_keeps_classifier_rank(self):
        rows = list(range(20))
        features = rows[::-1]
        audio = np.ones((24000, 2)) * .2
        notes = [[60, 0, .4]]

        class Renderer:
            def render(self, *args, preset, **kwargs):
                result = audio.copy()
                result[0, 1] = 1.1 if preset == 0 else preset / 20
                return result

        with patch.object(search, "compare", return_value=(rows, features)), \
                patch.object(search.joint, "distances", side_effect=lambda _, x: (x[0, 1], 0)):
            result = search.evaluate(None, rows, Renderer(), audio, notes, None)
        self.assertIsNone(result["scores"][0])
        self.assertEqual(result["results"]["classifier4"]["best"], 1)
        self.assertEqual(result["results"]["feature4"]["best"], 16)
        self.assertEqual(result["results"]["feature16"]["classifier_rank"], 5)
