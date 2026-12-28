import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np


class ExportCheckpointTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location(
            "prism_export_checkpoint",
            Path(__file__).with_name("export_checkpoint.py"))
        cls.export = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.export)

    def test_max_difference_checks_every_output(self):
        self.assertEqual(
            3.0,
            self.export.max_difference(
                [np.zeros(1), np.zeros(1)],
                [np.zeros(1), np.asarray([3.0])]))

    def test_max_difference_accepts_matching_mask_values(self):
        values = [np.asarray([-np.inf, 1.0])]
        self.assertEqual(
            0.0, self.export.max_difference(values, values))

    def test_sanitized_assets_hash_private_identities(self):
        assets = {"keep": 0, "sampler:private-id": 1}
        self.assertEqual(
            ["keep", "sampler"],
            [key.split(":", 1)[0] for key in
             self.export.sanitized_assets(assets)])
        self.assertNotIn(
            "private-id", json.dumps(self.export.sanitized_assets(assets)))

    def test_sample_input_rejects_an_empty_dataset(self):
        fake = {
            "feature_mode": "fine",
            "classes": 1,
            "stem_set": "other",
        }
        with mock.patch.object(Path, "glob", return_value=[]):
            with self.assertRaisesRegex(ValueError, "no feature shards"):
                self.export.sample_inputs(
                    fake, Path(__file__).parent)

    def test_exact_pool_exports_both_encoders_with_parity(self):
        import onnxruntime as ort
        import torch

        synthesis = Path(__file__).parents[1] / "synthesis"
        sys.path.insert(0, str(synthesis))
        try:
            import train
            for encoder in ("baseline", "deep"):
                model = train.model_setup(
                    4, 1, encoder=encoder).eval()
                features = torch.zeros(1, 200, 2, 128)
                notes = torch.zeros(1, 1, 128)
                proposed = torch.zeros(1, dtype=torch.long)
                with torch.no_grad():
                    expected = model(features, notes, proposed)
                with tempfile.TemporaryDirectory(
                        dir=Path(__file__).parent) as directory:
                    path = Path(directory) / "model.onnx"
                    torch.onnx.export(
                        model, (features, notes, proposed), path,
                        input_names=[
                            "features", "notes", "proposed_class"],
                        output_names=[
                            "class_logits", "slot_logits",
                            "asset_logits", "edits", "choices"],
                        opset_version=17, dynamo=False)
                    session = ort.InferenceSession(
                        str(path),
                        providers=["CPUExecutionProvider"])
                    actual = session.run(None, {
                        "features": features.numpy(),
                        "notes": notes.numpy(),
                        "proposed_class": proposed.numpy(),
                    })
                difference = self.export.max_difference(
                    self.export.to_numpy(expected), actual)
                self.assertLess(
                    difference, 1e-4,
                    f"{encoder} export differs by {difference}")
        finally:
            sys.path.remove(str(synthesis))
            sys.modules.pop("train", None)

    def test_legacy_checkpoint_reconstructs_adaptive_pool(self):
        from torch import nn

        synthesis = Path(__file__).parents[1] / "synthesis"
        sys.path.insert(0, str(synthesis))
        try:
            import train
            checkpoint = {
                "classes": 1,
                "assets": {"keep": 0},
                "controls": [],
                "categorical": {},
                "model": train.model_setup(
                    1, 1, control_count=0, categorical={},
                    encoder="baseline", pool="adaptive").state_dict(),
            }
            self.assertIsInstance(
                self.export.make_model(checkpoint).encoder[-1],
                nn.AdaptiveAvgPool2d)
            checkpoint["pool"] = "adaptive"
            self.assertIsInstance(
                self.export.make_model(checkpoint).encoder[-1],
                nn.AdaptiveAvgPool2d)
            checkpoint["pool"] = "unknown"
            with self.assertRaisesRegex(ValueError, "unknown pool"):
                self.export.make_model(checkpoint)
        finally:
            sys.path.remove(str(synthesis))
            sys.modules.pop("train", None)

    def test_labels_keep_render_binding_and_preset_index(self):
        import types

        train = types.SimpleNamespace(data=types.SimpleNamespace(
            BANDS=128, POOLED_BANDS=64, HOP=960, POOLED_HOP=4800,
            WINDOW=2048, POOLED_WINDOW=1200))
        checkpoint = {
            "classes": 3,
            "assets": {"keep": 0},
            "presets": {2: {"preset": 17, "name": None, "sha256": None}},
            "controls": ["Cut"],
            "categorical": {"Type": [0, 1]},
            "feature_mode": "fine",
            "stem_set": "other",
            "encoder": "deep",
            "pool": "exact-bin",
        }
        with tempfile.TemporaryDirectory(
                dir=Path(__file__).parent) as directory:
            with mock.patch.dict(sys.modules, {"train": train}):
                self.export.write_labels(
                    checkpoint, Path(directory),
                    {"dataset_binding": "render-binding"})
            labels = json.loads(
                (Path(directory) / "labels.json").read_text())
        self.assertEqual("render-binding", labels["dataset_binding"])
        self.assertEqual(17, labels["presets"]["2"]["preset"])

    def test_labels_legacy_preset_map_uses_class_index(self):
        import types

        train = types.SimpleNamespace(data=types.SimpleNamespace(
            BANDS=128, POOLED_BANDS=64, HOP=960, POOLED_HOP=4800,
            WINDOW=2048, POOLED_WINDOW=1200))
        checkpoint = {
            "classes": 1, "assets": {"keep": 0},
            "presets": {7: {"name": "Legacy", "sha256": "hash"}},
            "controls": [], "categorical": {}, "feature_mode": "fine",
            "stem_set": "other",
        }
        with tempfile.TemporaryDirectory(
                dir=Path(__file__).parent) as directory:
            with mock.patch.dict(sys.modules, {"train": train}):
                self.export.write_labels(checkpoint, Path(directory), {})
            labels = json.loads(
                (Path(directory) / "labels.json").read_text())
        self.assertEqual(7, labels["presets"]["7"]["preset"])

    def test_labels_allow_local_metadata_without_dataset_binding(self):
        import types

        train = types.SimpleNamespace(data=types.SimpleNamespace(
            BANDS=128, POOLED_BANDS=64, HOP=960, POOLED_HOP=4800,
            WINDOW=2048, POOLED_WINDOW=1200))
        checkpoint = {
            "classes": 1, "assets": {"keep": 0},
            "presets": {0: {"preset": 0}}, "controls": [],
            "categorical": {}, "feature_mode": "fine",
            "stem_set": "other", "encoder": "baseline",
        }
        with tempfile.TemporaryDirectory(
                dir=Path(__file__).parent) as directory:
            with mock.patch.dict(sys.modules, {"train": train}):
                self.export.write_labels(
                    checkpoint, Path(directory), {})
            labels = json.loads(
                (Path(directory) / "labels.json").read_text())
        self.assertNotIn("dataset_binding", labels)


if __name__ == "__main__":
    unittest.main()
