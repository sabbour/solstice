import gzip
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
                import base64
                return SimpleNamespace(size=len(data), content_settings=SimpleNamespace(
                    content_md5=base64.b64decode(combine.md5(data))))
        target = Target()
        with patch.object(combine, "blob", return_value=target), patch.object(combine.time, "sleep"):
            combine.publish(None, "data", "shard", data)
        self.assertEqual(target.attempts, 2)


if __name__ == "__main__":
    unittest.main()
