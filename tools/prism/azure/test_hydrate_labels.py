import json
import shutil
import unittest
from pathlib import Path

from hydrate_labels import hydrate
from local_label_map import save, snapshot


class HydrateLabelsTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(__file__).with_name(".test-hydrate")
        shutil.rmtree(self.root, ignore_errors=True)
        self.root.mkdir()
        self.roots = [self.root / "presets-a", self.root / "presets-b"]
        for root in self.roots:
            root.mkdir()
        (self.roots[0] / "One.equatorpreset").write_bytes(b"one")
        (self.roots[1] / "Two.equatorpreset").write_bytes(b"two")
        self.assets = self.root / "assets"
        folder = self.assets / "Samples"
        folder.mkdir(parents=True)
        ident = "0123456789abcdef0123456789abcdef"
        (folder / "Asset.roliinstrument").write_bytes(
            b"ROLI" + b"\0" * 4 + ident.encode())
        self.map_path = self.root / "render-label-map.json"
        save(self.map_path, self.roots, self.assets)

    def tearDown(self):
        shutil.rmtree(self.root, ignore_errors=True)

    def labels(self):
        saved = json.loads(self.map_path.read_text())
        labels_path = self.root / "labels.json"
        labels_path.write_text(json.dumps({
            "classes": len(saved["presets"]) + 1,
            "presets": {
                key: {"name": None, "sha256": None}
                for key in saved["presets"]
            },
            "assets": {"keep": 0, **{
                key: 1 for key in saved["assets"]
            }},
        }))
        return labels_path

    def test_adds_the_exact_local_map_from_multiple_roots(self):
        labels_path = self.labels()

        hydrate(labels_path, self.map_path, self.roots, self.assets)

        labels = json.loads(labels_path.read_text())
        self.assertEqual({"One", "Two"}, {
            row["name"] for row in labels["presets"].values()
        })
        self.assertIn(
            "sampler:01234567-89ab-cdef-0123-456789abcdef",
            labels["assets"])

    def test_rejects_a_changed_preset(self):
        (self.roots[0] / "One.equatorpreset").write_bytes(b"changed")

        with self.assertRaisesRegex(ValueError, "preset library changed"):
            hydrate(self.labels(), self.map_path, self.roots, self.assets)

    def test_rejects_an_added_preset_that_changes_class_order(self):
        (self.roots[0] / "Added.equatorpreset").write_bytes(b"added")

        with self.assertRaisesRegex(ValueError, "preset library changed"):
            hydrate(self.labels(), self.map_path, self.roots, self.assets)

    def test_rejects_changed_assets(self):
        path = self.assets / "Samples" / "Asset.roliinstrument"
        path.write_bytes(path.read_bytes() + b"changed")

        with self.assertRaisesRegex(ValueError, "factory asset changed"):
            hydrate(self.labels(), self.map_path, self.roots, self.assets)


if __name__ == "__main__":
    unittest.main()
