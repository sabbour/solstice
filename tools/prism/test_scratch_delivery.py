import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import scratch_delivery as delivery


ROOT = Path(__file__).resolve().parents[2]


def git(folder, *args):
    return subprocess.check_output(["git", "-C", str(folder), *args])


def metadata(weights):
    vocabulary = json.loads((ROOT / "tools" / "prism" / "scratch-model.json").read_bytes())
    for key, path in delivery.SCHEMA_FILES.items():
        vocabulary[key] = delivery.digest(ROOT / path)
    vocabulary["checkpoint_sha256"] = hashlib.sha256(b"test checkpoint").hexdigest()
    schema = {item["id"]: item for item in json.loads(
        (ROOT / "preset-schema" / "2.0.11.field-values.json").read_bytes())["fields"]}
    offsets = {"continuous": 0, "categorical": 0, "topology": 0}
    positions = {}
    for index, item in enumerate(vocabulary["outputs"]):
        kind = item["kind"]
        positions[item["id"]] = {"kind": kind, "active_index": index, "offset": offsets[kind]}
        offsets[kind] += len(item["choices"]) if kind != "continuous" else 1
        if kind == "continuous":
            field = schema.get(item["id"], {})
            for key, source in (("min", "rawMin"), ("max", "rawMax"), ("default", "default")):
                if key not in item and field.get(source) is not None:
                    item[key] = field[source]
    vocabulary["model"] = {
        "format": "onnx", "opset": 17, "file": "model.onnx", "sha256": delivery.digest(weights),
        "bytes": weights.stat().st_size, "positions": positions,
        "inputs": {"features": ["batch", 200, 2, 128], "valid_frames": ["batch"]},
        "outputs": {"continuous": [offsets["continuous"]], "categorical_logits": [offsets["categorical"]],
                    "topology_logits": [offsets["topology"]], "active_logits": [len(positions)]}}
    return vocabulary


def git_manifest(repository, output, canonical):
    shutil.copyfile(ROOT / ".gitattributes", repository / ".gitattributes")
    git(repository, "init", "-q")
    relative = "tools/prism/" + delivery.MANIFEST
    git(repository, "add", ".gitattributes", relative)
    if (output / delivery.PIN).exists():
        git(repository, "add", "tools/prism/" + delivery.PIN)
    assert canonical == git(repository, "show", ":" + relative)
    git(repository, "-c", "user.name=Test", "-c", "user.email=test@example.com",
        "commit", "-qm", "fixture")
    assert canonical == git(repository, "show", "HEAD:" + relative)


