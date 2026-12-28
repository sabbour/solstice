import json
import importlib.util
import ast
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import numpy as np

from local_label_map import digest, save, record
from hydrate_labels import hydrate
from sanitize_dataset import sanitize, copy_sanitized


def generator_module():
    impl = Path(
        os.environ.get(
            "PRISM_IMPL_FOLDER",
            Path(__file__).resolve().parents[3]))
    path = impl / "tools" / "prism" / "synthesis" / "factory_dataset.py"
    spec = importlib.util.spec_from_file_location("prism_factory_dataset", path)
    module = importlib.util.module_from_spec(spec)
    sys.path.insert(0, str(path.parent))
    try:
        spec.loader.exec_module(module)
    finally:
        sys.path.pop(0)
    return module


def train_module():
    impl = Path(
        os.environ.get(
            "PRISM_IMPL_FOLDER",
            Path(__file__).resolve().parents[3]))
    path = impl / "tools" / "prism" / "synthesis" / "train.py"
    spec = importlib.util.spec_from_file_location("prism_train", path)
    module = importlib.util.module_from_spec(spec)
    sys.path.insert(0, str(path.parent))
    try:
        spec.loader.exec_module(module)
    finally:
        sys.path.pop(0)
    return module


train_available = (
    Path(os.environ.get(
        "PRISM_IMPL_FOLDER",
        Path(__file__).resolve().parents[3])) /
    "tools" / "prism" / "synthesis" / "train.py"
).exists()


def fine_fields():
    return {
        "bands": 128,
        "feature_frames": 200,
        "feature_hop": 960,
        "feature_window": 2048,
    }


class DummyRenderer:
    def close(self):
        pass


class TransferTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(
            prefix="prism-transfer-", dir=Path(__file__).parent)
        self.root = Path(self.temporary.name)

    def tearDown(self):
        self.temporary.cleanup()

    def test_transfers_only_fine_arrays_and_training_metadata(self):
        source = self.root / "source"
        target = self.root / "target"
        source.mkdir()
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        for index in range(10):
            (preset_root / f"{index:02d}.equatorpreset").write_bytes(
                f"preset-{index}".encode())
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        np.savez(
            source / "0000.npz",
            features=np.ones((1, 200, 2, 128), dtype=np.float16),
            grids=np.ones((1, 128), dtype=np.uint8),
            features_other=np.full(
                (1, 200, 2, 128), 2, dtype=np.float16),
            features_combined=np.full(
                (1, 200, 2, 128), 3, dtype=np.float16),
            pooled=np.full((1, 40, 2, 64), 1.25, dtype=np.float16),
            pooled_grids=np.ones((1, 40, 128), dtype=np.uint8),
        )
        row = {
            "preset": 7, "variant": 12, "class_id": 7,
            "notes": [[60, 0.1, 0.5]], "velocity": 90,
            "changes": {"Filter 1 Cutoff": 0.1},
            "asset": [3, "sampler", "private-asset-id", "Private Asset"],
            "audio_sha256": "audio-hash",
            "original_sha256": digest(preset_root / "07.equatorpreset"),
            "preset_name": "Private Preset",
            "replayed": True, "split": "train", "validation": False,
            "controls": [True], "categorical": {"Filter 1 Type": True},
            "choices": {"Filter 1 Type": 1}, "slots": [3],
            "separation": True,
        }
        (source / "0000.json").write_text(json.dumps([row]))
        (source / "manifest.json").write_text(json.dumps({
            "version": "factory-stereo-logmel-64-v2", "seed": 68,
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            "probe_sha256": "private-probe-hash",
            "bands": 64, "feature_hop": 4800, "feature_window": 2400,
            "count": 10, "controls": ["Filter 1 Cutoff"],
            "categorical": {"Filter 1 Type": [0, 1]},
            "class_count": 9, "duplicate_names": 1,
            "dataset_binding": json.loads(map_path.read_text())["binding"],
            **fine_fields(),
        }))
        private_error = (
            r"err: render C:\Users\alice\Factory Library\Presets\Secret.equatorpreset "
            r"asset 3ee2b0a3-a6a4-47ee-a016-7df88c463ee4 operation param"
        )
        (source / "skipped.json").write_text(json.dumps({
            "count": 1,
            "presets": [{
                "preset": 8, "name": "Private Skip",
                "path": r"C:\private\Presets\skip.equatorpreset",
                "original_sha256": "skip-hash", "reason": private_error,
            }],
        }))
        (source / "errors.jsonl").write_text(json.dumps({
            "preset": 9, "variant": 2, "path": r"C:\private\Presets\x",
            "error": private_error,
        }) + "\n")
        (source / "raw.wav").write_bytes(b"RIFF-private-audio")
        (source / "0000.complete.json").write_text(json.dumps({
            "version": "factory-v6", "presets": [7], "clips": 1,
        }))

        sanitize(source, target, label_map=map_path)

        with np.load(target / "0000.npz") as archive:
            self.assertEqual(
                ["features", "grids", "features_other", "features_combined"],
                archive.files)
            self.assertEqual((1, 200, 2, 128), archive["features"].shape)
            self.assertTrue((archive["features_other"] == 2).all())
            self.assertTrue((archive["features_combined"] == 3).all())
        transferred = json.loads((target / "0000.json").read_text())[0]
        for key in ("preset", "variant", "class_id", "notes", "velocity",
                    "changes", "split", "validation", "controls",
                    "categorical", "choices", "slots", "separation"):
            self.assertEqual(row[key], transferred[key])
        self.assertEqual(row["asset"][:2], transferred["asset"][:2])
        self.assertEqual(64, len(transferred["asset"][2]))
        self.assertFalse((target / "raw.wav").exists())
        self.assertFalse((target / "0000.complete.json").exists())
        manifest = json.loads((target / "manifest.json").read_text())
        for private in ("preset_root", "asset_root", "probe_sha256"):
            self.assertNotIn(private, manifest)
        self.assertEqual(
            [{"preset": 8}],
            json.loads((target / "skipped.json").read_text())["presets"])
        self.assertEqual(
            [{"preset": 9, "variant": 2}],
            [json.loads(line) for line in
             (target / "errors.jsonl").read_text().splitlines()])
        self.assertEqual(
            "prism-training",
            json.loads((target / "privacy.json").read_text())["artifact"])
        self.assertEqual(
            {
                "bands": 128,
                "feature_frames": 200,
                "feature_hop": 960,
                "feature_window": 2048,
                "feature_mode": "fine",
            },
            {key: manifest[key] for key in (
                "bands", "feature_frames", "feature_hop",
                "feature_window", "feature_mode")})
        self.assertEqual(
            json.loads(map_path.read_text())["binding"],
            json.loads((target / "privacy.json").read_text())["binding"])
        self.assertEqual(
            json.loads(map_path.read_text())["binding"],
            manifest["dataset_binding"])
        text = "\n".join(
            path.read_text() for path in target.iterdir()
            if path.suffix in (".json", ".jsonl"))
        for private in (
                "Private Preset", "Private Asset", "private-asset-id",
                "preset-hash", "audio-hash", "C:\\private", "private-probe-hash",
                "Private Skip", "skip-hash", "C:\\Users\\alice",
                "3ee2b0a3-a6a4-47ee-a016-7df88c463ee4", "operation param"):
            self.assertNotIn(private, text)

    def test_rejects_preset_changed_after_render(self):
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source = self.root / "source"
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        source.mkdir()
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"rendered A")
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        rendered_hash = digest(preset)
        np.savez(source / "0000.npz", features=np.ones((1, 200, 2, 128)))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0, "original_sha256": rendered_hash,
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            "dataset_binding": json.loads(map_path.read_text())["binding"],
            **fine_fields(),
        }))
        preset.write_bytes(b"changed A")

        with self.assertRaisesRegex(ValueError, "preset library changed"):
            sanitize(source, self.root / "target", label_map=map_path)

    def test_cli_fails_closed_after_rendered_preset_changes(self):
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source = self.root / "source"
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        source.mkdir()
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"rendered A")
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        np.savez(source / "0000.npz", features=np.ones((1, 200, 2, 128)))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0, "original_sha256": digest(preset),
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            "dataset_binding": json.loads(map_path.read_text())["binding"],
            **fine_fields(),
        }))
        preset.write_bytes(b"changed A")

        result = subprocess.run([
            sys.executable,
            Path(__file__).with_name("sanitize_dataset.py"),
            "--source", source, "--target", self.root / "target",
            "--map", map_path,
            "--binding", json.loads(map_path.read_text())["binding"],
        ], capture_output=True, text=True)

        self.assertNotEqual(0, result.returncode)
        self.assertIn("factory preset library changed", result.stderr)

    def test_rejects_wrong_map_for_unchanged_files(self):
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source = self.root / "source"
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        source.mkdir()
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"A")
        render_map = self.root / "render-map.json"
        wrong_map = self.root / "wrong-map.json"
        save(render_map, [preset_root], asset_root)
        save(wrong_map, [preset_root], asset_root)
        record(render_map, source)
        np.savez(source / "0000.npz", features=np.ones((1, 200, 2, 128)))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0, "original_sha256": digest(preset),
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            "dataset_binding": json.loads(render_map.read_text())["binding"],
            **fine_fields(),
        }))

        with self.assertRaisesRegex(
                ValueError, "render binding differs|does not match"):
            sanitize(
                source, self.root / "target", label_map=wrong_map,
                binding=json.loads(render_map.read_text())["binding"])

    def test_rejects_rendered_hash_without_changed_library(self):
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source = self.root / "source"
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        source.mkdir()
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"A")
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        np.savez(source / "0000.npz", features=np.ones((1, 200, 2, 128)))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0, "original_sha256": "other-render",
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            "dataset_binding": json.loads(map_path.read_text())["binding"],
            **fine_fields(),
        }))

        with self.assertRaisesRegex(ValueError, "changed after"):
            sanitize(source, self.root / "target", label_map=map_path)

    @unittest.skipUnless(
        (Path(os.environ.get(
            "PRISM_IMPL_FOLDER",
            Path(__file__).resolve().parents[3])) /
         "tools" / "prism" / "synthesis" / "factory_dataset.py").exists(),
        "requires the repository PRISM generator source")
    def test_periodic_sanitize_and_restart_preserve_generator_manifest(self):
        data = self.root / "data"
        transfer = self.root / "transfer"
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        data.mkdir()
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"A")
        rows = [{
            "preset": 0, "variant": variant, "class_id": 0,
            "original_sha256": digest(preset),
        } for variant in range(72)]
        np.savez(
            data / "0000.npz",
            features=np.ones((72, 200, 2, 128)),
            grids=np.ones((72, 128)),
            pooled=np.ones((72, 40, 2, 64)),
            pooled_grids=np.ones((72, 40, 128)))
        (data / "0000.json").write_text(json.dumps(rows))
        (data / "0000.complete.json").write_text(json.dumps({
            "version": generator_module().VERSION,
            "presets": [0],
            "clips": 72,
        }))
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, data)
        module = generator_module()
        args = SimpleNamespace(
            preset_root=str(preset_root), asset_root=str(asset_root),
            preset_index=[], output=str(data), seed=68,
            shard_start=0, shard_end=1, workers=1, separation_fraction=.5,
            dense_fraction=.85, verify=False, raw_output=None,
        )
        with mock.patch.object(module.lab, "Renderer",
                               return_value=DummyRenderer()):
            module.generate(args)
        original = (data / "manifest.json").read_bytes()
        saved = json.loads(map_path.read_text())

        sanitize(data, transfer, label_map=map_path, binding=saved["binding"])
        self.assertEqual(original, (data / "manifest.json").read_bytes())
        with mock.patch.object(module.lab, "Renderer",
                               return_value=DummyRenderer()):
            module.generate(args)
        self.assertEqual(original, (data / "manifest.json").read_bytes())

    @unittest.skipUnless(
        (Path(os.environ.get(
            "PRISM_IMPL_FOLDER",
            Path(__file__).resolve().parents[3])) /
         "tools" / "prism" / "synthesis" / "factory_dataset.py").exists(),
        "requires the repository PRISM generator source")
    def test_actual_generator_uses_multiple_roots_unchanged(self):
        data = self.root / "data"
        roots = [self.root / "presets-a", self.root / "presets-b"]
        asset_root = self.root / "assets"
        data.mkdir()
        for root, name in zip(roots, ("A", "B")):
            root.mkdir()
            (root / f"{name}.equatorpreset").write_bytes(name.encode())
        (asset_root / "Samples").mkdir(parents=True)
        rows = [{
            "preset": index, "variant": variant, "class_id": index,
            "original_sha256": digest(root / f"{name}.equatorpreset"),
        } for index, (root, name) in enumerate(zip(roots, ("A", "B")))
            for variant in range(72)]
        np.savez(
            data / "0000.npz",
            features=np.ones((144, 200, 2, 128)),
            grids=np.ones((144, 128)),
            pooled=np.ones((144, 40, 2, 64)),
            pooled_grids=np.ones((144, 40, 128)))
        (data / "0000.complete.json").write_text(json.dumps({
            "version": generator_module().VERSION,
            "presets": [0, 1],
            "clips": 144,
        }))
        (data / "0000.json").write_text(json.dumps(rows))
        module = generator_module()
        args = SimpleNamespace(
            preset_root=[str(root) for root in roots],
            asset_root=str(asset_root), preset_index=[], output=str(data),
            seed=68, shard_start=0, shard_end=1, workers=1,
            separation_fraction=.5, dense_fraction=.85, verify=False,
            raw_output=None,
        )
        with mock.patch.object(module.lab, "Renderer",
                               return_value=DummyRenderer()):
            module.generate(args)
        manifest = json.loads((data / "manifest.json").read_text())
        self.assertEqual(
            [str(root) for root in roots],
            ast.literal_eval(manifest["preset_root"]))
        map_path = self.root / "map.json"
        save(map_path, roots, asset_root)
        record(map_path, data)
        self.assertEqual(
            [str(root.resolve()) for root in roots],
            json.loads(map_path.read_text())["preset_roots"])
        saved = json.loads(map_path.read_text())
        sanitize(data, self.root / "transfer",
                 label_map=map_path, binding=saved["binding"])

    def test_sparse_generated_labels_survive_sanitize_and_hydrate(self):
        data = self.root / "data"
        transfer = self.root / "transfer"
        roots = [self.root / "presets-a", self.root / "presets-b"]
        asset_root = self.root / "assets"
        data.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        for root in roots:
            root.mkdir()
        (roots[0] / "A.equatorpreset").write_bytes(b"A")
        (roots[0] / "B.equatorpreset").write_bytes(b"B")
        (roots[1] / "C.equatorpreset").write_bytes(b"C")
        map_path = self.root / "map.json"
        save(map_path, roots, asset_root)
        record(map_path, data)
        saved = json.loads(map_path.read_text())
        rows = []
        for preset_id, root, name in (
                (0, roots[0], "A"),
                (2, roots[1], "C")):
            rows.append({
                "preset": preset_id,
                "class_id": preset_id,
                "variant": 0,
                "original_sha256": digest(
                    root / f"{name}.equatorpreset"),
            })
        np.savez(data / "0000.npz", features=np.ones((2, 200, 2, 128)))
        (data / "0000.json").write_text(json.dumps(rows))
        (data / "manifest.json").write_text(json.dumps({
            "preset_root": [str(root) for root in roots],
            "asset_root": str(asset_root),
            **fine_fields(),
        }))

        sanitize(data, transfer, label_map=map_path,
                 binding=saved["binding"])
        transferred = json.loads(
            (transfer / "0000.json").read_text())
        representatives = {}
        for row in transferred:
            representatives.setdefault(
                str(row.get("class_id", row["preset"])),
                {"preset": row["preset"]})
        labels_path = self.root / "labels.json"
        labels_path.write_text(json.dumps({
            "classes": 3,
            "dataset_binding": saved["binding"],
            "presets": representatives,
            "assets": {"keep": 0},
        }))

        hydrate(labels_path, map_path, roots, asset_root)

        labels = json.loads(labels_path.read_text())["presets"]
        self.assertEqual(
            {"A", "C"},
            {labels["0"]["name"], labels["2"]["name"]})
        self.assertEqual(
            saved["preset_files"]["0"]["sha256"],
            labels["0"]["sha256"])
        self.assertEqual(
            saved["preset_files"]["2"]["sha256"],
            labels["2"]["sha256"])

    @unittest.skipUnless(
        train_available, "requires the repository PRISM training source")
    def test_distinct_stem_features_reach_actual_train_selection(self):
        source = self.root / "source"
        sanitized = self.root / "sanitized"
        upload = self.root / "upload"
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source.mkdir()
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"A")
        np.savez(
            source / "0000.npz",
            features=np.ones((1, 200, 2, 128), dtype=np.float16),
            grids=np.ones((1, 128), dtype=np.uint8),
            features_other=np.full(
                (1, 200, 2, 128), 2, dtype=np.float16),
            features_combined=np.full(
                (1, 200, 2, 128), 3, dtype=np.float16),
            pooled_other=np.full(
                (1, 40, 2, 64), 4, dtype=np.float16),
            pooled_combined=np.full(
                (1, 40, 2, 64), 5, dtype=np.float16))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0, "variant": 0,
            "original_sha256": digest(preset),
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            **fine_fields(),
        }))
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        saved = json.loads(map_path.read_text())

        sanitize(source, sanitized, label_map=map_path,
                 binding=saved["binding"])
        copy_sanitized(sanitized, upload, map_path)

        module = train_module()
        module.Shard.cache.clear()
        other = module.rows(upload, stem_set="other")[0][1].get()
        combined = module.rows(upload, stem_set="combined")[0][1].get()
        np.testing.assert_array_equal(other, 2)
        np.testing.assert_array_equal(combined, 3)
        self.assertFalse(np.array_equal(other, combined))
        with np.load(upload / "0000.npz") as archive:
            self.assertEqual(
                {"features", "grids", "features_other",
                 "features_combined"},
                set(archive.files))

    @unittest.skipUnless(
        train_available, "requires the repository PRISM training source")
    def test_real_asset_round_trips_through_generated_labels(self):
        source = self.root / "source"
        sanitized = self.root / "sanitized"
        upload = self.root / "upload"
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source.mkdir()
        preset_root.mkdir()
        samples = asset_root / "Samples"
        samples.mkdir(parents=True)
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"A")
        raw_identity = "0123456789abcdef0123456789abcdef"
        (samples / "Asset.roliinstrument").write_bytes(
            b"ROLI" + b"\0" * 4 + raw_identity.encode())
        np.savez(
            source / "0000.npz",
            features=np.ones((1, 200, 2, 128)),
            grids=np.ones((1, 128)))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0, "variant": 0,
            "original_sha256": digest(preset),
            "asset": [
                3, "sampler",
                "01234567-89ab-cdef-0123-456789abcdef",
                "Asset",
            ],
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            "count": 1, "controls": [],
            **fine_fields(),
        }))
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        saved = json.loads(map_path.read_text())
        sanitize(source, sanitized, label_map=map_path,
                 binding=saved["binding"])
        copy_sanitized(sanitized, upload, map_path)

        module = train_module()
        module.Shard.cache.clear()
        examples = module.rows(upload)
        classes, presets = module.class_layout(examples, {
            "count": 1,
        })
        asset_ids = {"keep": 0}
        for label, _, _ in examples:
            asset_ids.setdefault(
                module.asset_key(label.get("asset")), len(asset_ids))
        labels_path = self.root / "labels.json"
        labels_path.write_text(json.dumps({
            "classes": classes,
            "dataset_binding": json.loads(
                (upload / "privacy.json").read_text())["binding"],
            "presets": presets,
            "assets": asset_ids,
        }))

        hydrate(labels_path, map_path, [preset_root], asset_root)

        labels = json.loads(labels_path.read_text())
        self.assertEqual("A", labels["presets"]["0"]["name"])
        self.assertEqual(
            digest(preset), labels["presets"]["0"]["sha256"])
        self.assertEqual(
            1,
            labels["assets"][
                "sampler:01234567-89ab-cdef-0123-456789abcdef"])
        self.assertEqual(saved["binding"], labels["dataset_binding"])

    def test_local_record_sanitize_collect_and_run_flow(self):
        source = self.root / "render-out"
        transfer = self.root / "transfer"
        collected = self.root / "collected"
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source.mkdir()
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"A")
        np.savez(source / "0000.npz",
                 features=np.ones((1, 200, 2, 128)))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0,
            "original_sha256": digest(preset),
            "asset": [3, "sampler", "private-asset-id"],
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            **fine_fields(),
        }))
        map_path = self.root / "render-label-map.json"
        save(map_path, [preset_root], asset_root)
        saved = json.loads(map_path.read_text())

        record(map_path, source)
        sanitize(source, transfer, label_map=map_path,
                 binding=saved["binding"])
        collected.mkdir()
        shutil.copy2(map_path, collected / "render-label-map.json")
        shutil.copytree(transfer, collected / "factory-data")

        validate_map = json.loads(
            (collected / "render-label-map.json").read_text())
        self.assertEqual(
            saved["binding"],
            validate_map["binding"])
        self.assertTrue(
            (collected / "factory-data" / "render-binding.json").exists())
        from local_label_map import validate_record
        validate_record(
            collected / "render-label-map.json",
            collected / "factory-data")
        self.assertFalse(any(
            key in json.loads((collected / "factory-data" / "0000.json").read_text())[0]
            for key in ("original_sha256", "preset_name")))
        safe = self.root / "safe-upload"
        copy_sanitized(
            collected / "factory-data", safe,
            collected / "render-label-map.json")
        collected_row = json.loads(
            (collected / "factory-data" / "0000.json").read_text())[0]
        copied_row = json.loads((safe / "0000.json").read_text())[0]
        self.assertEqual(collected_row["asset"], copied_row["asset"])
        with np.load(safe / "0000.npz") as archive:
            self.assertEqual(["features"], archive.files)

        with np.load(collected / "factory-data" / "0000.npz") as archive:
            np.savez(
                collected / "factory-data" / "0000.npz",
                **{key: archive[key] for key in archive.files},
                injected=np.ones((1, 1)))
        with self.assertRaisesRegex(
                ValueError, "unexpected fields"):
            copy_sanitized(
                collected / "factory-data",
                self.root / "unsafe-npz",
                collected / "render-label-map.json")
        (collected / "factory-data" / "0000.npz").unlink()
        np.savez(
            collected / "factory-data" / "0000.npz",
            features=np.ones((1, 200, 2, 128)))

        manifest_path = collected / "factory-data" / "manifest.json"
        manifest = json.loads(manifest_path.read_text())
        manifest["private_path"] = r"C:\private\Presets"
        manifest_path.write_text(json.dumps(manifest))
        with self.assertRaisesRegex(
                ValueError, "manifest contains private or unknown metadata"):
            copy_sanitized(
                collected / "factory-data",
                self.root / "unsafe-manifest",
                collected / "render-label-map.json")
        manifest.pop("private_path")
        manifest_path.write_text(json.dumps(manifest))

        edited = json.loads(
            (collected / "factory-data" / "0000.json").read_text())
        edited[0]["preset_name"] = "Injected Private Name"
        (collected / "factory-data" / "0000.json").write_text(
            json.dumps(edited))
        with self.assertRaisesRegex(ValueError, "private or unknown fields"):
            copy_sanitized(
                collected / "factory-data",
                self.root / "unsafe-row",
                collected / "render-label-map.json")

    def test_restart_rejects_changed_assets_before_overwriting_binding(self):
        from local_label_map import validate_record
        source = self.root / "render-out"
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source.mkdir()
        preset_root.mkdir()
        samples = asset_root / "Samples"
        samples.mkdir(parents=True)
        (preset_root / "A.equatorpreset").write_bytes(b"A")
        asset = samples / "A.roliinstrument"
        asset.write_bytes(
            b"ROLI" + b"\0" * 4
            + b"0123456789abcdef0123456789abcdef")
        map_path = self.root / "render-label-map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        asset.write_bytes(asset.read_bytes() + b"changed")
        current = self.root / "render-label-map.current.json"
        save(current, [preset_root], asset_root)

        with self.assertRaisesRegex(ValueError, "render binding differs"):
            validate_record(current, source)

    def test_rejects_pooled_feature_contract(self):
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source = self.root / "source"
        preset_root.mkdir()
        (asset_root / "Samples").mkdir(parents=True)
        source.mkdir()
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"A")
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        np.savez(source / "0000.npz", pooled=np.ones((1, 40, 2, 64)))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0,
            "original_sha256": digest(preset),
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            "bands": 64, "feature_frames": 40,
            "feature_hop": 4800, "feature_window": 1200,
        }))

        with self.assertRaisesRegex(ValueError, "no fine features"):
            sanitize(source, self.root / "target", label_map=map_path)

    def test_rejects_new_map_after_rendered_asset_changes(self):
        preset_root = self.root / "presets"
        asset_root = self.root / "assets"
        source = self.root / "source"
        preset_root.mkdir()
        samples = asset_root / "Samples"
        samples.mkdir(parents=True)
        source.mkdir()
        preset = preset_root / "A.equatorpreset"
        preset.write_bytes(b"A")
        asset = samples / "A.roliinstrument"
        ident = "0123456789abcdef0123456789abcdef"
        asset.write_bytes(b"ROLI" + b"\0" * 4 + ident.encode())
        map_path = self.root / "map.json"
        save(map_path, [preset_root], asset_root)
        record(map_path, source)
        np.savez(source / "0000.npz",
                 features=np.ones((1, 200, 2, 128)))
        (source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0,
            "original_sha256": digest(preset),
        }]))
        (source / "manifest.json").write_text(json.dumps({
            "preset_root": str(preset_root),
            "asset_root": str(asset_root),
            **fine_fields(),
        }))
        asset.write_bytes(asset.read_bytes() + b"changed")
        save(map_path, [preset_root], asset_root)

        with self.assertRaisesRegex(
                ValueError, "render binding differs|map changed"):
            sanitize(source, self.root / "target", label_map=map_path)


if __name__ == "__main__":
    unittest.main()
