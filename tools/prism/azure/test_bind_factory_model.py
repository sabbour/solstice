import hashlib
import json
from pathlib import Path
import tempfile
import unittest

import numpy as np

import bind_factory_model as binding


class FactoryBindingTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(dir=Path(__file__).parent)
        self.root = Path(self.temporary.name)

    def tearDown(self):
        self.temporary.cleanup()

    def test_fine_features_and_render_rows_must_match_exactly(self):
        rows = [{"preset": 0, "variant": 0, "audio_sha256": "a" * 64}]
        source = self.root / "source.npz"
        training = self.root / "training.npz"
        features = np.zeros((1, 200, 2, 128), dtype=np.float16)
        np.savez(source, features=features, grids=np.zeros((1, 200, 16), dtype=np.uint8))
        np.savez(training, features=features, grids=np.zeros((1, 200, 16), dtype=np.uint8))
        proof = binding.feature_binding(source, training, "0000", rows)
        self.assertEqual(hashlib.sha256(features.tobytes()).hexdigest(), proof["sha256"])
        features[0, 1, 0, 0] = 1
        np.savez(training, features=features, grids=np.zeros((1, 200, 16), dtype=np.uint8))
        with self.assertRaisesRegex(ValueError, "source and training features differ"):
            binding.feature_binding(source, training, "0000", rows)

    def test_corrected_asset_requires_exact_private_identity(self):
        source = self.root / "source"
        training = self.root / "training"
        source.mkdir()
        training.mkdir()
        original = {"preset": 3, "variant": 12, "class_id": 2,
                    "original_sha256": "b" * 64, "audio_sha256": "c" * 64}
        corrected = dict(original, asset=[1, "sampler", binding.opaque("asset-id")])
        corrected.pop("original_sha256")
        corrected.pop("audio_sha256")
        (source / "0000.json").write_text(json.dumps([original]))
        (training / "0000.json").write_text(json.dumps([corrected]))
        saved = {
            "preset_files": {"3": {"sha256": "b" * 64, "class_id": 2}},
            "assets": {"sampler:" + binding.opaque("asset-id"):
                       {"identity": "asset-id", "sha256": "d" * 64}},
        }
        labels = {"presets": {"2": {"preset": 3}},
                  "assets": {"keep": 0, "sampler:" + binding.opaque("asset-id"): 1}}
        classes, assets, renders, variations = binding.validate(
            source, training, saved, labels, 1)
        self.assertEqual({"2": {"preset": 3, "sha256": "b" * 64}}, classes)
        self.assertEqual({"sampler:asset-id": "d" * 64}, assets)
        self.assertEqual({(3, 12): "c" * 64}, renders)
        self.assertEqual(1, len(variations))
        with self.assertRaisesRegex(ValueError, "expected 0 corrected asset variations"):
            binding.validate(source, training, saved, labels)

    def test_shipped_model_pin_matches_runtime_metadata(self):
        root = Path(__file__).resolve().parents[1]
        pin = json.loads((root / "factory-match-model.json").read_text())
        labels = json.loads((root / "factory-match-labels.json").read_text())
        self.assertEqual("bundled", pin["delivery"])
        self.assertNotIn("url", pin)
        self.assertEqual(labels["model_sha256"], pin["sha256"])
        self.assertEqual(labels["model_size"], pin["sizeBytes"])
        self.assertEqual(labels["model_version"], pin["version"])
        self.assertTrue(all(set(row) == {"sha256"} for row in labels["presets"].values()))
        self.assertNotIn("corrected_asset_variations", labels)

    def test_runtime_assets_keep_only_opaque_identities(self):
        key = "wavetable:" + binding.opaque("private-asset")
        self.assertEqual({"keep": 0, key: 1}, binding.runtime_assets({"keep": 0, key: 1}))
        with self.assertRaisesRegex(ValueError, "opaque identities"):
            binding.runtime_assets({"wavetable:private-asset": 1})


if __name__ == "__main__":
    unittest.main()
