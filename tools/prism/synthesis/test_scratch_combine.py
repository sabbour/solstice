import gzip
import base64
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace

import numpy as np

import scratch_combine as combine
import scratch_model as model
import scratch_transfer as transfer
import test_scratch_model as fixture
import test_scratch_transfer as transfer_fixture


class CombineTests(unittest.TestCase):
    def test_cloud_descriptor_and_fixed_split_fail_closed(self):
        contract = fixture.contract()
        value = dict(start=14400, end=14500, schema_sha256=contract["schema_sha256"],
                     probe_sha256=combine.PROBE, seed=68, version=model.DATASET_VERSION,
                     features_sha256="a"*64, labels_sha256="b"*64, source_completion_sha256="c"*64)
        self.assertEqual(combine.descriptor(value, "000144", contract), value)
        with self.assertRaisesRegex(ValueError, "range"):
            combine.descriptor(dict(value, end=14501), "000144", contract)
        row = fixture.row(14400)
        row["split"] = "train"
        encoded = gzip.compress(json.dumps([row]).encode())
        output = combine.cloud_rows(encoded, contract)
        self.assertEqual(output[0]["split"], 0)
        row["split"] = "validation"
        with self.assertRaisesRegex(ValueError, "fixed split"):
            combine.cloud_rows(gzip.compress(json.dumps([row]).encode()), contract)

    def test_cloud_archive_strips_grids_and_checks_identities(self):
        row = fixture.row(0)
        row["split"] = "validation"
        rows = combine.cloud_rows(gzip.compress(json.dumps([row]).encode()), fixture.contract())
        arrays = dict(features=np.zeros((1, 200, 2, 128), dtype=np.float16),
                      grids=np.zeros((1, 200, 16), dtype=np.uint8), patches=np.array([0]),
                      plans=np.array([0]), valid=np.array([100]),
                      valid_frames=np.arange(200)[None, :] < 100)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            path = Path(folder) / "cloud.npz"
            np.savez(path, **arrays)
            safe = combine.validate_arrays(path.read_bytes(), rows, fixture.contract())
            path.write_bytes(safe)
            with np.load(path) as archive:
                self.assertEqual(set(archive.files), transfer.ARRAYS)
            arrays["patches"] = np.array([1])
            np.savez(path, **arrays)
            with self.assertRaisesRegex(ValueError, "identities"):
                combine.validate_arrays(path.read_bytes(), rows, fixture.contract())

    def test_cloud_numeric_metadata_rejects_fractional_and_noninteger_types(self):
        rows = [dict(patch=0, plan=0, valid=100)]
        for key, value in (("patches", 0), ("plans", 0), ("valid", 100)):
            for bad in (np.array([value + .5]), np.array([value], dtype=float),
                        np.array([bool(value)]), np.array([str(value)])):
                with self.subTest(key=key, dtype=bad.dtype):
                    arrays = dict(features=np.zeros((1, 200, 2, 128), dtype=np.float16),
                                  patches=np.array([0]), plans=np.array([0]), valid=np.array([100]),
                                  valid_frames=np.arange(200)[None, :] < 100)
                    arrays[key] = bad
                    with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
                        path = Path(folder) / "cloud.npz"
                        np.savez(path, **arrays)
                        with self.assertRaisesRegex(ValueError, "numeric metadata"):
                            combine.validate_arrays(path.read_bytes(), rows, fixture.contract())

    def test_cloud_numeric_metadata_requires_exact_shape(self):
        rows = [dict(patch=0, plan=0, valid=100)]
        for key, value in (("patches", 0), ("plans", 0), ("valid", 100)):
            for bad in (np.array(value), np.array([[value]]), np.array([], dtype=int),
                        np.array([value, value])):
                with self.subTest(key=key, shape=bad.shape):
                    arrays = dict(features=np.zeros((1, 200, 2, 128), dtype=np.float16),
                                  patches=np.array([0]), plans=np.array([0]), valid=np.array([100]),
                                  valid_frames=np.arange(200)[None, :] < 100)
                    arrays[key] = bad
                    with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
                        path = Path(folder) / "cloud.npz"
                        np.savez(path, **arrays)
                        with self.assertRaisesRegex(ValueError, "numeric metadata"):
                            combine.validate_arrays(path.read_bytes(), rows, fixture.contract())

    def test_cloud_numeric_metadata_accepts_signed_and_unsigned_integers(self):
        rows = [dict(patch=0, plan=0, valid=100)]
        for dtype in (np.int32, np.uint64):
            with self.subTest(dtype=dtype):
                arrays = dict(features=np.zeros((1, 200, 2, 128), dtype=np.float16),
                              patches=np.array([0], dtype=dtype), plans=np.array([0], dtype=dtype),
                              valid=np.array([100], dtype=dtype), valid_frames=np.arange(200)[None, :] < 100)
                with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
                    path = Path(folder) / "cloud.npz"
                    np.savez(path, **arrays)
                    combine.validate_arrays(path.read_bytes(), rows, fixture.contract())

    def test_finalization_rejects_gaps_and_overlaps(self):
        class Target:
            def get_blob_client(self, container, name):
                raise AssertionError("must not publish")
        with patch.object(combine, "TOTAL", 2):
            with self.assertRaisesRegex(ValueError, "missing"):
                combine.finalize({"shards": {}}, Target(), "data", "prefix")
            with self.assertRaisesRegex(ValueError, "overlapping"):
                combine.finalize({"shards": {"000000": {"start": 0, "end": 100},
                                             "000001": {"start": 0, "end": 100}}},
                                 Target(), "data", "prefix")

    def test_transient_publish_timeout_retries(self):
        from azure.core.exceptions import ServiceResponseError
        data = b"safe"
        class Target:
            def __init__(self):
                self.attempts = 0
            def upload_blob(self, data, **kwargs):
                self.attempts += 1
                if self.attempts == 1:
                    raise ServiceResponseError("write timed out")
            def get_blob_properties(self):
                from azure.core.exceptions import ResourceNotFoundError
                if self.attempts == 0:
                    raise ResourceNotFoundError("missing")
                return SimpleNamespace(size=len(data), content_settings=SimpleNamespace(
                    content_md5=base64.b64decode(combine.md5(data))), metadata={"sha256": combine.digest(data)})
        target = Target()
        with patch.object(combine, "blob", return_value=target), patch.object(combine.time, "sleep"):
            combine.publish(None, "data", "shard", data)
        self.assertEqual(target.attempts, 2)

    def test_publish_skips_existing_bytes_with_matching_md5(self):
        data = b"safe"
        class Target:
            def upload_blob(self, data, **kwargs):
                raise AssertionError("must not upload existing bytes")
            def get_blob_properties(self):
                return SimpleNamespace(size=len(data), content_settings=SimpleNamespace(
                    content_md5=base64.b64decode(combine.md5(data))), metadata={})
        with patch.object(combine, "blob", return_value=Target()):
            self.assertEqual(combine.publish(None, "data", "shard", data), combine.remote_info(data))

    def test_merge_cloud_state_rejects_conflicting_shards(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder:
            root = Path(folder)
            base = {"format": combine.FORMAT, "manifest_sha256": "a", "native_manifest": {},
                    "schemas": {}, "vocabulary_sha256": "b", "shards": {"000000": {"start": 0}},
                    "remote": {"000000.npz": {"size": 1, "md5": "a"}}}
            (root / "local.json").write_text(json.dumps(base))
            (root / "cloud.json").write_text(json.dumps(dict(base, shards={"000001": {"start": 1}})))
            self.assertEqual(set(combine.merge_states(root / "local.json", root / "cloud.json")["shards"]),
                             {"000000", "000001"})
            (root / "cloud.json").write_text(json.dumps(dict(base, shards={"000000": {"start": 2}})))
            with self.assertRaisesRegex(ValueError, "combine shard differs"):
                combine.merge_states(root / "local.json", root / "cloud.json")

    def test_retained_native_shard_reconstructs_and_reconciles_partial_source(self):
        from azure.core.exceptions import ResourceNotFoundError
        class Blob:
            def __init__(self, objects, name):
                self.objects, self.name = objects, name
            def get_blob_properties(self):
                if self.name not in self.objects:
                    raise ResourceNotFoundError("missing")
                data = self.objects[self.name]
                return SimpleNamespace(size=len(data), content_settings=SimpleNamespace(
                    content_md5=hashlib.md5(data).digest()), metadata={})
            def download_blob(self, max_concurrency):
                if self.name not in self.objects:
                    raise ResourceNotFoundError("missing")
                data = self.objects[self.name]
                return SimpleNamespace(readall=lambda: data)
        class Client:
            def __init__(self):
                self.objects = {}
            def get_blob_client(self, container, name):
                return Blob(self.objects, name)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder, \
                patch.object(combine, "SHARD_SIZE", 4), patch.object(combine, "PROBE", "a" * 64):
            root = Path(folder) / "native"
            fixture.dataset(root)
            rows = [fixture.row(index, plan=plan) for index in range(4) for plan in range(3)]
            for row in rows:
                row["frames"] = 96000
            fixture.shard(root, "000000", rows, [100] * 12)
            source = Client()
            data = combine.retained_data(source, "inputs", "shards", "000000", root, fixture.contract())
            descriptor, raw, labels = data
            self.assertEqual(combine.digest(raw), json.loads(descriptor)["features_sha256"])
            self.assertEqual(combine.digest(labels), json.loads(descriptor)["labels_sha256"])
            self.assertNotIn("family", json.loads(gzip.decompress(labels))[0])
            source.objects["shards/000000.npz"] = raw
            source.objects["shards/000000.json.gz"] = labels
            self.assertEqual(combine.retained_data(source, "inputs", "shards", "000000", root, fixture.contract()), data)
            source.objects["shards/000000.json.gz"] = gzip.compress(b"changed", mtime=0)
            with self.assertRaisesRegex(ValueError, "existing cloud source labels differ"):
                combine.retained_data(source, "inputs", "shards", "000000", root, fixture.contract())

    def test_fresh_target_publishes_local_cloud_and_contracts_before_finalization(self):
        from azure.core.exceptions import ResourceExistsError, ResourceNotFoundError
        class Blob:
            def __init__(self, objects, name):
                self.objects, self.name = objects, name
            def upload_blob(self, data, overwrite, metadata, content_settings):
                if self.name in self.objects:
                    raise ResourceExistsError("exists")
                self.objects[self.name] = (data, metadata)
            def get_blob_properties(self):
                if self.name not in self.objects:
                    raise ResourceNotFoundError("missing")
                data, metadata = self.objects[self.name]
                return SimpleNamespace(size=len(data), metadata=metadata, content_settings=SimpleNamespace(
                    content_md5=hashlib.md5(data).digest()))
            def download_blob(self, max_concurrency):
                if self.name not in self.objects:
                    raise ResourceNotFoundError("missing")
                data = self.objects[self.name][0]
                return SimpleNamespace(readall=lambda: data, chunks=lambda: [data])
        class Client:
            def __init__(self):
                self.objects = {}
            def get_blob_client(self, container, name):
                return Blob(self.objects, name)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as folder, \
                patch.object(combine, "TOTAL", 2), patch.object(combine, "LOCAL", 1), patch.object(combine, "SHARD_SIZE", 4):
            root = Path(folder)
            native, package = root / "native", root / "package"
            transfer_fixture.TransferTests().native(native)
            transfer.package(native, package, fixture.contract())
            source, target = Client(), Client()
            value = combine.merge(package, root / "state.json", target, "data", "fresh", fixture.contract())
            self.assertEqual(len(target.objects), 7)
            self.assertTrue(all("fresh/" + name in target.objects for name in (
                "manifest.json", "contracts/scratch-model.json", "contracts/2.0.11.document.json",
                "contracts/2.0.11.field-values.json", "000000.npz", "000000.json.gz", "completion/000000.json")))
            with self.assertRaisesRegex(ValueError, "missing shards"):
                from threading import Barrier
                verify = combine.verify_remote
                concurrent_arrays = Barrier(2, timeout=5)

                def verify_in_parallel(client, container, name, expected, info):
                    if name.endswith(".npz"):
                        concurrent_arrays.wait()
                    self.assertNotIn("fresh/transfer.json", target.objects)
                    verify(client, container, name, expected, info)

                with patch.object(combine, "verify_remote", side_effect=verify_in_parallel) as checked:
                    combine.finalize(value, target, "data", "fresh", workers=2)
                self.assertEqual(checked.call_count, 10)
            cloud = []
            for patch_id in range(4, 8):
                for plan in range(3):
                    row = fixture.row(patch_id, plan=plan)
                    row["family"] = "wavetable:scratch-morph"
                    row["split"] = "validation" if int(combine.digest(f"68:{patch_id}:split".encode())[:8], 16) / 2**32 < .1 else "train"
                    cloud.append(row)
            raw = root / "cloud.npz"
            np.savez(raw, features=np.zeros((12, 200, 2, 128), dtype=np.float16),
                     patches=np.array([row["patch"] for row in cloud]), plans=np.array([row["plan"] for row in cloud]),
                     valid=np.full(12, 100), valid_frames=np.broadcast_to(np.arange(200) < 100, (12, 200)))
            labels = gzip.compress(combine.json_bytes(cloud), mtime=0)
            descriptor = {"start": 4, "end": 8, "schema_sha256": fixture.contract()["schema_sha256"],
                          "probe_sha256": combine.PROBE, "seed": 68, "version": model.DATASET_VERSION,
                          "features_sha256": combine.digest(raw.read_bytes()), "labels_sha256": combine.digest(labels),
                          "source_completion_sha256": "a" * 64}
            marker = combine.json_bytes(descriptor)
            for name, data in (("000001.npz", raw.read_bytes()), ("000001.json.gz", labels), ("000001.json", marker)):
                source.objects["shards/" + name] = (data, {})
            value["shards"]["000001"] = combine.shard(source, target, "inputs", "shards", "data", "fresh", "000001",
                                                       fixture.contract(), value["remote"])
            combine.finalize(value, target, "data", "fresh")
            final = json.loads(target.objects["fresh/transfer.json"][0])
            self.assertNotIn("remote", final)
            self.assertEqual(set(final["shards"]), {"000000", "000001"})
            del target.objects["fresh/000000.npz"]
            with self.assertRaisesRegex(ValueError, "missing remote target"):
                combine.finalize(value, target, "data", "fresh")
            target.objects["fresh/000000.npz"] = (b"changed", {"sha256": value["shards"]["000000"]["npz_sha256"]})
            with self.assertRaisesRegex(ValueError, "remote target hash differs"):
                combine.finalize(value, target, "data", "fresh")
            target.objects["fresh/000000.npz"] = ((package / "000000.npz").read_bytes(),
                                                   {"sha256": value["shards"]["000000"]["npz_sha256"]})
            target.objects["fresh/000000.npz"] = ((package / "000000.npz").read_bytes(), {})
            combine.finalize(value, target, "data", "fresh")
            del target.objects["fresh/contracts/scratch-model.json"]
            with self.assertRaisesRegex(ValueError, "missing remote target"):
                combine.finalize(value, target, "data", "fresh")
            target.objects["fresh/contracts/scratch-model.json"] = ((package / "contracts/scratch-model.json").read_bytes(),
                                                                     {"sha256": value["vocabulary_sha256"]})
            del value["remote"]["000001.npz"]
            target.objects["fresh/000001.npz"] = (b"changed", {"sha256": value["shards"]["000001"]["npz_sha256"]})
            with self.assertRaisesRegex(ValueError, "remote target hash differs"):
                combine.finalize(value, target, "data", "fresh")


if __name__ == "__main__":
    unittest.main()
