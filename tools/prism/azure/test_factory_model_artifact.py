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


ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / "model.onnx"
PIN = ROOT / "factory-match-model.json"
LABELS = ROOT / "factory-match-labels.json"
PACKAGE = Path(__file__).resolve().parents[3] / "tools" / "release"


def git(folder, *args, input=None):
    return subprocess.check_output(["git", "-C", str(folder), *args], input=input)


def verify_package(folder):
    powershell = shutil.which("pwsh") or shutil.which("powershell")
    return subprocess.run(
        [powershell, "-NoProfile", "-File", str(PACKAGE / "verify-prism-factory-model.ps1"),
         "-Directory", str(folder)], capture_output=True, text=True)


def fields(data):
    position = 0

    def varint():
        nonlocal position
        value = 0
        shift = 0
        while position < len(data):
            byte = data[position]
            position += 1
            value |= (byte & 127) << shift
            if not byte & 128:
                return value
            shift += 7
        raise ValueError("invalid protobuf varint")

    while position < len(data):
        key = varint()
        field, wire = key >> 3, key & 7
        if wire == 0:
            value = varint()
        elif wire == 2:
            size = varint()
            value = data[position:position + size]
            position += size
            if len(value) != size:
                raise ValueError("invalid protobuf field length")
        elif wire in (1, 5):
            size = 8 if wire == 1 else 4
            value = data[position:position + size]
            position += size
        else:
            raise ValueError("unsupported protobuf wire type")
        yield field, wire, value


def text(value):
    return value.decode("utf-8") if isinstance(value, bytes) else ""


def inspect_model(data):
    strings = []
    external = []
    string_tensors = 0
    metadata = 0
    training = 0

    def attributes(value):
        for field, wire, item in fields(value):
            if field in (1, 4, 13) and wire == 2:
                strings.append(text(item))
            elif field == 12 and wire == 2:
                strings.append(text(item))
            elif field in (18, 20, 21, 22) and wire == 2:
                for nested_field, nested_wire, nested in fields(item):
                    if nested_field in (1, 4, 13) and nested_wire == 2:
                        strings.append(text(nested))

    for field, wire, value in fields(data):
        if field in (2, 3, 4, 6) and wire == 2:
            strings.append(text(value))
        elif field == 14 and wire == 2:
            metadata += 1
        elif field == 20 and wire == 2:
            training += 1
        elif field == 7 and wire == 2:
            for graph_field, graph_wire, graph_value in fields(value):
                if graph_field in (2, 10) and graph_wire == 2:
                    strings.append(text(graph_value))
                elif graph_field == 16 and graph_wire == 2:
                    metadata += 1
                elif graph_field == 1 and graph_wire == 2:
                    for node_field, node_wire, node_value in fields(graph_value):
                        if node_field in (1, 2, 3, 4, 6, 7, 8) and node_wire == 2:
                            strings.append(text(node_value))
                        elif node_field == 5 and node_wire == 2:
                            attributes(node_value)
                        elif node_field == 9 and node_wire == 2:
                            metadata += 1
                elif graph_field in (11, 12, 13) and graph_wire == 2:
                    for info_field, info_wire, info_value in fields(graph_value):
                        if info_field in (1, 3) and info_wire == 2:
                            strings.append(text(info_value))
                elif graph_field == 5 and graph_wire == 2:
                    for tensor_field, tensor_wire, tensor_value in fields(graph_value):
                        if tensor_field in (8, 12) and tensor_wire == 2:
                            strings.append(text(tensor_value))
                        if tensor_field == 6 and tensor_wire == 2:
                            string_tensors += 1
                        if tensor_field == 13 and tensor_wire == 2:
                            external.append(tensor_value)
                        if tensor_field == 14 and tensor_wire == 0 and tensor_value == 1:
                            external.append(b"external")
                elif graph_field == 15 and graph_wire == 2:
                    external.append(b"sparse")
    return strings, external, string_tensors, metadata, training


