import importlib.util
import unittest
import json
import os
import queue
import subprocess
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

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
        self.addCleanup(train.Shard.cache.clear)
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary) / "test-train-shards"
            folder.mkdir()
            (folder / "0000.json").write_text(
                json.dumps([{"preset": 0}, {"preset": 1}]))
            np.savez(folder / "0000.npz",
                     features=np.zeros((2, 1, 2, 3), dtype=np.float16),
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

    def test_time_limit_keeps_export_reserve(self):
        self.assertFalse(train.time_limit_reached(59, 3, 60))
        self.assertTrue(train.time_limit_reached(60, 3, 60))
        self.assertFalse(train.time_limit_reached(100, None, 1000))
        self.assertFalse(train.time_limit_reached(100, 3, None))

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_cosine_schedule_decays_after_each_epoch(self):
        import torch
        parameter = torch.nn.Parameter(torch.tensor(1.0))
        optimizer = torch.optim.Adam([parameter], lr=.001)
        self.assertIsNone(train.learning_rate_scheduler(optimizer, 4, "constant"))
        scheduler = train.learning_rate_scheduler(optimizer, 4, "cosine")
        rates = [optimizer.param_groups[0]["lr"]]
        for _ in range(4):
            optimizer.step()
            scheduler.step()
            rates.append(optimizer.param_groups[0]["lr"])
        self.assertEqual(.001, rates[0])
        self.assertAlmostEqual(.0005, rates[2])
        self.assertAlmostEqual(0, rates[4])

    def test_main_metrics_uses_only_nonempty_separated_validation(self):
        validation = {"class_top4": .4}
        separated = {"class_top4": 0.0}
        examples = [
            ({"separated": True}, None, None),
            ({}, None, None),
            ({"separated": True}, None, None),
        ]
        self.assertEqual(
            (validation, "validation"),
            train.main_metrics(validation, separated, examples, [1]))
        self.assertEqual(
            (separated, "separated"),
            train.main_metrics(validation, separated, examples, [1, 2]))

    def test_best_checkpoint_keeps_score_and_uses_latest_tie(self):
        with tempfile.TemporaryDirectory(
                dir=Path(__file__).parent) as temporary:
            output = Path(temporary)
            state = {"epoch": 1}
            save = Mock()
            with patch.dict(
                    sys.modules, {"torch": SimpleNamespace(save=save)}):
                best = train.save_epoch_checkpoints(
                    output, state, {"epoch": 1, "main_top4": .5}, -1)
                self.assertEqual(.5, best)
                self.assertEqual(
                    ["checkpoint.pt", "best_checkpoint.pt"],
                    [call.args[1].name for call in save.call_args_list])

                save.reset_mock()
                best = train.save_epoch_checkpoints(
                    output, {"epoch": 2},
                    {"epoch": 2, "main_top4": .4}, best)
                self.assertEqual(.5, best)
                self.assertEqual(
                    ["checkpoint.pt"],
                    [call.args[1].name for call in save.call_args_list])

                save.reset_mock()
                best = train.save_epoch_checkpoints(
                    output, {"epoch": 3},
                    {"epoch": 3, "main_top4": .5}, best)
                self.assertEqual(.5, best)
                self.assertEqual(
                    ["checkpoint.pt", "best_checkpoint.pt"],
                    [call.args[1].name for call in save.call_args_list])
            self.assertEqual(
                3, json.loads(
                    (output / "best_metrics.json").read_text())["epoch"])

    @unittest.skipUnless(
        importlib.util.find_spec("torch"),
        "requires PyTorch")
    def test_local_training_without_manifest_keeps_unbound_labels(self):
        with tempfile.TemporaryDirectory(
                dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            dataset = root / "dataset"
            output = root / "output"
            dataset.mkdir()
            labels = [
                {"preset": 0, "variant": index,
                 "validation": index >= 2}
                for index in range(4)
            ]
            (dataset / "0000.json").write_text(json.dumps(labels))
            np.savez(
                dataset / "0000.npz",
                features=np.zeros(
                    (4, data.feature_frames(data.HOP), 2, data.BANDS),
                    dtype=np.float16))
            with patch.object(sys, "argv", [
                    "train.py", "--dataset", str(dataset),
                    "--output", str(output), "--epochs", "2",
                    "--lr-schedule", "cosine",
                    "--batch-size", "2", "--device", "cpu"]):
                train.main()
            metrics = [json.loads(line) for line in
                       (output / "metrics.jsonl").read_text().splitlines()]
            self.assertEqual(len(metrics), 2)
            self.assertAlmostEqual(metrics[0]["learning_rate"], .001)
            self.assertAlmostEqual(metrics[1]["learning_rate"], .0005)
            exported = json.loads(
                (output / "labels.json").read_text())
            self.assertNotIn("dataset_binding", exported)
            self.assertTrue((output / "model.onnx").is_file())

    def test_training_shuffle_mixes_shards_and_classes(self):
        shards = [train.Shard(str(i), "features") for i in range(10)]
        examples = [({"preset": i}, train.Feature(shards[i//10], i%10), None)
                    for i in range(100)]
        indices = train.shuffle_indices(list(range(100)), examples, np.random.default_rng(68))
        self.assertGreater(len({examples[i][1].shard for i in indices[:20]}), 5)

    def test_training_preserves_noncontiguous_classes_and_requires_both_splits(self):
        examples = [
            ({"preset": 0, "variant": 0, "class_id": 0, "validation": False,
              "preset_name": "A", "original_sha256": "aaa"}, None, None),
            ({"preset": 0, "variant": 60, "class_id": 0, "validation": True,
              "preset_name": "A", "original_sha256": "aaa"}, None, None),
            ({"preset": 4, "variant": 0, "class_id": 2, "validation": False,
              "preset_name": "B", "original_sha256": "bbb"}, None, None),
            ({"preset": 4, "variant": 60, "class_id": 2, "validation": True,
              "preset_name": "B", "original_sha256": "bbb"}, None, None),
        ]
        classes, presets = train.class_layout(examples, {"count": 3})
        self.assertEqual(classes, 3)
        self.assertEqual(list(presets), [0, 2])
        exported = json.loads(json.dumps({"classes": classes, "presets": presets}))
        self.assertEqual(exported["presets"]["2"]["sha256"], "bbb")
        self.assertEqual(exported["presets"]["2"]["preset"], 4)
        self.assertEqual([train.targets(row, {"keep": 0})[0] for row in examples],
                         [0, 0, 2, 2])
        train_rows, valid_rows = train.training_split(examples)
        self.assertEqual(train_rows, [0, 2])
        self.assertEqual(valid_rows, [1, 3])
        examples[3][0]["validation"] = False
        with self.assertRaisesRegex(ValueError, "every class"):
            train.training_split(examples)

    def test_class_layout_binds_the_first_rendered_duplicate(self):
        examples = [
            ({"preset": 1, "variant": 0, "class_id": 0, "validation": False,
              "preset_name": "Standard", "original_sha256": "standard"}, None, None),
            ({"preset": 2, "variant": 0, "class_id": 0, "validation": False,
              "preset_name": "MPE", "original_sha256": "mpe"}, None, None),
        ]
        _, presets = train.class_layout(examples, {"count": 3})
        self.assertEqual(
            presets[0],
            {"name": "Standard", "sha256": "standard", "preset": 1})

    def test_renderer_serializes_path_save_target(self):
        class Input:
            def __init__(self):
                self.request = None

            def write(self, line):
                self.request = json.loads(line)
                np.zeros((2, 2), dtype=np.float32).tofile(self.request["out"])
                Path(self.request["save"]).write_bytes(b"rendered")

            def flush(self):
                pass

        class Output:
            def readline(self):
                return "ok\n"

        renderer = lab.Renderer.__new__(lab.Renderer)
        renderer.procs = queue.Queue()
        input_ = Input()
        renderer.procs.put((0, type("Process", (), {"stdin": input_, "stdout": Output()})()))
        renderer.lock = lab.threading.Lock()
        renderer.count = 0
        with tempfile.TemporaryDirectory() as temporary:
            Path(temporary, "scratch").mkdir()
            with patch.object(lab, "LAB", temporary):
                target = Path(temporary) / "test-renderer-save.equatorpreset"
                audio = renderer.render([], [[60, .1, .2]], 2, save=target)
            self.assertEqual(input_.request["save"], str(target))
            self.assertEqual(audio.shape, (2, 2))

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

    def test_labels_and_masks_come_from_the_saved_upgraded_preset(self):
        with tempfile.TemporaryDirectory() as temporary:
            legacy = Path(temporary) / "legacy.equatorpreset"
            upgraded = Path(temporary) / "upgraded.equatorpreset"
            legacy.write_text('<PARAM id="Source 1 Enabled" value="1">'
                              '<PARAM id="Source 1 Type" value="0">'
                              '<PARAM id="Source 1 Wavetable Unison" value="0">'
                              '<PARAM id="Source 1 Wavetable Detune" value="0">')
            upgraded_text = ('<PARAM id="Source 1 Enabled" value="1">'
                             '<PARAM id="Source 1 Type" value="0">'
                             '<PARAM id="Source 1 Wavetable Unison" value=".5">'
                             '<PARAM id="Source 1 Wavetable Detune" value=".25">')
            def render(renderer, path, notes, frames, velocity=100, ops=None, save=None):
                Path(save).write_text(upgraded_text)
                return np.ones((frames, 2), dtype=np.float64) * .1

            with patch.object(lab, "render_preset", side_effect=render):
                state = data.inspect_preset(None, legacy, upgraded)
            self.assertEqual(state["choices"]["Source 1 Wavetable Unison"], 3)
            detune = data.FIELDS.index("Source 1 Wavetable Detune")
            self.assertTrue(state["controls"][detune])
            self.assertTrue(state["categorical"]["Source 1 Wavetable Unison"])

    def test_partial_shard_resumes_and_interrupted_pair_rebuilds(self):
        with tempfile.TemporaryDirectory() as temporary:
            prefix = Path(temporary) / "0000"
            expected = [0, 1]
            first = {"preset": 0, "variant": 0}
            data.save_shard(prefix, [first], [np.zeros((1, 2, 3))], [np.zeros((1, 4))],
                            [np.zeros((1, 2, 3))], [np.zeros((1, 4))], expected, False)
            rows, features, grids, pooled, pooled_grids, complete = data.load_shard(prefix, expected)
            self.assertFalse(complete)
            self.assertEqual(data.pending_presets(expected, rows), [1])
            data.save_shard(prefix, rows + [{"preset": 1, "variant": 0}],
                            features + [np.zeros((1, 2, 3))], grids + [np.zeros((1, 4))],
                            pooled + [np.zeros((1, 2, 3))],
                            pooled_grids + [np.zeros((1, 4))], expected, True)
            self.assertTrue(data.load_shard(prefix, expected)[5])
            np.savez(prefix.with_suffix(".npz"), features=np.zeros((1, 1, 2, 3)))
            rows, features, grids, pooled, pooled_grids, complete = data.load_shard(prefix, expected)
            self.assertEqual(rows, [])
            self.assertFalse(complete)

    def test_tests_preserve_preexisting_cwd_paths(self):
        tests = [
            "test_factory_dataset.FactoryDataTests."
            "test_training_loads_only_selected_shard_features_lazily",
            "test_factory_dataset.FactoryDataTests."
            "test_renderer_serializes_path_save_target",
            "test_listening.ListeningTests.test_wav_peak_limit_keeps_the_matched_rms",
            "test_listening.ListeningTests."
            "test_saved_copy_preserves_source_version_and_gets_its_own_uuid",
            "test_listening.ListeningTests.test_report_accepts_a_new_effect_parameter",
            "test_settings.SettingsTests.test_raw_audio_keeps_float32_peaks",
        ]
        files = {
            "test-renderer-save.equatorpreset": b"renderer",
            "listening-test.wav": b"listening",
            "listening-source.equatorpreset": b"source",
            "listening-saved.equatorpreset": b"saved",
            "test-settings-raw.wav": b"raw",
            "test-train-shards/sentinel": b"shards",
            "listening-report-test/sentinel": b"report",
        }
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name, content in files.items():
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(content)
            environment = os.environ.copy()
            environment["PYTHONPATH"] = str(Path(__file__).parent) + os.pathsep + \
                environment.get("PYTHONPATH", "")
            result = subprocess.run(
                [sys.executable, "-m", "unittest", "-q", *tests],
                cwd=root,
                env=environment,
                capture_output=True,
                text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            for name, content in files.items():
                self.assertEqual((root / name).read_bytes(), content, name)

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
