import hashlib
import json
import shutil
import unittest
from pathlib import Path

from hydrate_labels import hydrate, opaque_asset_id


class HydrateLabelsTests(unittest.TestCase):
    def test_adds_the_local_preset_lookup_map(self):
        root = Path(__file__).with_name(".test-hydrate")
        shutil.rmtree(root, ignore_errors=True)
        try:
            root.mkdir()
            preset_root = root / "presets"
            preset_root.mkdir()
            preset = preset_root / "Sample.equatorpreset"
            preset.write_bytes(b"preset")
            asset_root = root / "assets"
            asset_folder = asset_root / "Samples"
            asset_folder.mkdir(parents=True)
            ident = "0123456789abcdef0123456789abcdef"
            (asset_folder / "Asset.roliinstrument").write_bytes(
                b"ROLI" + b"\0" * 4 + ident.encode())
            opaque = opaque_asset_id(
                "01234567-89ab-cdef-0123-456789abcdef")
            labels_path = root / "labels.json"
            labels_path.write_text(json.dumps({
                "classes": 1,
                "presets": {"0": {"name": None, "sha256": None}},
                "assets": {"keep": 0, f"sampler:{opaque}": 1},
            }))

            hydrate(labels_path, preset_root, asset_root)

            labels = json.loads(labels_path.read_text())
            self.assertEqual("Sample", labels["presets"]["0"]["name"])
            self.assertEqual(
                hashlib.sha256(b"preset").hexdigest(),
                labels["presets"]["0"]["sha256"])
            self.assertEqual(
                1,
                labels["assets"][
                    "sampler:01234567-89ab-cdef-0123-456789abcdef"])
        finally:
            shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
