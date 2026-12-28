import json
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

import numpy as np


class TransferTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(__file__).with_name(".test-transfer")
        shutil.rmtree(self.root, ignore_errors=True)
        self.root.mkdir()

    def tearDown(self):
        shutil.rmtree(self.root, ignore_errors=True)

    def extract_pooled_script(self):
        source = Path(__file__).with_name("vm-render.ps1").read_text()
        start = source.index('Set-Content "$root\\pooled.py" @\'') + len(
            'Set-Content "$root\\pooled.py" @\'')
        end = source.index("\n'@", start)
        path = self.root / "pooled.py"
        path.write_text(source[start:end].lstrip("\n"))
        return path

    def test_transfers_only_pooled_arrays_and_training_metadata(self):
        source = self.root / "source"
        target = self.root / "target"
        source.mkdir()
        np.savez(
            source / "0000.npz",
            features=np.ones((1, 2, 3), dtype=np.float16),
            grids=np.ones((1, 128), dtype=np.uint8),
            pooled=np.full((1, 40, 2, 64), 1.25, dtype=np.float16),
            pooled_grids=np.ones((1, 40, 128), dtype=np.uint8),
        )
        row = {
            "preset": 7, "variant": 12, "class_id": 7,
            "notes": [[60, 0.1, 0.5]], "velocity": 90,
            "changes": {"Filter 1 Cutoff": 0.1},
            "asset": [3, "sampler", "private-asset-id", "Private Asset"],
            "audio_sha256": "audio-hash",
            "original_sha256": "preset-hash",
            "preset_name": "Private Preset",
            "replayed": True, "split": "train", "validation": False,
            "controls": [True], "categorical": {"Filter 1 Type": True},
            "choices": {"Filter 1 Type": 1}, "slots": [3],
            "separation": True,
        }
        (source / "0000.json").write_text(json.dumps([row]))
        (source / "manifest.json").write_text(json.dumps({
            "version": "factory-stereo-logmel-64-v2", "seed": 68,
            "preset_root": r"C:\private\Presets",
            "asset_root": r"C:\private\Assets",
            "probe_sha256": "private-probe-hash",
            "bands": 64, "feature_hop": 4800, "feature_window": 2400,
            "pooled_bands": 64, "pooled_hop": 4800,
            "pooled_window": 2400, "count": 10, "controls": ["Filter 1 Cutoff"],
            "categorical": {"Filter 1 Type": [0, 1]},
            "class_count": 9, "duplicate_names": 1,
        }))
        (source / "skipped.json").write_text(json.dumps({
            "count": 1,
            "presets": [{
                "preset": 8, "name": "Private Skip",
                "path": r"C:\private\Presets\skip.equatorpreset",
                "original_sha256": "skip-hash", "reason": "silent",
            }],
        }))
        (source / "errors.jsonl").write_text(json.dumps({
            "preset": 9, "variant": 2, "path": r"C:\private\Presets\x",
            "error": "failed",
        }) + "\n")
        (source / "raw.wav").write_bytes(b"RIFF-private-audio")

        subprocess.run(
            [sys.executable, self.extract_pooled_script(), source, target],
            check=True)

        with np.load(target / "0000.npz") as archive:
            self.assertEqual(["pooled", "pooled_grids"], archive.files)
            np.testing.assert_array_equal(
                archive["pooled"], np.full((1, 40, 2, 64), 1.25))
        transferred = json.loads((target / "0000.json").read_text())[0]
        for key in ("preset", "variant", "class_id", "notes", "velocity",
                    "changes", "split", "validation", "controls",
                    "categorical", "choices", "slots", "separation"):
            self.assertEqual(row[key], transferred[key])
        self.assertEqual(row["asset"][:2], transferred["asset"][:2])
        self.assertEqual(64, len(transferred["asset"][2]))
        self.assertNotIn("audio_sha256", transferred)
        self.assertNotIn("original_sha256", transferred)
        self.assertNotIn("preset_name", transferred)
        self.assertFalse((target / "raw.wav").exists())
        manifest = json.loads((target / "manifest.json").read_text())
        for key in ("bands", "feature_hop", "feature_window", "pooled_bands",
                    "pooled_hop", "pooled_window", "controls", "categorical",
                    "count", "class_count"):
            self.assertIn(key, manifest)
        skipped = json.loads((target / "skipped.json").read_text())
        self.assertEqual([{"preset": 8, "reason": "silent"}], skipped["presets"])
        text = "\n".join(
            path.read_text() for path in target.iterdir()
            if path.suffix in (".json", ".jsonl"))
        for private in (
                "Private Preset", "Private Asset", "private-asset-id",
                "preset-hash", "audio-hash", "C:\\private", "private-probe-hash",
                "Private Skip", "skip-hash"):
            self.assertNotIn(private, text)


if __name__ == "__main__":
    unittest.main()
