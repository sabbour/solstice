import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from hydrate_labels import hydrate
from local_label_map import current_or_fail, save, verify_privacy


class HydrateLabelsTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(
            prefix="prism-hydrate-", dir=Path(__file__).parent)
        self.root = Path(self.temporary.name)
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
        self.temporary.cleanup()

    def labels(self):
        saved = json.loads(self.map_path.read_text())
        labels_path = self.root / "labels.json"
        labels_path.write_text(json.dumps({
            "classes": len(saved["presets"]) + 1,
            "dataset_binding": saved["binding"],
            "presets": {
                key: {"preset": int(key), "name": None, "sha256": None}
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

        with self.assertRaisesRegex(ValueError, "factory asset library changed"):
            hydrate(self.labels(), self.map_path, self.roots, self.assets)

    def test_rejects_wrong_dataset_binding(self):
        labels_path = self.labels()
        labels = json.loads(labels_path.read_text())
        labels["dataset_binding"] = "wrong"
        labels_path.write_text(json.dumps(labels))

        with self.assertRaisesRegex(ValueError, "labels do not match"):
            hydrate(labels_path, self.map_path, self.roots, self.assets)

    def test_rejects_missing_binding_before_scanning_the_library(self):
        labels_path = self.labels()
        labels = json.loads(labels_path.read_text())
        labels.pop("dataset_binding")
        labels_path.write_text(json.dumps(labels))

        with mock.patch("hydrate_labels.current_or_fail") as scan:
            with self.assertRaisesRegex(ValueError, "labels do not match"):
                hydrate(labels_path, self.map_path, self.roots, self.assets)
        scan.assert_not_called()

    def test_rejects_wrong_roots_for_same_files(self):
        with self.assertRaisesRegex(ValueError, "roots differ"):
            hydrate(self.labels(), self.map_path, list(reversed(self.roots)),
                    self.assets)

    def test_reused_dataset_requires_matching_privacy_binding(self):
        saved = json.loads(self.map_path.read_text())
        current_or_fail(saved, self.roots, self.assets)
        verify_privacy({
            "artifact": "prism-training",
            "binding": saved["binding"],
        }, saved)

        with self.assertRaisesRegex(ValueError, "does not match"):
            verify_privacy({
                "artifact": "prism-training",
                "binding": "wrong",
            }, saved)

    def test_hydrates_noncontiguous_original_class_ids(self):
        saved = json.loads(self.map_path.read_text())
        (self.roots[0] / "Two.equatorpreset").write_bytes(b"two-a")
        save(self.map_path, self.roots, self.assets)
        saved = json.loads(self.map_path.read_text())
        labels_path = self.root / "labels.json"
        labels_path.write_text(json.dumps({
            "classes": 3,
            "dataset_binding": saved["binding"],
            "presets": {"0": {"preset": 0}, "2": {"preset": 2}},
            "assets": {"keep": 0},
        }))

        hydrate(labels_path, self.map_path, self.roots, self.assets)

        labels = json.loads(labels_path.read_text())
        expected = [saved["presets"]["0"], saved["presets"]["2"]]
        self.assertEqual(
            [row["name"] for row in expected],
            [labels["presets"][str(index)]["name"] for index in (0, 2)])

    def test_fails_without_rendered_preset_index(self):
        labels_path = self.labels()
        labels = json.loads(labels_path.read_text())
        next(iter(labels["presets"].values())).pop("preset")
        labels_path.write_text(json.dumps(labels))

        with self.assertRaisesRegex(ValueError, "no rendered preset index"):
            hydrate(labels_path, self.map_path, self.roots, self.assets)

    def test_hydrates_duplicate_class_from_rendered_standard_file(self):
        root = self.root / "presets-duplicates"
        mpe = root / "Pack" / "MPE"
        standard = root / "Pack" / "Standard"
        mpe.mkdir(parents=True)
        standard.mkdir(parents=True)
        (mpe / "Shared.equatorpreset").write_bytes(b"mpe")
        (standard / "Shared.equatorpreset").write_bytes(b"standard")
        map_path = self.root / "duplicate-map.json"
        save(map_path, [root], self.assets)
        saved = json.loads(map_path.read_text())
        labels_path = self.root / "duplicate-labels.json"
        labels_path.write_text(json.dumps({
            "classes": 1,
            "dataset_binding": saved["binding"],
            "presets": {"0": {"preset": 1}},
            "assets": {"keep": 0},
        }))

        hydrate(labels_path, map_path, [root], self.assets)

        hydrated = json.loads(labels_path.read_text())["presets"]["0"]
        self.assertEqual("Shared", hydrated["name"])
        self.assertEqual(
            saved["preset_files"]["1"]["sha256"], hydrated["sha256"])


if __name__ == "__main__":
    unittest.main()
