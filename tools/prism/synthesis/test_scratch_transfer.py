import gzip
import importlib.util
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch

import numpy as np

import scratch_model as model
import scratch_transfer as transfer
import scratch_dataset as data
import test_scratch_model as fixture


class TransferTests(unittest.TestCase):
    def test_holdout_cannot_be_reinterpreted_as_numeric_training(self):
        contract = fixture.contract()
        item = fixture.row(0)
        item["split"] = "evaluation"
        item["family"] = "wavetable:sine"
        with self.assertRaisesRegex(ValueError, "evaluation-only"):
            transfer.safe_row(item, contract)
        item["split"] = "train"
        item["patch"] = 600000
        with self.assertRaisesRegex(ValueError, "evaluation-only"):
            transfer.safe_row(item, contract)
        numeric = transfer.safe_row(fixture.row(0) | {"family": "wavetable:sine"}, contract)
        numeric["patch"] = 601000
        with self.assertRaisesRegex(ValueError, "evaluation-only"):
            transfer.decode_row(numeric, contract)
        numeric["patch"] = 0
        numeric["split"] = 2
        with self.assertRaisesRegex(ValueError, "invalid numeric scratch transfer label"):
            transfer.decode_row(numeric, contract)
        with self.assertRaisesRegex(ValueError, "evaluation-only"):
            transfer.safe_manifest(data.manifest(68, .1, holdout=data.HOLDOUT_VERSION))

    def native(self, root):
        fixture.dataset(root)
        manifest = model.read_json(root / "manifest.json")
        manifest["schema_sha256"] = fixture.contract()["schema_sha256"]
        (root / "manifest.json").write_text(json.dumps(manifest))
        rows = model.read_json(root / "000000.json.gz")
        for row in rows:
            row["family"] = "wavetable:scratch-morph"
            row["theta"] = {"private": "not for cloud"}
        fixture.write_labels(root, rows)
        documents = []
        for index in range(4):
            text = f"private document {index}"
            documents.append(dict(patch=index, validated=True, document=text,
                                  document_sha256=transfer.hash_bytes(text.encode())))
        with gzip.open(root / "documents" / "000000.json.gz", "wt") as stream:
            json.dump(documents, stream)
        fixture.refresh_completion(root)

    def test_package_is_numeric_and_streams_verified_fp16(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            native, target = root / "native", root / "package"
            self.native(native)
            contract = fixture.contract()
            transfer.package(native, target, contract)
            value = transfer.read_transfer(target, contract)
            self.assertEqual(len(value["shards"]), 1)
            labels = model.read_json(target / "000000.json.gz")
            self.assertIs(type(labels[0]["values"]["Source 1 Wavetable Asset"]), int)
            self.assertIs(type(labels[0]["split"]), int)
            self.assertNotIn("theta", labels[0])
            self.assertFalse((target / "documents").exists())
            self.assertNotIn("private", (target / "000000.json.gz").read_bytes().decode("latin1"))
            archive = root / "blob.npz"
            shutil.copyfile(target / "000000.npz", archive)
            (target / "000000.npz").unlink()
            expected = value["shards"]["000000"]["npz_sha256"]
            class Blob:
                def readinto(self, stream):
                    stream.write(archive.read_bytes())
            class Container:
                def download_blob(self, name, max_concurrency):
                    self.name = name
                    return Blob()
            class Client:
                def get_container_client(self, name):
                    return Container()
            store = transfer.BlobStore(Client(), "data", "frozen", value, root / "cache")
            rows = model.rows(target, contract, store)
            self.assertEqual(len(rows), 4)
            self.assertEqual(rows[0][0]["split"], "train")
            self.assertEqual(rows[2][0]["split"], "validation")
            self.assertEqual(model.batch(rows[:1], contract)[0].dtype, np.float32)
            self.assertEqual(len(list((root / "cache").iterdir())), 1)
            self.assertEqual(model.digest(root / "cache" / "000000.npz"), expected)

    def test_package_rejects_changed_document_and_incomplete_selection(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            native = root / "native"
            self.native(native)
            path = native / "documents" / "000000.json.gz"
            documents = model.read_json(path)
            documents[0]["document"] = "changed"
            with gzip.open(path, "wt") as stream:
                json.dump(documents, stream)
            fixture.refresh_completion(native)
            with self.assertRaisesRegex(ValueError, "document hash differs"):
                transfer.package(native, root / "target", fixture.contract())
            with self.assertRaisesRegex(ValueError, "missing selected shard completion"):
                transfer.package(native, root / "target2", fixture.contract(), patch_count=100, shard_size=4)

    def test_local_package_and_blob_hash_fail_closed(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            native, target = root / "native", root / "package"
            self.native(native)
            transfer.package(native, target, fixture.contract())
            self.assertEqual(len(model.rows(target, fixture.contract())), 4)
            path = target / "000000.json.gz"
            original = path.read_bytes()
            path.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "label hash differs"):
                transfer.read_transfer(target, fixture.contract())
            path.write_bytes(original)
            archive = target / "000000.npz"
            archive.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "shard hash differs"):
                model.rows(target, fixture.contract())

    def test_blob_cache_trims_on_capacity_restore_and_next_eviction(self):
        class Blob:
            def __init__(self, payload):
                self.payload = payload
            def readinto(self, stream):
                stream.write(self.payload)
        class Client:
            def __init__(self):
                self.names = []
            def get_container_client(self, name):
                return self
            def download_blob(self, name, max_concurrency):
                self.names.append(name)
                return Blob(name.encode())
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            client = Client()
            prefixes = [f"{index:06d}" for index in range(4)]
            metadata = {"shards": {prefix: {"npz_sha256": transfer.hash_bytes(("data/" + prefix + ".npz").encode())}
                                   for prefix in prefixes}}
            store = transfer.BlobStore(client, "data", "data", metadata, root / "cache", capacity=3)
            for prefix in prefixes[:3]:
                store.get(root / (prefix + ".npz"))
            self.assertEqual(len(list((root / "cache").iterdir())), 3)
            store.capacity = 2
            self.assertEqual(list(store.cache), prefixes[1:3])
            self.assertEqual(sorted(path.stem for path in (root / "cache").iterdir()), prefixes[1:3])
            store.get(root / (prefixes[3] + ".npz"))
            self.assertEqual(list(store.cache), prefixes[2:])
            self.assertEqual(sorted(path.stem for path in (root / "cache").iterdir()), prefixes[2:])

    @unittest.skipUnless(all(importlib.util.find_spec(name) for name in ("torch", "onnx", "onnxruntime")), "requires PyTorch and ONNX")
    def test_synthetic_training_and_export_from_package(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            native, target = root / "native", root / "package"
            self.native(native)
            transfer.package(native, target, fixture.contract())
            rows = model.rows(target, fixture.contract())
            trained = model.train(rows, fixture.contract(), root / "run", epochs=1,
                                  batch_size=2, dataset_hash=rows.binding)
            result = model.export(trained, fixture.contract(), root / "run",
                                  checkpoint_path=root / "run" / "checkpoint.pt")
            self.assertEqual(result["model"]["file"], "model.onnx")
            self.assertTrue((root / "run" / "model.onnx").is_file())

    @unittest.skipUnless(importlib.util.find_spec("azure"), "requires Azure SDK")
    def test_runner_downloads_only_metadata_and_resume_artifacts(self):
        path = Path(__file__).resolve().parents[1] / "azure" / "runner.py"
        spec = importlib.util.spec_from_file_location("scratch_runner", path)
        runner = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(runner)
        class Blob:
            def readinto(self, stream):
                stream.write(b"safe")
        class Container:
            def __init__(self):
                self.names = []
            def list_blobs(self, name_starts_with):
                names = ["manifest.json", "transfer.json", "000000.json.gz", "000000.npz",
                         "completion/000000.json", "contracts/2.0.11.document.json", "private.txt"]
                return [SimpleNamespace(name=name_starts_with + name) for name in names]
            def download_blob(self, name, max_concurrency):
                self.names.append(name)
                return Blob()
        class Client:
            def __init__(self):
                self.container = Container()
            def get_container_client(self, name):
                return self.container
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            client = Client()
            runner.download_metadata(client, "frozen", root)
            self.assertEqual(client.container.names, [
                "frozen/manifest.json", "frozen/transfer.json", "frozen/000000.json.gz",
                "frozen/completion/000000.json", "frozen/contracts/2.0.11.document.json"])
            client.container.list_blobs = lambda name_starts_with: [
                SimpleNamespace(name=name_starts_with + name) for name in
                ("checkpoint.pt", "coverage.json", "private.txt")]
            client.container.names.clear()
            runner.download_resume(client, "run", root)
            self.assertEqual(client.container.names, ["run/checkpoint.pt", "run/coverage.json"])

    @unittest.skipUnless(importlib.util.find_spec("azure"), "requires Azure SDK")
    def test_runner_scratch_log_does_not_populate_new_training_output(self):
        path = Path(__file__).resolve().parents[1] / "azure" / "runner.py"
        spec = importlib.util.spec_from_file_location("scratch_runner_log", path)
        runner = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(runner)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            work = root / "work"
            for name in ("data", "code", "out"):
                (work / name).mkdir(parents=True)
            (work / "code" / "entry.py").write_text(
                "from pathlib import Path\n"
                "p=Path(__file__).resolve().parents[1]/'out'\n"
                "assert not list(p.iterdir())\n"
                "print('empty output')\n")
            import os
            env = {"PRISM_RUN_ID": "run", "PRISM_DATASET": "data", "PRISM_CODE": "code",
                   "PRISM_ENTRY": "entry.py", "PRISM_ARGS": "", "PRISM_STREAM": "1",
                   "PRISM_SYNC_SECONDS": "3600"}
            with patch.dict(os.environ, env), patch.object(runner, "WORK", work), \
                    patch.object(runner, "DATA", work / "data"), patch.object(runner, "CODE", work / "code"), \
                    patch.object(runner, "OUT", work / "out"), patch.object(runner, "service"), \
                    patch.object(runner, "download"), patch.object(runner, "download_metadata"), \
                    patch.object(runner, "upload"), patch.object(runner, "gpu_name", return_value="test"):
                with self.assertRaisesRegex(SystemExit, "^0$"):
                    runner.main()
            self.assertEqual((work / "out" / "train.log").read_text(), "empty output\n")


if __name__ == "__main__":
    unittest.main()