class FactoryModelArtifactTests(unittest.TestCase):
    def test_bundled_model_pin_and_safe_metadata(self):
        pin = json.loads(PIN.read_text())
        labels = json.loads(LABELS.read_text())
        self.assertEqual("bundled", pin["delivery"])
        self.assertNotIn("url", pin)
        self.assertEqual(labels["model_sha256"], pin["sha256"])
        self.assertEqual(labels["model_size"], pin["sizeBytes"])
        self.assertEqual(labels["model_version"], pin["version"])
        self.assertEqual(hashlib.sha256(LABELS.read_bytes()).hexdigest(), pin["labels_sha256"])
        self.assertEqual(1042, len(labels["presets"]))
        self.assertEqual(0, labels["assets"]["keep"])
        for key in set(labels["assets"]) - {"keep"}:
            self.assertIsNotNone(re.fullmatch(r"(wavetable|sampler):[0-9a-f]{64}", key))
        with MODEL.open("rb") as stream:
            self.assertEqual(pin["sha256"], hashlib.file_digest(stream, "sha256").hexdigest())
        self.assertEqual(pin["sizeBytes"], MODEL.stat().st_size)
        self.assertTrue(all(set(row) == {"sha256"} for row in labels["presets"].values()))
        self.assertTrue(all(key not in labels for key in (
            "feature_binding", "render_hashes", "render_binding_sha256",
            "corrected_asset_variations")))

    def test_build_and_installer_include_the_bundled_model(self):
        repo = Path(__file__).resolve().parents[3]
        for relative in ("src/app/CMakeLists.txt", "tools/release/package.ps1",
                         "tools/release/solstice.iss", "tools/release/test-package.ps1"):
            text = (repo / relative).read_text()
            self.assertIn("model.onnx", text)
        package = (repo / "tools/release/package.ps1").read_text()
        self.assertIn("verify-prism-factory-model.ps1", package)
        self.assertIn("-Directory $prismStagePath", package)

    def test_labels_checkout_is_lf_for_both_git_settings(self):
        relative = "tools/prism/factory-match-labels.json"
        expected = LABELS.read_bytes()
        self.assertNotIn(b"\r", expected)
        self.assertTrue(expected.endswith(b"\n"))
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            folder = Path(temporary)
            git(folder, "init", "-q")
            target = folder / relative
            target.parent.mkdir(parents=True)
            shutil.copyfile(ROOT.parents[1] / ".gitattributes", folder / ".gitattributes")
            target.write_bytes(expected)
            git(folder, "-c", "core.autocrlf=true", "add", ".gitattributes", relative)
            self.assertEqual(expected, git(folder, "show", ":" + relative))
            for setting in ("false", "true"):
                with self.subTest(core_autocrlf=setting):
                    git(folder, "config", "core.autocrlf", setting)
                    target.unlink()
                    git(folder, "checkout-index", "-a", "-f")
                    self.assertEqual(expected, target.read_bytes())
                    self.assertIn(b"eol: lf", git(folder, "check-attr", "eol", "--", relative))
                    self.assertEqual(expected, git(folder, "show", ":" + relative))

    @unittest.skipUnless(shutil.which("pwsh") or shutil.which("powershell"), "requires PowerShell")
    def test_package_verifies_both_checkouts_and_rejects_crlf(self):
        relative = "tools/prism/factory-match-labels.json"
        expected = LABELS.read_bytes()
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            folder = Path(temporary)
            git(folder, "init", "-q")
            target = folder / relative
            target.parent.mkdir(parents=True)
            shutil.copyfile(ROOT.parents[1] / ".gitattributes", folder / ".gitattributes")
            target.write_bytes(expected)
            git(folder, "add", ".gitattributes", relative)
            stage = folder / "stage"
            stage.mkdir()
            shutil.copyfile(PIN, stage / PIN.name)
            shutil.copyfile(MODEL, stage / MODEL.name)
            for setting in ("false", "true"):
                with self.subTest(core_autocrlf=setting):
                    git(folder, "config", "core.autocrlf", setting)
                    target.unlink()
                    git(folder, "checkout-index", "-a", "-f")
                    shutil.copyfile(target, stage / LABELS.name)
                    result = verify_package(stage)
                    self.assertEqual(0, result.returncode, result.stderr)
            (stage / LABELS.name).write_bytes(expected.replace(b"\n", b"\r\n"))
            result = verify_package(stage)
            self.assertNotEqual(0, result.returncode)
            self.assertIn("labels must use LF line endings", result.stderr)
            changed = expected.replace(b"Filter 1 Cutoff", b"Filter 2 Cutoff", 1)
            self.assertNotEqual(expected, changed)
            (stage / LABELS.name).write_bytes(changed)
            result = verify_package(stage)
            self.assertNotEqual(0, result.returncode)
            self.assertIn("labels checksum does not match its pin", result.stderr)

    def test_model_has_no_private_strings_external_data_or_embedded_audio(self):
        data = MODEL.read_bytes()
        strings, external, string_tensors, metadata, training = inspect_model(data)
        self.assertFalse(external)
        self.assertEqual(0, string_tensors)
        self.assertEqual(0, metadata)
        self.assertEqual(0, training)
        for value in strings:
            self.assertIsNone(re.search(
                r"[A-Za-z]:[\\/]|/Users/|/home/|Factory Library|\.equatorpreset|"
                r"\.roliinstrument|\.wav|\.mp3|hf_|ROLI|preset_name|audio_sha256",
                value, re.IGNORECASE))
        for signature in (b"RIFF", b"ROLI", b"ID3"):
            self.assertNotIn(signature, b"\0".join(value.encode() for value in strings))
        self.assertIsNone(re.search(rb"RIFF....WAVE", data, re.DOTALL))
        self.assertIsNone(re.search(rb"ID3[\x02-\x04]\x00[\x00-\x1f][\x00-\x7f]{4}", data))
        private = os.environ.get("PRISM_PRIVATE_LABEL_MAP")
        if private:
            saved = json.loads(Path(private).read_text())
            names = [row.get("name", "") for row in saved["presets"].values()]
            names.extend(Path(row["relative"]).stem for row in saved["assets"].values()
                         if "relative" in row)
            for name in names:
                if len(name) >= 6:
                    self.assertFalse(any(name.casefold() in value.casefold() for value in strings))
                elif len(name) >= 4:
                    self.assertFalse(any(name.casefold() == value.casefold() for value in strings))

    @unittest.skipUnless(importlib.util.find_spec("onnxruntime"), "requires ONNX Runtime")
    def test_bundled_model_tensor_contract(self):
        import onnxruntime as ort
        import numpy as np
        session = ort.InferenceSession(str(MODEL), providers=["CPUExecutionProvider"])
        self.assertEqual(
            [("features", "tensor(float)", ["batch", 200, 2, 128]),
             ("notes", "tensor(float)", ["batch", "frames", 128]),
             ("proposed_class", "tensor(int64)", ["batch"])],
            [(item.name, item.type, item.shape) for item in session.get_inputs()])
        self.assertEqual(
            [("class_logits", "tensor(float)", ["batch", 1835]),
             ("slot_logits", "tensor(float)", ["batch", 7]),
             ("asset_logits", "tensor(float)", ["batch", 573]),
             ("edits", "tensor(float)", ["batch", 78]),
             ("choices", "tensor(float)", ["batch", 4, 15])],
            [(item.name, item.type, item.shape) for item in session.get_outputs()])
        labels = json.loads(LABELS.read_text())
        outputs = session.run(None, {
            "features": np.zeros((1, 200, 2, 128), dtype=np.float32),
            "notes": np.zeros((1, 40, 128), dtype=np.float32),
            "proposed_class": np.zeros((1,), dtype=np.int64),
        })
        for output in outputs[:4]:
            self.assertTrue(np.isfinite(output).all())
        for index, values in enumerate(labels["categorical"].values()):
            width = len(values)
            self.assertTrue(np.isfinite(outputs[4][0, index, :width]).all())
            self.assertTrue(np.isneginf(outputs[4][0, index, width:]).all())


if __name__ == "__main__":
    unittest.main()
