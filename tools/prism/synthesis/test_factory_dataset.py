import unittest
import json
from pathlib import Path
from unittest.mock import patch

import numpy as np

import factory_dataset as data
import index
import lab
import train


class FactoryDataTests(unittest.TestCase):
    def test_manifest_roundtrip_keeps_tuple_choices_json_compatible(self):
        meta = {"categorical": {"Filter 1 Type": (0, 1), "Unison": (1, 2, 3)}}
        self.assertEqual(data.manifest_value(meta), json.loads(json.dumps(meta)))
        self.assertNotEqual(meta, json.loads(json.dumps(meta)))

    def test_training_loads_only_selected_shard_features_lazily(self):
        folder = Path("test-train-shards")
        folder.mkdir(exist_ok=True)
        try:
            (folder / "0000.json").write_text(json.dumps([{"preset": 0}, {"preset": 1}]))
            np.savez(folder / "0000.npz", features=np.zeros((2, 1, 2, 3), dtype=np.float16),
                     features_other=np.ones((2, 1, 2, 3), dtype=np.float16),
                     features_combined=np.full((2, 1, 2, 3), 2, dtype=np.float16),
                     grids=np.zeros((2, 1, 16), dtype=np.uint8))
            train.Shard.cache.clear()
            rows = train.rows(folder, "fine", "combined")
            self.assertEqual(len(rows), 2)
            self.assertEqual(len(train.Shard.cache), 0)
            self.assertIsNone(rows[0][2])
            self.assertEqual(rows[0][1].get()[0, 0, 0], 2)
            self.assertEqual(len(train.Shard.cache), 1)
            self.assertEqual(next(iter(train.Shard.cache)).key, "features_combined")
        finally:
            for path in folder.iterdir():
                path.unlink()
            folder.rmdir()
            train.Shard.cache.clear()

    def test_time_limit_keeps_export_reserve(self):
        self.assertFalse(train.time_limit_reached(59, 3, 60))
        self.assertTrue(train.time_limit_reached(60, 3, 60))
        self.assertFalse(train.time_limit_reached(100, None, 1000))
        self.assertFalse(train.time_limit_reached(100, 3, None))

    def test_training_shuffle_mixes_shards_and_classes(self):
        shards = [train.Shard(str(i), "features") for i in range(10)]
        examples = [({"preset": i}, train.Feature(shards[i//10], i%10), None)
                    for i in range(100)]
        indices = train.shuffle_indices(list(range(100)), examples, np.random.default_rng(68))
        self.assertGreater(len({examples[i][1].shard for i in indices[:20]}), 5)

    def test_base_phrases_and_variation_notes(self):
        base = data.base_notes()
        self.assertEqual(len(base), 12)
        self.assertEqual([v for _, v in base[:9]], [48, 80, 112] * 3)
        self.assertEqual(data.phrase(68, 3, 4, 0), data.phrase(68, 3, 4, 0))
        self.assertNotEqual(data.phrase(68, 3, 4, 0), data.phrase(68, 3, 4, 1))

    def test_pooled_features_and_note_grid(self):
        audio = np.zeros((data.FRAMES, 2), dtype=np.float32)
        audio[:, 0] = np.sin(2 * np.pi * 440 * np.arange(len(audio)) / lab.RATE)
        audio[:, 1] = .5 * audio[:, 0]
        bands = data.pooled(audio)
        self.assertEqual(bands.shape, (200, 2, 128))
        self.assertTrue(np.isfinite(bands).all())
        self.assertTrue(np.any(bands[:, 0] != bands[:, 1]))
        grid = np.unpackbits(data.note_grid([[60, .1, .2]]), axis=1)
        self.assertEqual(grid.shape, (200, 128))
        self.assertEqual(grid[5, 60], 1)
        self.assertEqual(grid[10, 60], 0)

    def test_asset_and_control_targets(self):
        row = {"preset": 3, "class_id": 2, "asset": [2, "sampler", "id", "name"],
               "changes": {"Filter 1 Cutoff": -.2}, "controls": [True, False, True, True, True, True]}
        self.assertEqual(train.asset_key(row["asset"]), "sampler:id")
        target = train.targets((row, None, None), {"keep": 0, "sampler:id": 1})
        self.assertEqual(target[:3], (2, 2, 1))
        self.assertEqual(target[3][0], -.2)
        self.assertEqual(target[4].tolist(), [1, 0, 1, 1, 1, 1])

    def test_shard_variants_keep_validation_together(self):
        self.assertEqual(data.SHARD_SIZE, 10)
        self.assertEqual(data.phrase(68, 3, 24, 0), data.phrase(68, 3, 24, 0))
        self.assertNotEqual(data.phrase(68, 3, 23, 0), data.phrase(68, 3, 24, 0))
        self.assertNotEqual(data.phrase(68, 3, 24, 0), data.phrase(69, 3, 24, 0))

    def test_moves_silent_split_notes_to_playable_pitch(self):
        notes = [[48, .1, .5], [60, .6, 1.0]]
        self.assertEqual(data.move_notes(notes, {60, 72}), [[60, .1, .5], [60, .6, 1.0]])
        self.assertEqual(data.move_notes(notes, {48, 60, 72}), notes)

    def test_mpe_and_standard_share_one_class(self):
        paths = [Path("Presets/A/MPE/Sound.equatorpreset"),
                 Path("Presets/A/Standard/Sound.equatorpreset"),
                 Path("Presets/B/Standard/Sound.equatorpreset")]
        self.assertEqual(data.class_ids(paths), [0, 0, 2])

    def test_index_moves_silent_split_to_audible_pitch(self):
        def render(renderer, path, notes, frames):
            audio = np.zeros((frames, 2), dtype=np.float32)
            if any(note[0] == 61 for note in notes):
                audio[:, 0] = .1
            return audio
        with patch.object(lab, "render_preset", side_effect=render), \
             patch.object(index, "summary", return_value=np.zeros(152)):
            row = index.one(None, Path(__file__))
        self.assertEqual(len(row["features"]), 3)
        self.assertNotIn("error", row)

    def test_training_bleed_moves_frequency_mask(self):
        feature = np.zeros((40, 2, 64), dtype=np.float32)
        other = np.zeros_like(feature)
        result = train.augment_feature(feature, other, np.random.default_rng(68))
        self.assertTrue(np.isfinite(result).all())
        self.assertEqual(result.dtype, np.float32)
        self.assertTrue(np.any(result[0] != result[-1]))

    def test_gain_augmentation_reaches_fifteen_db(self):
        feature = np.zeros((200, 2, 128), dtype=np.float32)
        for seed in range(100):
            result = train.augment_feature(feature, None, np.random.default_rng(seed), synthetic=False)
            self.assertLessEqual(abs(result[0, 0, 0]), np.log(10**(15/20)) + 1e-6)

    def test_augmented_batch_keeps_float32_features(self):
        row = {"preset": 0, "notes": [[60, .1, .7]], "controls": [True] * 6, "slots": [1]}
        examples = [(row, np.zeros((200, 2, 128), dtype=np.float16), data.note_grid(row["notes"]))]
        values = train.batch(examples, [0], {"keep": 0}, True, np.random.default_rng(1), [0])
        self.assertEqual(values[0].dtype, np.float32)


if __name__ == "__main__":
    unittest.main()
