import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

import scratch_delivery as delivery


ROOT = Path(__file__).resolve().parents[2]


def git(folder, *args):
    return subprocess.check_output(["git", "-C", str(folder), *args])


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

    def test_crlf_export_manifest_keeps_its_pin_after_git_commit_and_checkout(self):
        vocabulary = json.loads((ROOT / "tools" / "prism" / "scratch-model.json").read_bytes())
        vocabulary["schema_sha256"] = "a" * 64
        vocabulary["field_schema_sha256"] = "b" * 64
        vocabulary["vocabulary_sha256"] = "c" * 64
        vocabulary["checkpoint_sha256"] = "d" * 64
        # The tracked model is a local byte fixture; Git in this test records only the manifest and pin.
        weights = ROOT / "tools" / "prism" / "model.onnx"
        offsets = {"continuous": 0, "categorical": 0, "topology": 0}
        positions = {}
        for index, item in enumerate(vocabulary["outputs"]):
            kind = item["kind"]
            positions[item["id"]] = {"kind": kind, "active_index": index, "offset": offsets[kind]}
            offsets[kind] += len(item["choices"]) if kind != "continuous" else 1
        vocabulary["model"] = {
            "format": "onnx", "opset": 17, "file": "model.onnx", "sha256": delivery.digest(weights),
            "bytes": weights.stat().st_size, "positions": positions,
            "inputs": {"features": ["batch", 200, 2, 128], "valid_frames": ["batch"]},
            "outputs": {"continuous": [offsets["continuous"]], "categorical_logits": [offsets["categorical"]],
                        "topology_logits": [offsets["topology"]], "active_logits": [len(positions)]}}
        original = json.dumps(vocabulary, indent=2).replace("\n", "\r\n").encode("utf-8")
        canonical = original.replace(b"\r\n", b"\n")
        with tempfile.TemporaryDirectory(dir=ROOT / "tools" / "prism") as folder:
            base = Path(folder)
            source, repository = base / "source", base / "repo"
            source.mkdir()
            repository.mkdir()
            (source / "manifest.json").write_bytes(original)
            shutil.copyfile(weights, source / "model.onnx")
            output = repository / "tools" / "prism"
            pin = delivery.pin(source, output)
            self.assertEqual(original, (source / "manifest.json").read_bytes())
            self.assertEqual(canonical, (output / delivery.MANIFEST).read_bytes())
            self.assertNotEqual(hashlib.sha256(original).hexdigest(), pin["manifest_sha256"])
            self.assertEqual(hashlib.sha256(canonical).hexdigest(), pin["manifest_sha256"])
            shutil.copyfile(ROOT / ".gitattributes", repository / ".gitattributes")
            git(repository, "init", "-q")
            relative = "tools/prism/" + delivery.MANIFEST
            git(repository, "add", ".gitattributes", relative, "tools/prism/" + delivery.PIN)
            self.assertEqual(canonical, git(repository, "show", ":" + relative))
            git(repository, "-c", "user.name=Test", "-c", "user.email=test@example.com",
                "commit", "-qm", "fixture")
            self.assertEqual(canonical, git(repository, "show", "HEAD:" + relative))
            for setting in ("false", "true"):
                checkout = base / ("checkout-" + setting)
                git(base, "-c", "core.autocrlf=" + setting, "clone", "-q", "--no-hardlinks",
                    str(repository), str(checkout))
                folder = checkout / "tools" / "prism"
                self.assertEqual(canonical, (folder / delivery.MANIFEST).read_bytes())
                shutil.copyfile(weights, folder / delivery.MODEL)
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
