import unittest

import numpy as np

import dataset
import lab


class DatasetTests(unittest.TestCase):
    def test_labels_and_phrases_are_repeatable(self):
        first = lab.instrument(68, 3)
        self.assertEqual(first, lab.instrument(68, 3))
        self.assertNotEqual(first, lab.instrument(68, 4))
        left = lab.phrase(68, 3, 0)
        right = lab.phrase(68, 3, 1)
        self.assertEqual(left, lab.phrase(68, 3, 0))
        self.assertNotEqual(left, right)
        for notes in (left, right):
            self.assertTrue(1 <= len(notes) <= 6)
            self.assertTrue(all(36 <= n[0] <= 84 and 0 <= n[1] < n[2] <= 3.6 for n in notes))
        self.assertEqual(lab.ops_from(first), lab.ops_from(first.copy()))
        values, switches = lab.encode_controls(first)
        self.assertEqual(len(values), len(lab.CONT))
        self.assertTrue(np.isfinite(values).all())
        self.assertEqual(sum(switches), len(lab.DISC))

    def test_features_and_note_grid(self):
        notes = [[60, .01, .03]]
        audio = np.zeros((4800, 2), dtype=np.float32)
        audio[:, 0] = np.sin(2 * np.pi * 440 * np.arange(len(audio)) / lab.RATE)
        bands, grid, frames = lab.features(audio, notes)
        self.assertEqual(bands.shape, (2, 400, 128))
        self.assertEqual(bands.dtype, np.float16)
        self.assertEqual(frames, 4800)
        self.assertTrue(np.array_equal(np.unpackbits(grid, axis=1), lab.note_grid(notes)))
        self.assertTrue(np.isfinite(bands).all())
        self.assertTrue(np.any(bands[0] != bands[1]))

    def test_split_keeps_instruments_together(self):
        split = dataset.instrument_split(100, 68, 10)
        self.assertEqual(len(split["train"]), 90)
        self.assertEqual(len(split["validation"]), 10)
        self.assertFalse(set(split["train"]) & set(split["validation"]))
        self.assertEqual(split, dataset.instrument_split(100, 68, 10))


if __name__ == "__main__":
    unittest.main()
