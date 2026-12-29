import gzip
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

import numpy as np

import scratch_model as scratch


def contract():
    return scratch.vocabulary()


def row(patch, split="train", plan=0, valid=100):
    values, active = {}, {}
    for output in contract()["outputs"]:
        ident = output["id"]
        if ident in ("Source 1 Enabled", "Filter 1 Enabled"):
            values[ident] = "1"
        elif ident in ("Source 2 Enabled", "Effect 1 Enabled", "Effect 2 Enabled", "Effect 3 Enabled"):
            values[ident] = "0"
        elif ident.startswith("route:enabled:"):
            values[ident] = "0"
        elif ident in ("Source 1 Type", "Filter 1 Type"):
            values[ident] = "0"
        elif ident == "Source 1 Wavetable Asset":
            values[ident] = "sine"
        elif ident == "Source 1 Wavetable Unison":
            values[ident] = "3"
        elif output["kind"] == "continuous" and not ident.startswith(("LFO", "Effect")) and "->" not in ident and ident not in ("Envelope 2 Decay", "Source 2 Level"):
            values[ident] = output["default"]
        if output["kind"] == "topology" or ident in values:
            active[ident] = True
        else:
            active[ident] = False
    return dict(id=f"{patch:06d}-{plan}", patch=patch, patch_id=patch, plan=plan, split=split,
                validated=True, valid=valid, values=values, active=active)


def dataset(root, gzip_labels=False, nested=False):
    root.mkdir()
    data = contract()
    (root / "manifest.json").write_text(json.dumps({
        "version": "prism-scratch-v1", "schema_version": data["schema_version"],
        **{key: data[key] for key in scratch.FEATURE_KEYS},
        "outputs": [{"id": item["id"]} for item in reversed(data["outputs"])]}))
    labels = [row(0, valid=200), row(1, valid=79),
              row(2, "validation", valid=200), row(3, "validation", valid=125)]
    if nested:
        labels = [dict(item, plans=[{"plan": 0}]) for item in labels]
    path = root / ("000000.json.gz" if gzip_labels else "000000.json")
    if gzip_labels:
        with gzip.open(path, "wt") as stream:
            json.dump(labels, stream)
    else:
        path.write_text(json.dumps(labels))
    if gzip_labels:
        (root / "000000.json").write_text(json.dumps(labels))
    valid = np.array([200, 79, 200, 125], dtype=np.int32)
    np.savez(root / "000000.npz",
             features=np.zeros((4, 200, 2, 128), dtype=np.float16), valid=valid,
             patches=np.array([0, 1, 2, 3], dtype=np.int32), plans=np.zeros(4, dtype=np.uint8),
             valid_frames=np.arange(200)[None, :] < valid[:, None])


def replace_archive(root, **updates):
    path = root / "000000.npz"
    with np.load(path) as archive:
        data = {key: archive[key] for key in archive.files}
    data.update(updates)
    np.savez(path, **data)


