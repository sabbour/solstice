import hashlib
import json
import os
from pathlib import Path
import unittest
import urllib.request


MANIFEST = Path(__file__).with_name("deformer-runtime.json")
PYTORCH = "https://download-r2.pytorch.org/whl/"
VIRTUALENV = (
    "https://raw.githubusercontent.com/pypa/virtualenv/"
    "03815342726b1a8b33b55b5057bfd46b1d6b74c1/"
    "src/virtualenv/seed/wheels/embed/"
)
WHEELS = {
    "filelock": ("filelock-3.19.1-py3-none-any.whl",
                 "d38e30481def20772f5baf097c122c3babc4fcdb7e14e57049eb9d88c6dc017d", 15988),
    "fsspec": ("fsspec-2025.9.0-py3-none-any.whl",
               "530dc2a2af60a414a832059574df4a6e10cce927f6f4a78209390fe38955cfb7", 199289),
    "jinja2": ("jinja2-3.1.6-py3-none-any.whl",
               "85ece4451f492d0c13c5dd7c13a64681a86afae63a5f347908daf103ce6d2f67", 134899),
    "markupsafe": ("MarkupSafe-3.0.2-cp312-cp312-win_amd64.whl",
                   "8e06879fc22a25ca47312fbe7c8264eb0b662f6db27cb2d3bbbc74b1df4b9b87", 15601),
    "mpmath": ("mpmath-1.3.0-py3-none-any.whl",
               "a0b2b9fe80bbcd81a6647ff13108738cfb482d481d826cc0e02f5b35e5c88d2c", 536198),
    "networkx": ("networkx-3.5-py3-none-any.whl",
                 "0030d386a9a06dee3565298b4a734b68589749a544acbb6c412dc9e2489ec6ec", 2034406),
    "sympy": ("sympy-1.13.3-py3-none-any.whl",
              "54612cf55a62755ee71824ce692986f23c88ffa77207b30c1368eda4a7060f73", 6189483),
    "typing-extensions": ("typing_extensions-4.15.0-py3-none-any.whl",
                          "f0fa19c6845758ab08074a0cfa8b7aecb71c999ca73d62883bc25cc018c4e548", 44614),
    "setuptools": ("setuptools-80.9.0-py3-none-any.whl",
                   "062d34222ad13e0cc312a4c02d73f059e86a4acbfbdea8f8f76b28c99f306922", 1201486),
}


class DeFormerRuntimeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
        cls.wheels = {wheel["name"]: wheel for wheel in cls.manifest["wheels"]}

    def test_public_sources_keep_exact_pins_and_cache_paths(self):
        self.assertEqual(self.manifest["id"], "deformer-s-cpu-x64-1")
        self.assertEqual(len(self.manifest["wheels"]), 11)
        for name, (filename, digest, size) in WHEELS.items():
            with self.subTest(name=name):
                wheel = self.wheels[name]
                base = VIRTUALENV if name == "setuptools" else PYTORCH
                self.assertEqual(wheel["url"], base + filename)
                self.assertEqual(wheel["fileName"], filename)
                self.assertEqual(wheel["version"], filename.split("-")[1])
                self.assertEqual(wheel["sha256"], digest)
                self.assertEqual(wheel["sizeBytes"], size)
                self.assertEqual(
                    Path("models") / self.manifest["id"] / "wheels" / filename,
                    Path("models") / "deformer-s-cpu-x64-1" / "wheels" / filename,
                )

    def test_unmodified_numpy_and_torch_sources(self):
        numpy = self.wheels["numpy"]
        self.assertEqual(numpy["url"], "https://files.pythonhosted.org/packages/36/fa/"
                         "8c9210162ca1b88529ab76b41ba02d433fd54fecaf6feb70ef9f124683f1/"
                         "numpy-2.2.6-cp312-cp312-win_amd64.whl")
        self.assertEqual(numpy["sha256"],
                         "c1f9540be57940698ed329904db803cf7a402f3fc200bfe599334c9bd84a40b2")
        self.assertEqual(numpy["sizeBytes"], 12614190)
        torch = self.wheels["torch"]
        self.assertEqual(torch["url"], "https://download-r2.pytorch.org/whl/cpu/"
                         "torch-2.9.1%2Bcpu-cp312-cp312-win_amd64.whl")
        self.assertEqual(torch["sha256"],
                         "a4e06b4f441675d26b462123c8a83e77c55f1ec8ebc081203be2db1ea8054add")
        self.assertEqual(torch["sizeBytes"], 110856378)

    @unittest.skipUnless(os.environ.get("PRISM_TEST_WHEEL_DOWNLOADS") == "1",
                         "set PRISM_TEST_WHEEL_DOWNLOADS=1 to fetch public wheels")
    def test_public_wheel_bytes_match_pins(self):
        for name, (filename, digest, size) in WHEELS.items():
            with self.subTest(name=name):
                wheel = self.wheels[name]
                with urllib.request.urlopen(wheel["url"], timeout=30) as response:
                    data = response.read()
                self.assertEqual(len(data), size)
                self.assertEqual(hashlib.sha256(data).hexdigest(), digest)


if __name__ == "__main__":
    unittest.main()