class ScratchDeliveryTests(unittest.TestCase):
    def test_missing_pin_and_invalid_pin_never_enable_delivery(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "tools" / "prism") as folder:
            directory = Path(folder)
            with self.assertRaises(FileNotFoundError):
                delivery.verify(directory)
            (directory / delivery.PIN).write_text(json.dumps({
                "schemaVersion": 1, "id": "prism-scratch-match", "delivery": "download"}))
            with self.assertRaisesRegex(ValueError, "pin is invalid"):
                delivery.verify(directory)

    def test_missing_export_does_not_create_output(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "tools" / "prism") as folder:
            directory = Path(folder)
            with self.assertRaises(FileNotFoundError):
                delivery.pin(directory / "missing", directory / "output")
            self.assertFalse((directory / "output").exists())

    def test_vocabulary_is_not_a_trained_model(self):
        vocabulary = json.loads((ROOT / "tools" / "prism" / "scratch-model.json").read_bytes())
        with self.assertRaisesRegex(ValueError, "metadata hashes"):
            delivery.check_manifest(vocabulary)

    def test_crlf_pin_and_verify_survive_git_commit_and_checkout(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "tools" / "prism") as folder:
            base = Path(folder)
            source, repository = base / "source", base / "repo"
            source.mkdir()
            repository.mkdir()
            weights = source / "model.onnx"
            weights.write_bytes(b"mocked ONNX contract fixture")
            data = metadata(weights)
            original = json.dumps(data, indent=2).replace("\n", "\r\n").encode("utf-8")
            canonical = original.replace(b"\r\n", b"\n")
            (source / "manifest.json").write_bytes(original)
            output = repository / "tools" / "prism"
            with patch.object(delivery, "check_onnx") as contract:
                pin = delivery.pin(source, output)
                self.assertEqual(original, (source / "manifest.json").read_bytes())
                self.assertEqual(canonical, (output / delivery.MANIFEST).read_bytes())
                self.assertEqual(hashlib.sha256(canonical).hexdigest(), pin["manifest_sha256"])
                self.assertNotEqual(hashlib.sha256(original).hexdigest(), pin["manifest_sha256"])
                git_manifest(repository, output, canonical)
                for setting in ("false", "true"):
                    checkout = base / ("checkout-" + setting)
                    git(base, "-c", "core.autocrlf=" + setting, "clone", "-q", "--no-hardlinks",
                        str(repository), str(checkout))
                    folder = checkout / "tools" / "prism"
                    shutil.copyfile(weights, folder / delivery.MODEL)
                    self.assertEqual(canonical, (folder / delivery.MANIFEST).read_bytes())
                    self.assertEqual(pin, delivery.verify(folder))
                    (folder / delivery.MANIFEST).write_bytes(original)
                    with self.assertRaisesRegex(ValueError, "must use LF"):
                        delivery.verify(folder)
                self.assertEqual(4, contract.call_count)

    def test_rejects_wrong_schema_and_vocabulary_with_valid_looking_hashes(self):
        weights = ROOT / "tools" / "prism" / "model.onnx"
        data = metadata(weights)
        delivery.check_manifest(data)
        for key in delivery.SCHEMA_FILES:
            changed = dict(data, **{key: "0" * 64})
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "unsupported"):
                delivery.check_manifest(changed)
        changed = json.loads(json.dumps(data))
        changed["outputs"][0]["choices"][0] = "unsupported"
        with self.assertRaisesRegex(ValueError, "vocabulary differs"):
            delivery.check_manifest(changed)

    def test_accepts_bundled_model_but_rejects_mixed_schema_revisions(self):
        folder = ROOT / "tools" / "prism"
        delivery.verify(folder)
        data = json.loads((folder / delivery.MANIFEST).read_bytes())
        for key in ("schema_sha256", "field_schema_sha256"):
            mixed = dict(data, **{key: delivery.digest(ROOT / delivery.SCHEMA_FILES[key])})
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "unsupported"):
                delivery.check_manifest(mixed)

    def test_native_contract_keeps_both_checkout_hashes_and_vocabulary_order(self):
        native = (ROOT / "src" / "app" / "PrismJointMatch.cpp").read_text()
        helper = native.split("bool scratchSchemaHashes", 1)[1].split("std::string assetIdentity", 1)[0]
        actual = set(re.findall(r"[0-9a-f]{64}", helper))
        current = set().union(*(delivery.supported_hashes(path) for path in delivery.SCHEMA_FILES.values()))
        self.assertEqual(actual, current | delivery.TRAINING_DOCUMENT | delivery.TRAINING_FIELDS)
        array = native.split("std::array<std::pair<std::string_view, int>, 58>", 1)[1].split("}};", 1)[0]
        actual = [(key, int(width)) for key, width in re.findall(r'\{"([^"]+)", (\d+)\}', array)]
        vocabulary = json.loads((ROOT / "tools" / "prism" / "scratch-model.json").read_bytes())
        self.assertEqual(actual, [(item["id"], len(item.get("choices", []))) for item in vocabulary["outputs"]])

    def test_rejects_factory_model_even_when_scratch_metadata_hash_matches(self):
        weights = ROOT / "tools" / "prism" / "model.onnx"
        data = metadata(weights)
        with tempfile.TemporaryDirectory(dir=ROOT / "tools" / "prism") as folder:
            base = Path(folder)
            source, output = base / "source", base / "output"
            source.mkdir()
            (source / "manifest.json").write_text(json.dumps(data))
            shutil.copyfile(weights, source / "model.onnx")
            with self.assertRaisesRegex(ValueError, "ONNX tensor contract differs"):
                delivery.pin(source, output)
            self.assertFalse(output.exists())
            output.mkdir()
            manifest = (source / "manifest.json").read_bytes()
            (output / delivery.MANIFEST).write_bytes(manifest)
            shutil.copyfile(weights, output / delivery.MODEL)
            pin = {"schemaVersion": 1, "id": "prism-scratch-match", "version": data["version"],
                   "delivery": "bundled", "fileName": delivery.MODEL, "sha256": data["model"]["sha256"],
                   "sizeBytes": data["model"]["bytes"], "manifest": delivery.MANIFEST,
                   "manifest_sha256": hashlib.sha256(manifest).hexdigest(),
                   "checkpoint_sha256": data["checkpoint_sha256"]}
            (output / delivery.PIN).write_text(json.dumps(pin))
            with self.assertRaisesRegex(ValueError, "ONNX tensor contract differs"):
                delivery.verify(output)

    @unittest.skipUnless(os.environ.get("SOLSTICE_PRISM_SCRATCH_PILOT"), "requires a real scratch pilot export")
    def test_real_scratch_pilot_and_crlf_pin_survive_git_checkout(self):
        pilot = Path(os.environ["SOLSTICE_PRISM_SCRATCH_PILOT"])
        data = json.loads((pilot / "manifest.json").read_bytes())
        delivery.check_manifest(data)
        delivery.check_onnx(pilot / "model.onnx")
        if importlib.util.find_spec("onnxruntime"):
            import numpy as np
            import onnxruntime as ort
            options = ort.SessionOptions()
            options.intra_op_num_threads = 2
            session = ort.InferenceSession(str(pilot / "model.onnx"), options, providers=["CPUExecutionProvider"])
            result = session.run(None, {"features": np.zeros((1, 200, 2, 128), dtype=np.float32),
                                        "valid_frames": np.array([200], dtype=np.int64)})
            self.assertEqual(["CPUExecutionProvider"], session.get_providers())
            self.assertEqual([(1, 40), (1, 42), (1, 20), (1, 58)], [value.shape for value in result])
            self.assertTrue(all(np.isfinite(value).all() for value in result))
        with tempfile.TemporaryDirectory(dir=ROOT / "tools" / "prism") as folder:
            base = Path(folder)
            source, repository = base / "source", base / "repo"
            source.mkdir()
            repository.mkdir()
            original = (pilot / "manifest.json").read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
            canonical = original.replace(b"\r\n", b"\n")
            (source / "manifest.json").write_bytes(original)
            shutil.copyfile(pilot / "model.onnx", source / "model.onnx")
            output = repository / "tools" / "prism"
            pin = delivery.pin(source, output)
            self.assertEqual(original, (source / "manifest.json").read_bytes())
            self.assertEqual(canonical, (output / delivery.MANIFEST).read_bytes())
            self.assertNotEqual(hashlib.sha256(original).hexdigest(), pin["manifest_sha256"])
            git_manifest(repository, output, canonical)
            for setting in ("false", "true"):
                checkout = base / ("checkout-" + setting)
                git(base, "-c", "core.autocrlf=" + setting, "clone", "-q", "--no-hardlinks",
                    str(repository), str(checkout))
                folder = checkout / "tools" / "prism"
                shutil.copyfile(pilot / "model.onnx", folder / delivery.MODEL)
                self.assertEqual(canonical, (folder / delivery.MANIFEST).read_bytes())
                self.assertEqual(pin, delivery.verify(folder))
                (folder / delivery.MANIFEST).write_bytes(original)
                with self.assertRaisesRegex(ValueError, "must use LF"):
                    delivery.verify(folder)

    def test_package_and_installer_include_only_pinned_artifacts(self):
        package = (ROOT / "tools" / "release" / "package.ps1").read_text()
        installer = (ROOT / "tools" / "release" / "solstice.iss").read_text()
        build = (ROOT / "src" / "app" / "CMakeLists.txt").read_text()
        for name in (delivery.PIN, delivery.MANIFEST, delivery.MODEL):
            self.assertIn(name, package)
            self.assertIn(name, installer)
            self.assertIn(name, build)
        self.assertIn("if ($scratchBundled)", package)
        self.assertIn("#ifdef PrismScratchBundled", installer)
        self.assertIn("if(EXISTS ${solstice_scratch_model_pin})", build)
        self.assertIn("verify --directory $prismStagePath", package)


if __name__ == "__main__":
    unittest.main()
