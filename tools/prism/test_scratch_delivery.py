import json
from pathlib import Path
import tempfile
import unittest

import scratch_delivery as delivery


ROOT = Path(__file__).resolve().parents[2]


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
