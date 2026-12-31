import gzip
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest
from collections import Counter
from types import ModuleType
from unittest.mock import patch

import numpy as np

import scratch_model as scratch
import scratch_dataset as data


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
            values[ident] = "scratch-morph"
        elif ident == "Source 1 Wavetable Unison":
            values[ident] = "3"
        elif output["kind"] == "continuous" and not ident.startswith(("LFO", "Effect")) and "->" not in ident and ident not in ("Envelope 2 Decay", "Source 2 Level"):
            values[ident] = output["default"]
        if output["kind"] == "topology" or ident in values:
            active[ident] = True
        else:
            active[ident] = False
    return dict(id=f"{patch:06d}-{plan}", patch=patch, patch_id=patch, plan=plan, split=split,
                validated=True, valid=valid, values=values, active=active, audio_peak=.1, audio_note_rms=.05)


def wave_row(patch, family, split="train"):
    item = row(patch, split)
    item["family"] = "wavetable:" + family
    item["values"]["Source 1 Wavetable Asset"] = family
    if family != "scratch-morph":
        item["values"].pop("Source 1 Wavetable Position", None)
        item["active"]["Source 1 Wavetable Position"] = False
    return item


def dataset(root, gzip_labels=False, nested=False):
    root.mkdir()
    data = contract()
    (root / "manifest.json").write_text(json.dumps({
        "version": "scratch-patch-v3", "schema_version": data["schema_version"], "seed": 68,
        "energy_policy": scratch.ENERGY_POLICY,
        **{key: data[key] for key in scratch.FEATURE_KEYS},
        "outputs": [{"id": item["id"]} for item in reversed(data["outputs"])]}))
    labels = [row(0, valid=200), row(1, valid=79),
              row(2, "validation", valid=200), row(3, "validation", valid=125)]
    if nested:
        labels = [dict(item, plans=[{"plan": 0, "audio_peak": item["audio_peak"],
                                     "audio_note_rms": item["audio_note_rms"]}]) for item in labels]
    shard(root, "000000", labels, [200, 79, 200, 125])


def shard(root, prefix, labels, valid):
    (root / "completion").mkdir(exist_ok=True)
    (root / "documents").mkdir(exist_ok=True)
    for path in (root / (prefix + ".json"), root / (prefix + ".json.gz")):
        if path.suffix == ".gz":
            with gzip.open(path, "wt") as stream:
                json.dump(labels, stream)
        else:
            path.write_text(json.dumps(labels))
    with gzip.open(root / "documents" / (prefix + ".json.gz"), "wt") as stream:
        json.dump([{"fixture": True}], stream)
    valid = np.array(valid, dtype=np.int32)
    np.savez(root / (prefix + ".npz"),
             features=np.zeros((len(labels), 200, 2, 128), dtype=np.float16), valid=valid,
             patches=np.array([item["patch"] for item in labels], dtype=np.int32),
             plans=np.array([item.get("plan", 0) for item in labels], dtype=np.uint8),
             valid_frames=np.arange(200)[None, :] < valid[:, None])
    refresh_completion(root, prefix)


def refresh_completion(root, prefix="000000"):
    data = contract()
    files = [prefix + ".json.gz", prefix + ".json", "documents/" + prefix + ".json.gz", prefix + ".npz"]
    marker = root / "completion" / (prefix + ".json")
    if marker.exists():
        record = json.loads(marker.read_text())
        start, end = record["start"], record["end"]
    else:
        start = min(item["patch"] for item in scratch.read_json(root / (prefix + ".json.gz")))
        end = max(item["patch"] for item in scratch.read_json(root / (prefix + ".json.gz"))) + 1
    marker.write_text(json.dumps(dict(version="scratch-patch-v3", mode="render", start=start, end=end,
        seed=68, schema_sha256=data["schema_sha256"],
        feature_contract={key: data[key] for key in scratch.FEATURE_KEYS},
        probe_sha256="a" * 64, files={name: scratch.digest(root / name) for name in files})))


def replace_archive(root, prefix="000000", refresh=True, **updates):
    path = root / (prefix + ".npz")
    with np.load(path) as archive:
        data = {key: archive[key] for key in archive.files}
    data.update(updates)
    np.savez(path, **data)
    if refresh:
        refresh_completion(root, prefix)


def write_labels(root, labels, prefix="000000"):
    (root / (prefix + ".json")).write_text(json.dumps(labels))
    with gzip.open(root / (prefix + ".json.gz"), "wt") as stream:
        json.dump(labels, stream)
    refresh_completion(root, prefix)