class ScratchModelTests(unittest.TestCase):
    def test_manifest_uses_schema_ranges_and_explicit_stable_ids(self):
        data = contract()
        self.assertEqual(len(data["outputs"]), 56)
        outputs = {item["id"]: item for item in data["outputs"]}
        self.assertEqual(outputs["Source 1 Coarse"]["min"], -1)
        self.assertEqual(outputs["Amp Envelope Attack"]["max"], 1)
        self.assertEqual(outputs["LFO 1:0->Filter 1:0"]["min"], -2)
        self.assertEqual(scratch.choice_id(outputs["Source 1 Wavetable Unison"]["choices"][2]), "3")
        self.assertEqual(scratch.native_choice(outputs["Source 1 Wavetable Unison"], 2), .5)
        self.assertEqual(scratch.category_index(outputs["Source 1 Wavetable Unison"], "3"), 2)
        for invalid in (1, 1.0, .5, True):
            with self.assertRaisesRegex(ValueError, "unsupported choice"):
                scratch.category_index(outputs["Source 1 Wavetable Unison"], invalid)
        self.assertEqual(scratch.native_choice(outputs["Source 1 Wavetable Unison"], 4), 1)
        self.assertEqual(len(outputs["Filter 1 Type"]["choices"]), 15)
        self.assertEqual(len(data["schema_sha256"]), 64)

    def test_nested_gzip_rows_and_reordered_manifest_ids_align(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root, gzip_labels=True, nested=True)
            rows = scratch.rows(root, contract())
            self.assertEqual([item[2] for item in rows], [200, 79, 200, 125])
            self.assertEqual(rows[0][0]["plan"], 0)
            self.assertEqual(scratch.batch(rows, contract())[1].tolist(), [200, 79, 200, 125])
            self.assertEqual(len(rows), 4)
            self.assertIsInstance(rows[0][1], scratch.Feature)

    def test_dataset_rejects_unknown_choices_ranges_and_patch_split_leaks(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root)
            labels = json.loads((root / "000000.json").read_text())
            labels[0]["values"]["Filter 1 Type"] = "99"
            (root / "000000.json").write_text(json.dumps(labels))
            with self.assertRaisesRegex(ValueError, "unsupported choice"):
                scratch.rows(root, contract())
            labels[0] = row(0, valid=200)
            labels[0]["values"]["Filter 1 Cutoff"] = 2
            (root / "000000.json").write_text(json.dumps(labels))
            with self.assertRaisesRegex(ValueError, "value outside range"):
                scratch.rows(root, contract())
            labels[0] = row(0, valid=200)
            labels[2]["patch"] = 0
            labels[2]["patch_id"] = 0
            labels[2]["plan"] = 1
            labels[2]["id"] = "000000-1"
            replace_archive(root, patches=np.array([0, 1, 0, 3], dtype=np.int32),
                            plans=np.array([0, 0, 1, 0], dtype=np.uint8))
            (root / "000000.json").write_text(json.dumps(labels))
            with self.assertRaisesRegex(ValueError, "patch crosses"):
                scratch.rows(root, contract())

    def test_dataset_rejects_unvalidated_rows_and_shuffled_identities(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root)
            path = root / "000000.json"
            labels = json.loads(path.read_text())
            labels[0]["validated"] = False
            path.write_text(json.dumps(labels))
            with self.assertRaisesRegex(ValueError, "unvalidated"):
                scratch.rows(root, contract())
            labels[0]["validated"] = True
            path.write_text(json.dumps(labels))
            replace_archive(root, patches=np.array([2, 1, 0, 3], dtype=np.int32))
            with self.assertRaisesRegex(ValueError, "patch or plan identity differs"):
                scratch.rows(root, contract())
            replace_archive(root, patches=np.array([0, 1, 2, 3], dtype=np.int32),
                            plans=np.array([1, 0, 0, 0], dtype=np.uint8))
            with self.assertRaisesRegex(ValueError, "patch or plan identity differs"):
                scratch.rows(root, contract())

    def test_dataset_rejects_mismatched_frame_masks(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root)
            path = root / "000000.json"
            labels = json.loads(path.read_text())
            labels[0]["valid"] = 99
            path.write_text(json.dumps(labels))
            with self.assertRaisesRegex(ValueError, "valid frame count differs"):
                scratch.rows(root, contract())
            labels[0]["valid"] = 200
            path.write_text(json.dumps(labels))
            with np.load(root / "000000.npz") as archive:
                masks = archive["valid_frames"]
            masks[0, 100] = False
            replace_archive(root, valid_frames=masks)
            with self.assertRaisesRegex(ValueError, "not a nonempty prefix"):
                scratch.rows(root, contract())
            masks[0, 100] = True
            masks[1, 79] = True
            replace_archive(root, valid_frames=masks)
            with self.assertRaisesRegex(ValueError, "valid_frames differs"):
                scratch.rows(root, contract())

    def test_feature_cache_keeps_only_bounded_shards(self):
        scratch.Feature.cache.clear()
        self.addCleanup(scratch.Feature.cache.clear)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            for index in range(3):
                np.savez(root / f"{index}.npz", features=np.full((1, 2, 2, 2), index))
            for index in range(3):
                self.assertEqual(scratch.Feature(root / f"{index}.npz", 0).get()[0, 0, 0], index)
            self.assertEqual(len(scratch.Feature.cache), 2)
            self.assertNotIn(root / "0.npz", scratch.Feature.cache)

    def test_effect_slot_coverage_reports_untrained_categories(self):
        data = contract()
        item = row(0)
        for slot, kind, field in ((1, "4", "Effect 1 Chorus Dry / Wet"),
                                  (2, "5", "Effect 2 Simple Delay Left Wet"),
                                  (3, "8", "Effect 3 Room Reverb Dry / Wet")):
            for ident, value in ((f"Effect {slot} Enabled", "1"), (f"Effect {slot} Type", kind),
                                 (field, .3)):
                item["active"][ident] = True
                item["values"][ident] = value
        result = scratch.coverage([(item, None, 100)], data)
        self.assertEqual(result["Effect 1 Type"]["choices"]["train"], {"0": 0, "4": 1, "5": 0, "8": 0})
        self.assertEqual(result["Effect 2 Type"]["missing"]["train"], ["0", "4", "8"])
        self.assertEqual(result["Effect 3 Type"]["missing"]["train"], ["0", "4", "5"])
        self.assertEqual(result["Effect 1 Room Reverb Dry / Wet"]["active"]["train"], 0)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_forward_loss_training_and_padding(self):
        import torch
        data = contract()
        model = scratch.model_setup(data)
        examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 79)
                    for i in range(4)]
        features, valid, active, targets = scratch.tensors(scratch.batch(examples, data), "cpu")
        features[0, 80:] = 1000
        with torch.no_grad():
            out = model(features, valid)
            features[0, 80:] = -1000
            changed = model(features, valid)
        for first, second in zip(out, changed):
            torch.testing.assert_close(first, second)
        self.assertEqual(out[0].shape, (4, len(scratch.groups(data)["continuous"])))
        self.assertTrue(((out[0] >= 0) & (out[0] <= 1)).all())
        self.assertEqual(out[3].shape, (4, len(data["outputs"])))
        value = scratch.loss(out, active, targets, data)
        self.assertTrue(torch.isfinite(value))
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            trained = scratch.train(examples, data, folder, epochs=2, batch_size=2)
            self.assertTrue((Path(folder) / "checkpoint.pt").is_file())
            self.assertEqual(len((Path(folder) / "metrics.jsonl").read_text().splitlines()), 2)
            coverage = json.loads((Path(folder) / "coverage.json").read_text())
            self.assertEqual(coverage["Effect 2 Type"]["missing"]["train"], ["0", "4", "5", "8"])
            state = torch.load(Path(folder) / "checkpoint.pt", weights_only=False)
            self.assertEqual(state["contract"]["outputs"][0]["id"], "Source 1 Enabled")
            self.assertIsNotNone(trained)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_resume_matches_uninterrupted_training(self):
        import torch
        data = contract()
        examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 100)
                    for i in range(4)]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            complete = scratch.train(examples, data, root / "complete", epochs=2, batch_size=2, dataset_hash="same")
            scratch.train(examples, data, root / "resumed", epochs=1, batch_size=2, dataset_hash="same")
            resumed = scratch.train(examples, data, root / "resumed", epochs=2, batch_size=2,
                                    resume=True, dataset_hash="same")
            for key, value in complete.state_dict().items():
                torch.testing.assert_close(value, resumed.state_dict()[key])
            self.assertEqual((root / "complete" / "metrics.jsonl").read_text(),
                             (root / "resumed" / "metrics.jsonl").read_text())
            with self.assertRaisesRegex(ValueError, "settings or dataset differ"):
                scratch.train(examples, data, root / "resumed", epochs=2, batch_size=2,
                              resume=True, dataset_hash="other")

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_masked_targets_and_decode_dependencies(self):
        import torch
        data = contract()
        model = scratch.model_setup(data)
        examples = [(row(i), np.zeros((200, 2, 128)), 200) for i in range(2)]
        features, valid, active, targets = scratch.tensors(scratch.batch(examples, data), "cpu")
        out = model(features, valid)
        expected = scratch.loss(out, active, targets, data)
        inactive = next(index for index, output in enumerate(scratch.groups(data)["continuous"])
                         if output["id"] == "Source 2 Level")
        targets["continuous"][0, inactive] = 999
        self.assertEqual(expected, scratch.loss(out, active, targets, data))
        outputs = [tensor[0].detach().numpy() for tensor in out]
        outputs[3][:] = 10
        for index, output in enumerate(data["outputs"]):
            if output["id"] == "Filter 1 Enabled":
                outputs[3][index] = -10
        topology = scratch.groups(data)["topology"]
        offset = sum(len(item["choices"]) for item in topology[:next(
            index for index, item in enumerate(topology) if item["id"] == "Filter 1 Enabled")])
        outputs[2][offset:offset+2] = [10, -10]
        values, active = scratch.decode(*outputs, data)
        self.assertEqual(values["Filter 1 Enabled"], 0)
        self.assertFalse(active["Filter 1 Cutoff"])
        self.assertNotIn("Filter 1 Cutoff", values)
        outputs[0][0] = float("nan")
        with self.assertRaisesRegex(ValueError, "nonfinite"):
            scratch.decode(*outputs, data)

    @unittest.skipUnless(importlib.util.find_spec("torch") and importlib.util.find_spec("onnx") and
                         importlib.util.find_spec("onnxruntime"), "requires PyTorch, ONNX and ONNX Runtime")
    def test_export_and_cpu_onnx_parity(self):
        data = contract()
        examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 100)
                    for i in range(4)]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            scratch.train(examples, data, folder, epochs=1, batch_size=2)
            with patch.object(sys, "argv", ["scratch_model.py", "--output", folder, "--export-only"]):
                scratch.main()
            manifest = json.loads((Path(folder) / "manifest.json").read_text())
            self.assertEqual(manifest["model"]["positions"]["Source 1 Enabled"]["active_index"], 0)
            self.assertEqual(manifest["model"]["positions"]["Source 1 Type"]["kind"], "categorical")
            self.assertEqual(len(manifest["model"]["sha256"]), 64)
            self.assertEqual(manifest["model"]["outputs"]["continuous"], [len(scratch.groups(data)["continuous"])])
            self.assertEqual(manifest["training_coverage"]["Effect 2 Type"]["missing"]["train"],
                             ["0", "4", "5", "8"])


if __name__ == "__main__":
    unittest.main()