class ScratchModelTests(unittest.TestCase):
    def test_stratified_draws_cover_the_pool_before_repeating_each_bin(self):
        examples = []
        for family in data.WAVES:
            for attack in (.01, .1, .2, .3):
                for noise in ("0", "1"):
                    values = {"Amp Envelope Attack": attack, "Source 2 Enabled": noise, "Source 2 Type": "2"}
                    examples.append((dict(split="train", family=family, patch=len(examples), values=values), None, 1))
        threshold, keys = scratch.training_strata(examples)
        self.assertLess(threshold, .1)
        order = [list(range(len(keys)))]
        queues = {}
        batches = [batch for epoch in range(2)
                   for batch in scratch.stratified_batches(keys, queues, order, 8, 6, 68 + epoch)]
        draws = [i for batch in batches for i in batch]
        self.assertEqual(Counter(keys[i] for i in draws), {key: 4 for key in keys})
        self.assertEqual(set(draws), set(order[0]))
        self.assertEqual(batches[:6], list(scratch.stratified_batches(keys, {}, order, 8, 6, 68)))
        examples[0][0]["split"] = "validation"
        with self.assertRaisesRegex(ValueError, "training rows only"):
            scratch.training_strata(examples)

    def test_stratified_sampler_shortens_batches_without_dropping_updates(self):
        keys = list(map(str, range(24))) * 2
        batches = list(scratch.stratified_batches(keys, {}, [list(range(47))], 8, 6, 68))
        self.assertEqual(len(batches), 6)
        self.assertTrue(all(0 < len(batch) <= 8 for batch in batches))
        self.assertEqual(sorted(keys[i] for batch in batches for i in batch), sorted(set(keys)))

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_compact_model_keeps_frequency_position_and_ignores_padding(self):
        import torch
        net = scratch.model_setup(contract(), compact=True)
        features = torch.zeros((3, 200, 2, 128))
        features[:2, :30, 0, 12] = 1
        features[1, 30:] = 500
        features[2, :30, 0, 92] = 1
        with torch.no_grad():
            _, logits, _, _ = net(features, torch.tensor([30, 30, 30]))
        torch.testing.assert_close(logits[0], logits[1])
        self.assertFalse(torch.allclose(logits[0], logits[2]))

    def test_direct_trainer_rejects_evaluation_rows_and_reserved_ids(self):
        for change in ({"split": "evaluation"}, {"split": "unexpected"},
                       {"patch": 600000}, {"patch": 601000}, {"purpose": "evaluation-only"}):
            with self.subTest(change=change), tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
                item = row(0) | change
                output = Path(folder) / "training"
                with self.assertRaisesRegex(ValueError, "evaluation-only|invalid scratch training split"):
                    scratch.train([(item, None, 100)], contract(), output)
                self.assertFalse(output.exists())
        with self.assertRaisesRegex(ValueError, "evaluation-only"):
            scratch.compatible(data.manifest(68, .1, holdout=data.HOLDOUT_VERSION), contract())
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root)
            manifest = scratch.read_json(root / "manifest.json")
            manifest["holdout"] = data.HOLDOUT
            (root / "manifest.json").write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "evaluation-only"):
                scratch.rows(root, contract())

    def test_streamed_family_mixed_rejects_holdout_before_cache_changes(self):
        class Store:
            capacity = 3
        store = Store()
        previous = scratch.Feature.capacity
        item = row(600000) | {"split": "evaluation"}
        examples = [(item, scratch.Feature(Path("006000.npz"), 0, store), 100)]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            output = Path(folder) / "training"
            with patch.object(scratch, "_train") as train:
                with self.assertRaisesRegex(ValueError, "evaluation-only"):
                    scratch.train(examples, contract(), output, family_mixed=True)
                train.assert_not_called()
            self.assertFalse(output.exists())
        self.assertEqual(scratch.Feature.capacity, previous)
        self.assertEqual(store.capacity, 3)

    def test_manifest_uses_schema_ranges_and_explicit_stable_ids(self):
        data = contract()
        self.assertEqual(len(data["outputs"]), 58)
        outputs = {item["id"]: item for item in data["outputs"]}
        self.assertEqual(data["outputs"][12]["id"], "Source 1 Wavetable Position")
        self.assertEqual(data["outputs"][13]["id"], "Filter 1 Drive")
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
        for ident in ("Source 1 Wavetable Position", "Filter 1 Drive"):
            self.assertEqual((outputs[ident]["min"], outputs[ident]["max"], outputs[ident]["default"]), (0, 1, 0))
        self.assertIn("scratch-morph", outputs["Source 1 Wavetable Asset"]["choices"])
        self.assertEqual(outputs["Source 1 Wavetable Position"]["depends_on"][1]["choices"], ["scratch-morph"])
        self.assertEqual(outputs["Filter 1 Drive"]["depends_on"][1]["choices"], ["0", "1", "4", "5", "13", "14"])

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
            write_labels(root, labels)
            with self.assertRaisesRegex(ValueError, "unsupported choice"):
                scratch.rows(root, contract())
            labels[0] = row(0, valid=200)
            labels[0]["values"]["Filter 1 Cutoff"] = 2
            write_labels(root, labels)
            with self.assertRaisesRegex(ValueError, "value outside range"):
                scratch.rows(root, contract())
            labels[0] = row(0, valid=200)
            labels[2]["patch"] = 0
            labels[2]["patch_id"] = 0
            labels[2]["plan"] = 1
            labels[2]["id"] = "000000-1"
            replace_archive(root, patches=np.array([0, 1, 0, 3], dtype=np.int32),
                            plans=np.array([0, 0, 1, 0], dtype=np.uint8))
            write_labels(root, labels)
            with self.assertRaisesRegex(ValueError, "patch crosses"):
                scratch.rows(root, contract())

    def test_old_dataset_vocabulary_is_rejected(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root)
            manifest = scratch.read_json(root / "manifest.json")
            manifest["version"] = "scratch-patch-v1"
            manifest["outputs"] = [item for item in manifest["outputs"] if item["id"] not in (
                "Source 1 Wavetable Position", "Filter 1 Drive")]
            (root / "manifest.json").write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "output IDs differ"):
                scratch.rows(root, contract())

    def test_loader_rejects_legacy_energy_policy_and_unmeasured_rows(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root)
            manifest = scratch.read_json(root / "manifest.json")
            manifest.pop("energy_policy")
            (root / "manifest.json").write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "legacy or incompatible scratch energy policy; use a new output folder"):
                scratch.rows(root, contract())
            manifest["energy_policy"] = dict(scratch.ENERGY_POLICY)
            manifest["version"] = "scratch-patch-v2"
            (root / "manifest.json").write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "legacy or incompatible scratch dataset version; use a new output folder"):
                scratch.rows(root, contract())
            manifest["version"] = scratch.DATASET_VERSION
            (root / "manifest.json").write_text(json.dumps(manifest))
            labels = scratch.read_json(root / "000000.json")
            labels[0].pop("audio_note_rms")
            write_labels(root, labels)
            with self.assertRaisesRegex(ValueError, "missing or invalid audio_note_rms.*use a new output folder"):
                scratch.rows(root, contract())
            labels[0]["audio_note_rms"] = 1e-5
            write_labels(root, labels)
            with self.assertRaisesRegex(ValueError, "energy gate failed.*use a new output folder"):
                scratch.rows(root, contract())
            labels[0]["audio_note_rms"] = .05
            write_labels(root, labels)
            self.assertEqual(len(scratch.rows(root, contract())), 4)

    def test_nested_loader_rejects_missing_plan_energy(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root, nested=True)
            labels = scratch.read_json(root / "000000.json")
            labels[0]["plans"][0].pop("audio_peak")
            write_labels(root, labels)
            with self.assertRaisesRegex(ValueError, "missing or invalid audio_peak.*use a new output folder"):
                scratch.rows(root, contract())

    def test_dataset_rejects_unvalidated_rows_and_shuffled_identities(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root)
            path = root / "000000.json"
            labels = json.loads(path.read_text())
            labels[0]["validated"] = False
            write_labels(root, labels)
            with self.assertRaisesRegex(ValueError, "unvalidated"):
                scratch.rows(root, contract())
            labels[0]["validated"] = True
            write_labels(root, labels)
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
            write_labels(root, labels)
            with self.assertRaisesRegex(ValueError, "valid frame count differs"):
                scratch.rows(root, contract())
            labels[0]["valid"] = 200
            write_labels(root, labels)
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

    def test_interrupted_shards_require_valid_completion_and_file_hashes(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder) / "dataset"
            dataset(root)
            marker = root / "completion" / "000000.json"
            record = json.loads(marker.read_text())
            marker.unlink()
            with self.assertRaisesRegex(ValueError, "missing shard completion"):
                scratch.rows(root, contract())
            marker.write_text(json.dumps(dict(record, mode="plans")))
            with self.assertRaisesRegex(ValueError, "not native rendered"):
                scratch.rows(root, contract())
            marker.write_text(json.dumps(record))
            replace_archive(root, refresh=False, features=np.ones((4, 200, 2, 128), dtype=np.float16))
            with self.assertRaisesRegex(ValueError, "shard file hash differs"):
                scratch.rows(root, contract())
            refresh_completion(root)
            self.assertEqual(len(scratch.rows(root, contract())), 4)
            record = json.loads(marker.read_text())
            record["files"]["000000.npz"] = "0" * 64
            marker.write_text(json.dumps(record))
            with self.assertRaisesRegex(ValueError, "shard file hash differs"):
                scratch.rows(root, contract())
            refresh_completion(root)
            (root / "documents" / "000001.json.gz").write_bytes(b"unfinished")
            with self.assertRaisesRegex(ValueError, "missing shard completion: 000001"):
                scratch.rows(root, contract())

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_shuffled_rows_keep_each_shard_contiguous(self):
        import torch
        scratch.Feature.cache.clear()
        self.addCleanup(scratch.Feature.cache.clear)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            examples = []
            for index in range(3):
                path = root / f"{index}.npz"
                np.savez(path, features=np.full((4, 2, 2, 2), index))
                examples.extend((row(index), scratch.Feature(path, j), 100) for j in range(4))
            order = scratch.training_order(examples, torch.Generator().manual_seed(68))
            again = scratch.training_order(examples, torch.Generator().manual_seed(68))
            self.assertEqual(order, again)
            self.assertEqual(len(order), 3)
            for group in order:
                self.assertEqual(len({examples[index][1].path for index in group}), 1)
            with patch.object(scratch.np, "load", wraps=np.load) as load:
                for group in order:
                    for index in group:
                        examples[index][1].get()
                self.assertEqual(load.call_count, 3)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_family_mixed_keeps_selected_rows_batch_sizes_and_validation(self):
        import torch
        examples = []
        for shard, count in enumerate((5, 7, 6)):
            path = Path(f"{shard}.npz")
            for index in range(count):
                ident = len(examples)
                family = ("sine", "triangle", "pulse")[ident % 3]
                examples.append((wave_row(ident, family), scratch.Feature(path, index), 100))
        examples.append((wave_row(99, "pulse", "validation"), np.zeros((200, 2, 128)), 100))
        training = examples[:-1]
        def orders(seed, steps=None):
            generator = torch.Generator().manual_seed(seed)
            order = scratch.training_order(training, generator)
            plain = [indices[start:start+4] for indices in order for start in range(0, len(indices), 4)]
            if steps is not None:
                plain = plain[:steps]
            state = generator.get_state().clone()
            mixed = scratch.family_mixed_batches(training, order, generator, 4, steps)
            self.assertTrue(torch.equal(generator.get_state(), state))
            return plain, mixed
        plain, mixed = orders(68)
        self.assertEqual(mixed, orders(68)[1])
        self.assertNotEqual(mixed, orders(69)[1])
        self.assertEqual(Counter(index for batch in mixed for index in batch),
                         Counter(index for batch in plain for index in batch))
        self.assertEqual([len(batch) for batch in mixed], [len(batch) for batch in plain])
        self.assertTrue(all(len({scratch.training_family(training[i][0]) for i in batch}) >= 2
                            for batch in mixed if len(batch) >= 2))
        for steps in (1, 2, 4):
            plain, mixed = orders(68, steps)
            self.assertEqual(len(mixed), steps)
            self.assertEqual([len(batch) for batch in mixed], [len(batch) for batch in plain])
            self.assertEqual(Counter(index for batch in mixed for index in batch),
                             Counter(index for batch in plain for index in batch))
            self.assertNotIn(len(training), [index for batch in mixed for index in batch])
        single = [training[i] for i in range(len(training)) if i % 3 == 0]
        order = scratch.training_order(single, torch.Generator().manual_seed(68))
        self.assertEqual(scratch.family_mixed_batches(single, order, torch.Generator().manual_seed(68), 4),
                         [indices[start:start+4] for indices in order for start in range(0, len(indices), 4)])
        item = wave_row(100, "sine")
        item.pop("family")
        self.assertEqual(scratch.training_family(item), "wavetable:sine")
        item["values"].pop("Source 1 Wavetable Asset")
        with self.assertRaisesRegex(ValueError, "requires a training row family"):
            scratch.training_family(item)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_family_mixed_training_preserves_default_selection_and_validator(self):
        import torch
        data = contract()
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            examples = []
            for index in range(12):
                split = "validation" if index in (10, 11) else "train"
                family = ("sine", "triangle", "pulse")[index % 3]
                feature = np.zeros((200, 2, 128))
                examples.append((wave_row(index, family, split), feature, 100))
            def run(name, mixed):
                batches = {"train": [], "validation": []}
                original = scratch.batch
                def capture(rows, contract):
                    split = "train" if torch.is_grad_enabled() else "validation"
                    batches[split].append([row["patch"] for row, _, _ in rows])
                    return original(rows, contract)
                with patch.object(scratch, "batch", side_effect=capture):
                    scratch.train(examples, data, root / name, epochs=1, batch_size=3, max_steps=2,
                                  **({"family_mixed": True} if mixed else {}))
                return batches
            plain, mixed = run("plain", False), run("mixed", True)
            self.assertEqual(mixed["validation"], plain["validation"])
            self.assertEqual(mixed["validation"], [[10, 11]])
            self.assertEqual([len(batch) for batch in mixed["train"]], [len(batch) for batch in plain["train"]])
            self.assertEqual(Counter(i for batch in mixed["train"] for i in batch),
                             Counter(i for batch in plain["train"] for i in batch))
            self.assertEqual(mixed["train"], run("again", True)["train"])
            self.assertTrue(all(len({examples[i][0]["family"] for i in batch}) > 1
                                for batch in mixed["train"]))
            state = scratch.load_checkpoint(root / "mixed" / "checkpoint.pt", data)
            self.assertTrue(state["settings"]["family_mixed"])
            self.assertNotIn("family_mixed", scratch.load_checkpoint(root / "plain" / "checkpoint.pt", data)["settings"])
            with self.assertRaisesRegex(ValueError, "family-mixed does not support resume"):
                scratch.train(examples, data, root / "mixed", resume=True)
            with self.assertRaisesRegex(ValueError, "family-mixed does not support resume"):
                scratch.train(examples, data, root / "mixed", resume=True, family_mixed=True)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_streamed_family_mixed_matches_local_schedule_and_bounds_shard_fetches(self):
        import torch
        data = contract()
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        scratch.Feature.cache.clear()
        self.addCleanup(scratch.Feature.cache.clear)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            class Store:
                capacity = 2
                def __init__(self):
                    self.calls = []
                    self.transfer = {"shards": {}}
                def get(self, path):
                    self.calls.append(path.name)
                    return path
            store = Store()
            labels = []
            for shard in range(4):
                path = root / f"{shard:06d}.npz"
                items = [wave_row(shard * 5 + index, ("sine", "triangle", "pulse")[index % 3])
                         for index in range(4)]
                items.append(wave_row(shard * 5 + 4, "pulse", "validation"))
                labels.append((path, items))
                np.savez(path, features=np.zeros((5, 200, 2, 128), dtype=np.float16))
                store.transfer["shards"][path.stem] = {"feature_shape": [5, 200, 2, 128]}
            def examples(streamed):
                return [(item, scratch.Feature(path, index, store if streamed else None), 100)
                        for path, items in labels for index, item in enumerate(items)]
            def run(name, streamed):
                scratch.Feature.cache.clear()
                batches = []
                original = scratch.batch
                def capture(rows, contract):
                    if torch.is_grad_enabled():
                        batches.append([item["patch"] for item, _, _ in rows])
                    return original(rows, contract)
                with patch.object(scratch, "batch", side_effect=capture):
                    trained = scratch.train(examples(streamed), data, root / name, epochs=1, batch_size=4,
                                            max_steps=4, family_mixed=True)
                return trained, batches
            local, local_batches = run("local", False)
            streamed, streamed_batches = run("streamed", True)
            self.assertEqual(streamed_batches, local_batches)
            self.assertEqual(Counter(i for batch in streamed_batches for i in batch),
                             Counter(i for batch in local_batches for i in batch))
            for key, value in local.state_dict().items():
                torch.testing.assert_close(value, streamed.state_dict()[key])
            self.assertEqual((root / "local" / "metrics.jsonl").read_bytes(),
                             (root / "streamed" / "metrics.jsonl").read_bytes())
            self.assertEqual((root / "local" / "coverage.json").read_bytes(),
                             (root / "streamed" / "coverage.json").read_bytes())
            self.assertEqual(sorted(store.calls), [f"{shard:06d}.npz" for shard in range(4)])
            self.assertEqual(store.capacity, 2)
            self.assertEqual(scratch.Feature.capacity, 2)
            self.assertLessEqual(len(scratch.Feature.cache), 2)

    def test_mixed_stream_cache_restores_and_trims_after_failure(self):
        class Store:
            capacity = 3
        store = Store()
        scratch.Feature.cache.clear()
        self.addCleanup(scratch.Feature.cache.clear)
        examples = [(row(0), scratch.Feature(Path("000000.npz"), 0, store), 100)]
        def fail(*args):
            self.assertEqual(scratch.Feature.capacity, 12)
            self.assertEqual(store.capacity, 12)
            for index in range(4):
                scratch.Feature.cache[Path(f"{index}.npz")] = index
            raise RuntimeError("training failed")
        with patch.object(scratch, "_train", side_effect=fail):
            with self.assertRaisesRegex(RuntimeError, "training failed"):
                scratch.train(examples, contract(), Path("unused"), family_mixed=True)
        self.assertEqual(scratch.Feature.capacity, 2)
        self.assertEqual(store.capacity, 3)
        self.assertEqual(list(scratch.Feature.cache.values()), [2, 3])

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_family_mixed_keeps_default_rows_across_epochs_and_capped_partial_epoch(self):
        import torch
        data = contract()
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            examples = []
            for shard, (count, families) in enumerate(((5, ("sine", "triangle")),
                                                        (7, ("sine", "triangle")),
                                                        (6, ("pulse",)))):
                path = root / f"{shard}.npz"
                np.savez(path, features=np.zeros((count, 200, 2, 128), dtype=np.float16))
                for index in range(count):
                    ident = len(examples)
                    examples.append((wave_row(ident, families[index % len(families)]),
                                     scratch.Feature(path, index), 100))
            examples.append((wave_row(99, "pulse", "validation"), np.zeros((200, 2, 128)), 100))
            def run(name, mixed):
                batches = {"train": [], "validation": []}
                original = scratch.batch
                def capture(rows, contract):
                    split = "train" if torch.is_grad_enabled() else "validation"
                    batches[split].append([row["patch"] for row, _, _ in rows])
                    return original(rows, contract)
                with patch.object(scratch, "batch", side_effect=capture):
                    scratch.train(examples, data, root / name, epochs=3, batch_size=4, max_steps=8,
                                  **({"family_mixed": True} if mixed else {}))
                records = [json.loads(line) for line in (root / name / "metrics.jsonl").read_text().splitlines()]
                self.assertEqual([(item["epoch_steps"], item["train_examples"]) for item in records],
                                 [(6, 18), (2, 5)])
                self.assertEqual(records[-1]["optimizer_steps"], 8)
                return batches
            plain, mixed = run("plain", False), run("mixed", True)
            self.assertEqual(mixed["validation"], plain["validation"])
            self.assertEqual(mixed["validation"], [[99], [99]])
            self.assertEqual([len(batch) for batch in mixed["train"]], [len(batch) for batch in plain["train"]])
            for start, end in ((0, 6), (6, 8)):
                plain_rows = [ident for batch in plain["train"][start:end] for ident in batch]
                mixed_rows = [ident for batch in mixed["train"][start:end] for ident in batch]
                self.assertEqual(Counter(mixed_rows), Counter(plain_rows))
            self.assertEqual(mixed["train"], run("again", True)["train"])

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_pulse_cap_keeps_whole_patches_and_frozen_validation(self):
        import torch
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        features = np.zeros((200, 2, 128), dtype=np.float32)
        families = ("sine", "triangle", "square", "sawtooth", "scratch-morph", "pulse", "pulse", "pulse")
        examples = [(dict(wave_row(ident, family), plan=plan), features, 100)
                    for ident, family in enumerate(families) for plan in range(3)]
        examples.append((wave_row(99, "pulse", "validation"), features, 100))
        seen = {"train": [], "validation": []}
        original = scratch.batch

        def capture(rows, contract):
            for sample, _, _ in rows:
                seen[sample["split"]].append((sample["patch"], sample["plan"]))
            return original(rows, contract)

        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            output = Path(folder) / "trial"
            with patch.object(scratch, "batch", side_effect=capture):
                scratch.train(examples, contract(), output, batch_size=4, max_steps=5, cap_pulse=True)
            stats = json.loads((output / "metrics.jsonl").read_text())
        self.assertEqual(seen["validation"], [(99, 0)])
        self.assertEqual(sorted((ident, plan) for ident, plan in seen["train"] if ident < 5),
                         [(ident, plan) for ident in range(5) for plan in range(3)])
        kept_pulse = [(ident, plan) for ident, plan in seen["train"] if ident >= 5]
        self.assertEqual(len({ident for ident, _ in kept_pulse}), 1)
        self.assertEqual(sorted(plan for _, plan in kept_pulse), [0, 1, 2])
        self.assertEqual(stats["optimizer_steps"], 5)
        self.assertEqual(stats["train_family_examples"], {"wavetable:" + family: 3 for family in set(families)})

    def test_pulse_v1_control_substitutes_whole_v1_patches_by_plan(self):
        baseline = [(dict(patch=ident, plan=plan, family="wavetable:" + family), None, 100)
                    for ident, family in enumerate(("sine", "triangle", "square", "sawtooth", "scratch-morph"))
                    for plan in range(3)]
        v1 = [(dict(patch=ident, plan=plan, family="wavetable:pulse"), object(), 100)
              for ident in range(500000, 501200) for plan in range(3)]
        schedule, control = scratch.pulse_v1_control_rows(baseline + v1, 68)
        self.assertEqual(schedule[:15], baseline)
        self.assertEqual(control[:15], baseline)
        self.assertEqual(len(schedule), len(control))
        self.assertEqual(len(control), 18)
        reference, source = schedule[15:], control[15:]
        self.assertEqual(len({row["patch"] for row, _, _ in reference}), 1)
        self.assertEqual(len({row["patch"] for row, _, _ in source}), 1)
        for slot, sample in zip(reference, source):
            self.assertGreaterEqual(slot[0]["patch"], 510000)
            self.assertLess(sample[0]["patch"], 501200)
            self.assertEqual(slot[0]["plan"], sample[0]["plan"])
            self.assertIs(sample, v1[(sample[0]["patch"] - 500000) * 3 + sample[0]["plan"]])
        with self.assertRaisesRegex(ValueError, "requires all 1,200"):
            scratch.pulse_v1_control_rows(baseline + v1[:-1], 68)

    def test_cloud_bundle_blocks_holdout_without_dataset_generator(self):
        with patch.dict(sys.modules, {"scratch_dataset": None}):
            scratch.evaluation_only({"patch": 510000})
            for part in ("pilot", "acceptance"):
                with self.assertRaisesRegex(ValueError, "evaluation-only"):
                    scratch.evaluation_only({"patch": data.HOLDOUT[part][0]})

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
            scratch.Feature.capacity = 3
            for index in range(3):
                scratch.Feature.remember(root / f"{index}.npz", np.zeros((1, 2, 2, 2)))
            scratch.Feature.capacity = 2
            scratch.Feature.remember(root / "2.npz", np.zeros((1, 2, 2, 2)))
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

    def test_initial_wavetable_position_and_filter_drive_decode_with_dependencies(self):
        data = contract()
        groups = scratch.groups(data)
        outputs = [np.full(len(groups["continuous"]), .5),
                   np.zeros(sum(len(item["choices"]) for item in groups["categorical"])),
                   np.zeros(sum(len(item["choices"]) for item in groups["topology"])),
                   np.full(len(data["outputs"]), 10)]
        position = next(i for i, item in enumerate(data["outputs"]) if item["id"] == "Source 1 Wavetable Position")
        outputs[3][position] = -10
        continuous = scratch.groups(data)["continuous"]
        for ident in ("Source 1 Wavetable Position", "Filter 1 Drive"):
            outputs[0][next(i for i, item in enumerate(continuous) if item["id"] == ident)] = .75
        categorical = scratch.groups(data)["categorical"]
        source_offset = sum(len(item["choices"]) for item in categorical[:next(
            i for i, item in enumerate(categorical) if item["id"] == "Source 1 Type")])
        outputs[1][source_offset:source_offset+2] = [10, -10]
        asset_offset = sum(len(item["choices"]) for item in categorical[:next(
            i for i, item in enumerate(categorical) if item["id"] == "Source 1 Wavetable Asset")])
        outputs[1][asset_offset:asset_offset+6] = [-10, -10, -10, -10, -10, 10]
        filter_type_offset = sum(len(item["choices"]) for item in categorical[:next(
            i for i, item in enumerate(categorical) if item["id"] == "Filter 1 Type")])
        outputs[1][filter_type_offset:filter_type_offset+15] = -10
        outputs[1][filter_type_offset] = 10
        topology = scratch.groups(data)["topology"]
        source_enabled_offset = sum(len(item["choices"]) for item in topology[:next(
            i for i, item in enumerate(topology) if item["id"] == "Source 1 Enabled")])
        outputs[2][source_enabled_offset:source_enabled_offset+2] = [-10, 10]
        filter_offset = sum(len(item["choices"]) for item in topology[:next(
            i for i, item in enumerate(topology) if item["id"] == "Filter 1 Enabled")])
        outputs[2][filter_offset:filter_offset+2] = [-10, 10]
        values, masks = scratch.decode(*outputs, data)
        self.assertTrue(masks["Source 1 Wavetable Position"])
        self.assertTrue(masks["Filter 1 Drive"])
        self.assertEqual(values["Source 1 Wavetable Position"], .75)
        self.assertEqual(values["Filter 1 Drive"], .75)
        outputs[3][position] = 10
        outputs[1][asset_offset:asset_offset+6] = [10, -10, -10, -10, -10, -10]
        outputs[1][filter_type_offset] = -10
        outputs[1][filter_type_offset+2] = 10
        values, masks = scratch.decode(*outputs, data)
        self.assertFalse(masks["Source 1 Wavetable Position"])
        self.assertFalse(masks["Filter 1 Drive"])
        outputs[1][asset_offset:asset_offset+6] = [-10, -10, -10, -10, -10, 10]
        outputs[1][filter_type_offset+2] = -10
        outputs[1][filter_type_offset+13] = 10
        self.assertTrue(scratch.decode(*outputs, data)[1]["Filter 1 Drive"])
        outputs[1][source_offset:source_offset+2] = [-10, 10]
        outputs[2][filter_offset:filter_offset+2] = [10, -10]
        values, masks = scratch.decode(*outputs, data)
        self.assertFalse(masks["Source 1 Wavetable Position"])
        self.assertFalse(masks["Filter 1 Drive"])
        self.assertNotIn("Source 1 Wavetable Position", values)
        self.assertNotIn("Filter 1 Drive", values)
        item = row(0)
        item["values"]["Source 1 Wavetable Asset"] = "sine"
        with self.assertRaisesRegex(ValueError, "violates dependency"):
            scratch.values_for(item, data)
        item = row(0)
        item["values"]["Filter 1 Type"] = "2"
        with self.assertRaisesRegex(ValueError, "violates dependency"):
            scratch.values_for(item, data)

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
            self.assertEqual(state["contract"]["outputs"][0]["id"], "Source 1 Wavetable Asset")
            self.assertIsNotNone(trained)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_large_pilot_checkpoint_preserves_masked_predictions(self):
        import torch
        data = contract()
        examples = [(row(i, split), np.ones((200, 2, 128)), 79)
                    for i, split in enumerate(("train", "validation"))]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            trained = scratch.train(examples, data, folder, large=True, max_steps=1)
            state = scratch.load_checkpoint(Path(folder) / "checkpoint.pt", data)
            restored = scratch.model_setup(data, state["settings"]["large"])
            restored.load_state_dict(state["model"])
        features, valid, *_ = scratch.tensors(scratch.batch(examples, data), "cpu")
        with torch.no_grad():
            expected = trained(features, valid)
            features[:, 79:] = 1000
            actual = restored(features, valid)
        for first, second in zip(expected, actual):
            torch.testing.assert_close(first, second)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_resume_matches_uninterrupted_training(self):
        import torch
        data = contract()
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            examples = []
            for shard_index in range(2):
                path = root / f"{shard_index}.npz"
                np.savez(path, features=np.zeros((2, 200, 2, 128), dtype=np.float16))
                for index in range(2):
                    patch = shard_index * 2 + index
                    examples.append((row(patch, "train" if index == 0 else "validation"),
                                     scratch.Feature(path, index), 100))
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
    def test_step_budget_gives_unequal_inputs_equal_updates_and_partial_epoch_loss(self):
        import torch
        data = contract()
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        def examples(train):
            return [(row(i, "train" if i < train else "validation"), np.zeros((200, 2, 128)), 100)
                    for i in range(train + 1)]
        def metrics(output):
            return [json.loads(line) for line in (output / "metrics.jsonl").read_text().splitlines()]
        def run(source, output, **options):
            losses = []
            original = scratch.loss
            def capture(outputs, active, targets, contract):
                value = original(outputs, active, targets, contract)
                if torch.is_grad_enabled():
                    losses.append((len(active), float(value.detach())))
                return value
            with patch.object(scratch, "loss", side_effect=capture):
                trained = scratch.train(source, data, output, epochs=4, batch_size=2, **options)
            return trained, losses
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            for name, count, sizes in (("base", 4, [2, 2, 2, 2, 2]), ("pulse", 7, [2, 2, 2, 1, 2])):
                with self.subTest(name=name):
                    source = examples(count)
                    trained, losses = run(source, root / name, max_steps=5)
                    again, repeated = run(source, root / (name + "-again"), max_steps=5)
                    for key, value in trained.state_dict().items():
                        torch.testing.assert_close(value, again.state_dict()[key])
                    self.assertEqual(losses, repeated)
                    self.assertEqual([size for size, _ in losses], sizes)
                    records = metrics(root / name)
                    self.assertEqual(records, metrics(root / (name + "-again")))
                    self.assertEqual(records[-1]["optimizer_steps"], 5)
                    self.assertEqual(sum(record["epoch_steps"] for record in records), 5)
                    self.assertEqual([record["train_examples"] for record in records],
                                     [4, 4, 2] if name == "base" else [7, 2])
                    offset = 0
                    for record in records:
                        batches = losses[offset:offset+record["epoch_steps"]]
                        offset += record["epoch_steps"]
                        self.assertEqual(sum(size for size, _ in batches), record["train_examples"])
                        self.assertAlmostEqual(record["train_loss"],
                                               sum(size * value for size, value in batches) / record["train_examples"])
                    state = scratch.load_checkpoint(root / name / "checkpoint.pt", data)
                    self.assertEqual(state["optimizer_steps"], 5)
                    self.assertEqual(state["settings"]["max_steps"], 5)
            exact, _ = run(examples(4), root / "exact", max_steps=2)
            self.assertEqual(metrics(root / "exact")[-1]["epoch"], 1)
            self.assertEqual(metrics(root / "exact")[-1]["optimizer_steps"], 2)
            baseline, _ = run(examples(4), root / "default")
            unlimited, _ = run(examples(4), root / "unlimited", max_steps=8)
            for key, value in baseline.state_dict().items():
                torch.testing.assert_close(value, unlimited.state_dict()[key])
            default = metrics(root / "default")
            self.assertEqual(default, [{key: record[key] for key in ("epoch", "train_loss", "validation_loss")}
                                       for record in metrics(root / "unlimited")])
            self.assertEqual([record["epoch"] for record in default], [1, 2, 3, 4])
            self.assertNotIn("optimizer_steps", scratch.load_checkpoint(root / "default" / "checkpoint.pt", data))
            with self.assertRaisesRegex(ValueError, "max-steps does not support resume"):
                scratch.train(examples(4), data, root / "base", resume=True, max_steps=5)
            with self.assertRaisesRegex(ValueError, "max-steps does not support resume"):
                scratch.train(examples(4), data, root / "base", resume=True)
            with self.assertRaisesRegex(ValueError, "max steps must be a positive integer"):
                scratch.train(examples(4), data, root / "invalid", max_steps=0)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_step_budget_rejects_insufficient_shard_batches_before_output(self):
        import torch
        data = contract()
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            examples = []
            for shard in range(2):
                path = root / f"{shard}.npz"
                np.savez(path, features=np.zeros((3, 200, 2, 128), dtype=np.float16))
                for index in range(3):
                    examples.append((row(shard * 3 + index), scratch.Feature(path, index), 100))
            examples.append((row(6, "validation"), np.zeros((200, 2, 128)), 100))
            output = root / "missing"
            with self.assertRaisesRegex(ValueError, "max-steps 5 exceeds 1 epoch: 4 optimizer updates available"):
                scratch.train(examples, data, output, epochs=1, batch_size=2, max_steps=5)
            self.assertFalse(output.exists())
            output.mkdir()
            sentinel = output / "sentinel"
            sentinel.write_bytes(b"keep")
            with self.assertRaisesRegex(ValueError, "4 optimizer updates available"):
                scratch.train(examples, data, output, epochs=1, batch_size=2, max_steps=5)
            self.assertEqual(list(output.iterdir()), [sentinel])
            self.assertEqual(sentinel.read_bytes(), b"keep")
            exact = root / "exact"
            scratch.train(examples, data, exact, epochs=1, batch_size=2, max_steps=4)
            record = json.loads((exact / "metrics.jsonl").read_text())
            self.assertEqual((record["optimizer_steps"], record["epoch_steps"], record["train_examples"]), (4, 4, 6))

    def test_step_budget_cli_rejects_invalid_and_forwards_both_training_options(self):
        data = contract()
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            dataset(root / "data")
            base = ["scratch_model.py", "--dataset", str(root / "data"), "--output", str(root / "run")]
            with patch.object(scratch, "train", return_value="trained") as train, \
                 patch.object(scratch, "export") as export:
                with patch.object(sys, "argv", [*base, "--max-steps", "1"]):
                    scratch.main()
                self.assertEqual(train.call_args.kwargs, {"max_steps": 1})
                export.assert_called_once()
                with patch.object(sys, "argv", base):
                    scratch.main()
                self.assertEqual(train.call_args.kwargs, {})
                with patch.object(sys, "argv", [*base, "--family-mixed", "--max-steps", "1"]):
                    scratch.main()
                self.assertEqual(train.call_args.kwargs, {"max_steps": 1, "family_mixed": True})
                with patch.object(sys, "argv", [*base, "--max-steps", "5", "--resume"]), \
                     patch("sys.stderr"):
                    with self.assertRaisesRegex(SystemExit, "2"):
                        scratch.main()
                for flag in ("--resume", "--export-only"):
                    with patch.object(sys, "argv", [*base, "--family-mixed", flag]), \
                         patch("sys.stderr"):
                        with self.assertRaisesRegex(SystemExit, "2"):
                            scratch.main()
            output = root / "insufficient"
            with patch.object(sys, "argv", ["scratch_model.py", "--dataset", str(root / "data"),
                                            "--output", str(output), "--max-steps", "2"]):
                with self.assertRaisesRegex(ValueError, "max-steps 2 exceeds 1 epoch: 1 optimizer updates available"):
                    scratch.main()
            self.assertFalse(output.exists())
            for flag in ("0", "-1"):
                with patch.object(sys, "argv", [*base, "--max-steps", flag]), \
                     patch("sys.stderr"):
                    with self.assertRaisesRegex(SystemExit, "2"):
                        scratch.main()

    def test_family_mixed_stream_cli_forwards_opt_in_without_changing_default(self):
        import scratch_transfer as transfer
        azure, identity, storage, blob = (ModuleType(name) for name in
                                          ("azure", "azure.identity", "azure.storage", "azure.storage.blob"))
        azure.__path__ = storage.__path__ = []
        azure.identity, azure.storage, storage.blob = identity, storage, blob
        identity.ManagedIdentityCredential = lambda **kwargs: "credential"
        blob.BlobServiceClient = lambda *args, **kwargs: "client"
        modules = {"azure": azure, "azure.identity": identity, "azure.storage": storage, "azure.storage.blob": blob}
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            dataset = root / "dataset"
            dataset.mkdir()
            (dataset / "transfer.json").write_text("{}")
            examples = scratch.DatasetRows({})
            with patch.dict(sys.modules, modules), patch.dict("os.environ", {
                    "PRISM_STORAGE_ACCOUNT": "fake", "AZURE_CLIENT_ID": "fake", "PRISM_DATASET": "fake"}), \
                 patch.object(transfer, "read_transfer", return_value={}), \
                 patch.object(transfer, "BlobStore", return_value="store") as store, \
                 patch.object(scratch, "rows", return_value=examples) as rows, \
                 patch.object(scratch, "train", return_value="trained") as train, patch.object(scratch, "export"):
                base = ["scratch_model.py", "--dataset", str(dataset), "--output", str(root / "output"),
                        "--stream", "--max-steps", "1"]
                with patch.object(sys, "argv", base):
                    scratch.main()
                self.assertEqual(train.call_args.kwargs, {"max_steps": 1})
                with patch.object(sys, "argv", [*base, "--family-mixed"]):
                    scratch.main()
                self.assertEqual(train.call_args.kwargs, {"max_steps": 1, "family_mixed": True})
                self.assertEqual(store.call_count, 2)
                self.assertTrue(all(call.args[-1] == "store" for call in rows.call_args_list))

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_resume_rejects_changed_features_and_extended_shards(self):
        data = contract()
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            dataset(root / "data")
            original = scratch.rows(root / "data", data)
            scratch.train(original, data, root / "model", epochs=1, batch_size=2, dataset_hash=original.binding)
            replace_archive(root / "data", features=np.ones((4, 200, 2, 128), dtype=np.float16))
            changed = scratch.rows(root / "data", data)
            self.assertNotEqual(original.binding, changed.binding)
            with self.assertRaisesRegex(ValueError, "settings or dataset differ"):
                scratch.train(changed, data, root / "model", epochs=2, batch_size=2,
                              resume=True, dataset_hash=changed.binding)
            shard(root / "data", "000001", [row(4), row(5, "validation")], [100, 100])
            extended = scratch.rows(root / "data", data)
            self.assertNotEqual(changed.binding, extended.binding)
            with self.assertRaisesRegex(ValueError, "settings or dataset differ"):
                scratch.train(extended, data, root / "model", epochs=2, batch_size=2,
                              resume=True, dataset_hash=extended.binding)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_new_run_refuses_existing_artifacts_without_touching_them(self):
        data = contract()
        examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 100)
                    for i in range(4)]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            for name in scratch.TRAIN_ARTIFACTS + scratch.EXPORT_ARTIFACTS + ("sentinel.txt", "checkpoint.pt.tmp"):
                output = root / name
                output.mkdir()
                sentinel = output / name
                sentinel.write_bytes(b"belongs to user")
                with self.assertRaisesRegex(ValueError, "existing artifacts"):
                    scratch.train(examples, data, output, epochs=1, batch_size=2)
                self.assertEqual(sentinel.read_bytes(), b"belongs to user")
                self.assertEqual(list(output.iterdir()), [sentinel])

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_resume_verifies_owned_artifacts_and_preserves_fixed_temp_sentinel(self):
        data = contract()
        examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 100)
                    for i in range(4)]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            output = Path(folder)
            scratch.train(examples, data, output, epochs=1, batch_size=2)
            sentinel = output / "checkpoint.pt.tmp"
            sentinel.write_bytes(b"user staging file")
            scratch.train(examples, data, output, epochs=2, batch_size=2, resume=True)
            self.assertEqual(sentinel.read_bytes(), b"user staging file")
            for name in ("coverage.json", "metrics.jsonl"):
                path = output / name
                original = path.read_bytes()
                path.write_bytes(b"user artifact")
                with self.assertRaisesRegex(ValueError, "artifacts do not match"):
                    scratch.train(examples, data, output, epochs=3, batch_size=2, resume=True)
                self.assertEqual(path.read_bytes(), b"user artifact")
                path.write_bytes(original)
            checkpoint = output / "checkpoint.pt"
            checkpoint.write_bytes(b"user checkpoint")
            with self.assertRaisesRegex(ValueError, "invalid checkpoint"):
                scratch.train(examples, data, output, epochs=3, batch_size=2, resume=True)
            self.assertEqual(checkpoint.read_bytes(), b"user checkpoint")

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_interrupted_metrics_recover_from_checkpoint_prefix(self):
        import torch
        data = contract()
        examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 100)
                    for i in range(4)]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            run = root / "run"
            scratch.train(examples, data, run, epochs=1, batch_size=2)
            sentinel = run / "sentinel.txt"
            sentinel.write_bytes(b"user data")
            original = scratch.atomic_text
            def interrupt(path, text):
                if path.name == "metrics.jsonl" and len(text.splitlines()) == 2:
                    raise RuntimeError("interrupted metrics publication")
                return original(path, text)
            with patch.object(scratch, "atomic_text", side_effect=interrupt):
                with self.assertRaisesRegex(RuntimeError, "interrupted metrics"):
                    scratch.train(examples, data, run, epochs=2, batch_size=2, resume=True)
            state = torch.load(run / "checkpoint.pt", weights_only=True)
            self.assertEqual(state["epoch"], 2)
            self.assertEqual(len((run / "metrics.jsonl").read_text().splitlines()), 1)
            resumed = scratch.train(examples, data, run, epochs=3, batch_size=2, resume=True)
            complete = scratch.train(examples, data, root / "complete", epochs=3, batch_size=2)
            for key, value in complete.state_dict().items():
                torch.testing.assert_close(value, resumed.state_dict()[key])
            self.assertEqual(len((run / "metrics.jsonl").read_text().splitlines()), 3)
            self.assertEqual(sentinel.read_bytes(), b"user data")

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_prior_verified_export_allows_resume_after_checkpoint_advances(self):
        import torch
        data = contract()
        examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 100)
                    for i in range(4)]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            run = Path(folder)
            model = scratch.train(examples, data, run, epochs=1, batch_size=2)
            checkpoint = run / "checkpoint.pt"
            first_hash = scratch.digest(checkpoint)
            scratch.export(model, data, run, check=False, checkpoint_path=checkpoint)
            old = {name: (run / name).read_bytes() for name in scratch.EXPORT_ARTIFACTS}
            sentinel = run / "sentinel.txt"
            sentinel.write_bytes(b"user data")
            scratch.train(examples, data, run, epochs=2, batch_size=2, resume=True)
            self.assertNotEqual(first_hash, scratch.digest(checkpoint))
            self.assertIn(first_hash, scratch.checkpoint_hashes(checkpoint, data))
            self.assertEqual({name: (run / name).read_bytes() for name in scratch.EXPORT_ARTIFACTS}, old)
            model = scratch.train(examples, data, run, epochs=3, batch_size=2, resume=True)
            self.assertEqual(sentinel.read_bytes(), b"user data")
            scratch.export(model, data, run, check=False, checkpoint_path=checkpoint, replace_hash=first_hash,
                           allow_unrelated=True)
            manifest = scratch.read_json(run / "manifest.json")
            self.assertEqual(manifest["checkpoint_sha256"], scratch.digest(checkpoint))
            manifest["checkpoint_sha256"] = "0" * 64
            (run / "manifest.json").write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "export artifacts do not match"):
                scratch.train(examples, data, run, epochs=4, batch_size=2, resume=True)
            self.assertEqual(sentinel.read_bytes(), b"user data")

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_cli_resume_reexports_verified_prior_pair_and_keeps_unrelated_files(self):
        data = contract()
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            dataset(root / "data")
            examples = scratch.rows(root / "data", data)
            run = root / "run"
            model = scratch.train(examples, data, run, epochs=1, batch_size=2, dataset_hash=examples.binding)
            checkpoint = run / "checkpoint.pt"
            previous = scratch.digest(checkpoint)
            scratch.export(model, data, run, check=False, checkpoint_path=checkpoint)
            sentinel = run / "sentinel.txt"
            sentinel.write_bytes(b"user data")
            original = scratch.export
            def fast_export(*args, **kwargs):
                return original(*args, **kwargs, check=False)
            with patch.object(scratch, "export", side_effect=fast_export):
                with patch.object(sys, "argv", ["scratch_model.py", "--dataset", str(root / "data"),
                                                "--output", str(run), "--epochs", "2", "--batch-size", "2",
                                                "--resume"]):
                    scratch.main()
            self.assertNotEqual(previous, scratch.digest(checkpoint))
            self.assertEqual(scratch.read_json(run / "manifest.json")["checkpoint_sha256"], scratch.digest(checkpoint))
            self.assertEqual(sentinel.read_bytes(), b"user data")

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_export_refuses_sentinels_and_cleans_failed_staging(self):
        import torch
        data = contract()
        model = scratch.model_setup(data)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            for name in scratch.EXPORT_ARTIFACTS + ("sentinel.txt",):
                output = root / name
                output.mkdir()
                sentinel = output / name
                sentinel.write_bytes(b"user artifact")
                with self.assertRaises(ValueError):
                    scratch.export(model, data, output, check=False)
                self.assertEqual(sentinel.read_bytes(), b"user artifact")
            output = root / "failed"
            output.mkdir()
            def fail(model, inputs, path, **kwargs):
                Path(path).write_bytes(b"partial export")
                raise RuntimeError("interrupted export")
            with patch.object(torch.onnx, "export", side_effect=fail):
                with self.assertRaisesRegex(RuntimeError, "interrupted export"):
                    scratch.export(model, data, output, check=False)
            self.assertEqual(list(output.iterdir()), [])

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_failed_export_publication_rolls_back_and_preserves_verified_run(self):
        import torch
        data = contract()
        model = scratch.model_setup(data)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            output = Path(folder) / "empty"
            output.mkdir()
            original_link = scratch.os.link
            def fail_link(source, target):
                if Path(target).name == "manifest.json":
                    raise OSError("interrupted publication")
                return original_link(source, target)
            with patch.object(scratch.os, "link", side_effect=fail_link):
                with self.assertRaisesRegex(OSError, "interrupted publication"):
                    scratch.export(model, data, output, check=False)
            self.assertEqual(list(output.iterdir()), [])
            examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 100)
                        for i in range(4)]
            run = Path(folder) / "run"
            scratch.train(examples, data, run, epochs=1, batch_size=2)
            checkpoint = run / "checkpoint.pt"
            previous = scratch.digest(checkpoint)
            scratch.export(model, data, run, check=False, checkpoint_path=checkpoint)
            originals = {name: (run / name).read_bytes() for name in scratch.EXPORT_ARTIFACTS}
            original_replace = scratch.os.replace
            def fail_manifest(source, target):
                if Path(target).name == "manifest.json":
                    raise OSError("interrupted publication")
                return original_replace(source, target)
            with patch.object(scratch.os, "replace", side_effect=fail_manifest):
                with self.assertRaisesRegex(OSError, "interrupted publication"):
                    scratch.export(model, data, run, check=False, checkpoint_path=checkpoint, replace_hash=previous)
            self.assertEqual({name: (run / name).read_bytes() for name in scratch.EXPORT_ARTIFACTS}, originals)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_crash_between_export_renames_recovers_prior_pair_and_resumes(self):
        data = contract()
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            dataset(root / "data")
            examples = scratch.rows(root / "data", data)
            run = root / "run"
            model = scratch.train(examples, data, run, epochs=1, batch_size=2, dataset_hash=examples.binding)
            checkpoint = run / "checkpoint.pt"
            previous = scratch.digest(checkpoint)
            scratch.export(model, data, run, check=False, checkpoint_path=checkpoint)
            originals = {name: (run / name).read_bytes() for name in scratch.EXPORT_ARTIFACTS}
            for name in ("sentinel.txt", "model.onnx.backup", "manifest.json.backup"):
                (run / name).write_bytes(name.encode())
            model = scratch.train(examples, data, run, epochs=2, batch_size=2, resume=True,
                                  dataset_hash=examples.binding)
            current = scratch.digest(checkpoint)
            self.assertNotEqual(current, previous)
            original_replace = scratch.os.replace
            def crash(source, target):
                if Path(target).name == "manifest.json":
                    raise SystemExit("simulated process kill")
                return original_replace(source, target)
            with patch.object(scratch.os, "replace", side_effect=crash):
                with self.assertRaisesRegex(SystemExit, "simulated process kill"):
                    scratch.export(model, data, run, check=False, checkpoint_path=checkpoint,
                                   replace_hash=previous, allow_unrelated=True)
            self.assertNotEqual((run / "model.onnx").read_bytes(), originals["model.onnx"])
            self.assertEqual((run / "manifest.json").read_bytes(), originals["manifest.json"])
            journal = run / scratch.EXPORT_JOURNAL
            record = scratch.read_json(journal)
            stage = run / record["stage"]
            self.assertEqual({name: (stage / (name + ".backup")).read_bytes()
                              for name in scratch.EXPORT_ARTIFACTS}, originals)
            self.assertTrue(journal.is_file())
            with self.assertRaisesRegex(ValueError, "settings or dataset differ"):
                scratch.train(examples, data, run, epochs=3, batch_size=2, resume=True,
                              dataset_hash="other")
            self.assertTrue(journal.is_file())
            with self.assertRaisesRegex(ValueError, "export artifacts do not match"):
                scratch.verified_export(run, data, [previous])
            original_export = scratch.export
            def fast_export(*args, **kwargs):
                return original_export(*args, **kwargs, check=False)
            with patch.object(scratch, "export", side_effect=fast_export):
                with patch.object(sys, "argv", ["scratch_model.py", "--dataset", str(root / "data"),
                                                "--output", str(run), "--epochs", "3", "--batch-size", "2",
                                                "--resume"]):
                    scratch.main()
            self.assertFalse(journal.exists())
            self.assertFalse(stage.exists())
            manifest = scratch.read_json(run / "manifest.json")
            self.assertEqual(manifest["checkpoint_sha256"], scratch.digest(checkpoint))
            self.assertEqual(manifest["model"]["sha256"], scratch.digest(run / "model.onnx"))
            for name in ("sentinel.txt", "model.onnx.backup", "manifest.json.backup"):
                self.assertEqual((run / name).read_bytes(), name.encode())

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_interrupted_first_export_recovers_absence_or_complete_pair(self):
        data = contract()
        model = scratch.model_setup(data)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            for complete in (False, True):
                output = root / str(complete)
                output.mkdir()
                sentinel = output / "sentinel.txt"
                sentinel.write_bytes(b"user data")
                original_link = scratch.os.link
                def crash(source, target):
                    if Path(target).name == "manifest.json":
                        if complete:
                            original_link(source, target)
                        raise SystemExit("simulated process kill")
                    return original_link(source, target)
                with patch.object(scratch.os, "link", side_effect=crash):
                    with self.assertRaisesRegex(SystemExit, "simulated process kill"):
                        scratch.export(model, data, output, check=False, allow_unrelated=True)
                self.assertTrue((output / "model.onnx").is_file())
                self.assertEqual((output / "manifest.json").exists(), complete)
                journal = output / scratch.EXPORT_JOURNAL
                stage = output / scratch.read_json(journal)["stage"]
                (stage / "sentinel.txt").write_bytes(b"staging sentinel")
                scratch.recover_pair(output)
                self.assertEqual((output / "model.onnx").exists(), complete)
                self.assertEqual((output / "manifest.json").exists(), complete)
                self.assertFalse(journal.exists())
                self.assertEqual(sentinel.read_bytes(), b"user data")
                self.assertEqual((stage / "sentinel.txt").read_bytes(), b"staging sentinel")
                if complete:
                    manifest = scratch.read_json(output / "manifest.json")
                    self.assertEqual(manifest["model"]["sha256"], scratch.digest(output / "model.onnx"))
                else:
                    scratch.export(model, data, output, check=False, allow_unrelated=True)
                    self.assertTrue((output / "manifest.json").is_file())
                    self.assertEqual((stage / "sentinel.txt").read_bytes(), b"staging sentinel")

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_export_recovery_refuses_changed_targets_and_unrelated_journal(self):
        data = contract()
        model = scratch.model_setup(data)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            output = root / "run"
            output.mkdir()
            journal = output / scratch.EXPORT_JOURNAL
            journal.write_bytes(b"user data")
            with self.assertRaisesRegex(ValueError, "invalid export recovery journal"):
                scratch.export(model, data, output, check=False)
            self.assertEqual(journal.read_bytes(), b"user data")
            journal.unlink()
            scratch.export(model, data, output, check=False)
            originals = {name: (output / name).read_bytes() for name in scratch.EXPORT_ARTIFACTS}
            stage = output / ".scratch-export-held"
            stage.mkdir()
            for name in scratch.EXPORT_ARTIFACTS:
                (stage / name).write_bytes(b"new " + name.encode())
            original_replace = scratch.os.replace
            def crash(source, target):
                if Path(target).name == "manifest.json":
                    raise SystemExit("simulated process kill")
                return original_replace(source, target)
            with patch.object(scratch.os, "replace", side_effect=crash):
                with self.assertRaisesRegex(SystemExit, "simulated process kill"):
                    scratch.publish_pair(stage, output, True)
            (output / "manifest.json").write_bytes(b"user manifest")
            with self.assertRaisesRegex(ValueError, "conflicts with unrelated artifact"):
                scratch.recover_pair(output)
            self.assertEqual((output / "manifest.json").read_bytes(), b"user manifest")
            self.assertEqual((output / "model.onnx").read_bytes(), b"new model.onnx")
            self.assertEqual((stage / "model.onnx.backup").read_bytes(), originals["model.onnx"])
            (output / "manifest.json").write_bytes(originals["manifest.json"])
            scratch.recover_pair(output)
            self.assertEqual({name: (output / name).read_bytes() for name in scratch.EXPORT_ARTIFACTS}, originals)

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

    def test_route_topology_owns_weight_even_when_duplicate_active_logit_is_off(self):
        data = contract()
        groups = scratch.groups(data)
        outputs = [np.full(sum(len(item["choices"]) for item in groups[kind]) if kind != "continuous"
                            else len(groups[kind]), .5 if kind == "continuous" else -10, dtype=np.float32)
                   for kind in ("continuous", "categorical", "topology")]
        outputs.append(np.full(len(data["outputs"]), -10, dtype=np.float32))
        route = "LFO 1:0->Filter 1:0"
        topology = "route:enabled:" + route
        active = next(i for i, item in enumerate(data["outputs"]) if item["id"] == topology)
        weight = next(i for i, item in enumerate(groups["continuous"]) if item["id"] == route)
        offset = sum(len(item["choices"]) for item in groups["topology"][:next(
            i for i, item in enumerate(groups["topology"]) if item["id"] == topology)])
        outputs[0][weight] = .75
        outputs[2][offset:offset+2] = [-10, 10]
        values, masks = scratch.decode(*outputs, data)
        self.assertTrue(masks[route])
        self.assertEqual(values[route], 1)
        self.assertEqual(values[topology], 1)
        outputs[2][offset:offset+2] = [10, -10]
        outputs[3][active] = 10
        outputs[3][next(i for i, item in enumerate(data["outputs"]) if item["id"] == route)] = 10
        values, masks = scratch.decode(*outputs, data)
        self.assertFalse(masks[route])
        self.assertNotIn(route, values)
        outputs[0][weight] = float("nan")
        with self.assertRaisesRegex(ValueError, "nonfinite"):
            scratch.decode(*outputs, data)
        outputs[0][weight] = .75
        outputs[2][offset:offset+2] = [-10, 10]
        missing = dict(data, outputs=[item for item in data["outputs"] if item["id"] != route])
        weight_active = next(i for i, item in enumerate(data["outputs"]) if item["id"] == route)
        missing_outputs = [np.delete(outputs[0], weight), outputs[1], outputs[2],
                           np.delete(outputs[3], weight_active)]
        with self.assertRaisesRegex(ValueError, "missing active route weight"):
            scratch.decode(*missing_outputs, missing)

    def test_enabled_parents_own_type_choices_even_when_duplicate_active_logits_are_off(self):
        data = contract()
        offsets = {"continuous": 0, "categorical": 0, "topology": 0}
        heads = {}
        for position, output in enumerate(data["outputs"]):
            kind = output["kind"]
            offset = offsets[kind]
            heads[output["id"]] = (position, offset, len(output.get("choices", [])))
            offsets[kind] += len(output["choices"]) if kind != "continuous" else 1
        tensors = [np.full(offsets[kind], .5 if kind == "continuous" else -10, dtype=np.float32)
                   for kind in scratch.KINDS]
        tensors.append(np.full(len(data["outputs"]), -10, dtype=np.float32))
        def select(ident, choice):
            _, offset, width = heads[ident]
            kind = 1 if ident.endswith(" Type") else 2
            tensors[kind][offset:offset+width] = -10
            tensors[kind][offset+choice] = 10
        for ident, choice, expected in (("Source 1 Type", 0, 0), ("Source 2 Type", 1, 2),
                                         ("Filter 1 Type", 2, 2), ("Effect 1 Type", 1, 4),
                                         ("Effect 2 Type", 2, 5), ("Effect 3 Type", 3, 8)):
            with self.subTest(ident=ident):
                parent = ident[:-5] + " Enabled"
                select(parent, 1)
                select(ident, choice)
                tensors[3][heads[ident][0]] = -10
                values, masks = scratch.decode(*tensors, data)
                self.assertTrue(masks[ident])
                self.assertEqual(values[ident], expected)
                if ident == "Source 2 Type":
                    self.assertEqual(values["Source 2 Level"], .5)
                elif ident == "Source 1 Type":
                    self.assertNotIn("Source 1 Level", values)
                tensors[3][heads[ident][0]] = 10
                select(parent, 0)
                values, masks = scratch.decode(*tensors, data)
                self.assertFalse(masks[ident])
                self.assertNotIn(ident, values)
                if ident == "Source 2 Type":
                    self.assertNotIn("Source 2 Level", values)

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
            self.assertEqual(manifest["model"]["positions"]["Source 1 Enabled"]["active_index"], 2)
            self.assertEqual(manifest["model"]["positions"]["Source 1 Type"]["kind"], "categorical")
            self.assertEqual(len(manifest["model"]["sha256"]), 64)
            self.assertEqual(manifest["model"]["outputs"]["continuous"], [len(scratch.groups(data)["continuous"])])
            self.assertEqual(manifest["training_coverage"]["Effect 2 Type"]["missing"]["train"],
                             ["0", "4", "5", "8"])

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_export_only_uses_explicit_empty_destination_with_unrelated_run_files(self):
        data = contract()
        examples = [(row(i, "train" if i < 2 else "validation"), np.zeros((200, 2, 128)), 100)
                    for i in range(4)]
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            run, destination = root / "run", root / "destination"
            scratch.train(examples, data, run, epochs=1, batch_size=2)
            sentinel = run / "sentinel.txt"
            sentinel.write_bytes(b"user data")
            with patch.object(sys, "argv", ["scratch_model.py", "--output", str(run), "--export-only"]):
                with self.assertRaisesRegex(ValueError, "unrelated artifacts"):
                    scratch.main()
            with patch.object(sys, "argv", ["scratch_model.py", "--output", str(run), "--export-only",
                                            "--export-output", str(destination)]):
                scratch.main()
            self.assertTrue((destination / "model.onnx").is_file())
            self.assertTrue((destination / "manifest.json").is_file())
            self.assertEqual(sentinel.read_bytes(), b"user data")


if __name__ == "__main__":
    unittest.main()
