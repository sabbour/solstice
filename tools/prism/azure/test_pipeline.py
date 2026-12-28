import importlib.util
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock


spec = importlib.util.spec_from_file_location(
    "prism_pipeline", Path(__file__).with_name("pipeline.py"))
pipeline = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pipeline)


class PipelineTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(
            prefix="prism-pipeline-", dir=Path(__file__).parent)
        self.root = Path(self.temporary.name)
        (self.root / "dataset" / "factory-data").mkdir(parents=True)
        (self.root / "output").mkdir()
        (self.root / "dataset" / "factory-data" / "privacy.json").write_text(
            json.dumps({"binding": "binding-a"}))

    def tearDown(self):
        self.temporary.cleanup()

    def complete(self, *args):
        (self.root / "output" / "labels.json").write_text(
            json.dumps({"classes": 3, "presets": {"0": {}, "2": {}}}))

    def test_trains_from_pooled_features_without_separation(self):
        data = self.root / "dataset"
        features = data / "factory-data"
        output = self.root / "output"
        with mock.patch.object(pipeline, "run", side_effect=self.complete) as run:
            pipeline.main(["--data", str(data), "--out", str(output)])
        run.assert_called_once_with(
            Path(__file__).with_name("train.py"),
            "--dataset", features,
            "--feature-mode", "fine",
            "--output", output)

    def test_uses_separated_features_when_present(self):
        data = self.root / "dataset"
        (data / "factory-separated").mkdir()
        with mock.patch.object(pipeline, "run", side_effect=self.complete) as run:
            pipeline.main(["--data", str(data), "--out",
                           str(self.root / "output")])
        run.assert_called_once_with(
            Path(__file__).with_name("train.py"),
            "--dataset", data / "factory-data",
            "--feature-mode", "fine",
            "--output", self.root / "output",
            "--augmentation", data / "factory-separated")
        self.assertEqual(
            "binding-a",
            json.loads((self.root / "output" / "labels.json").read_text())[
                "dataset_binding"])

    def test_missing_feature_folder_is_explicit(self):
        with mock.patch.object(Path, "is_dir", return_value=False):
            with self.assertRaisesRegex(
                    SystemExit,
                    "missing required dataset folder: factory-data"):
                pipeline.main(["--data", "dataset", "--out", "output"])


if __name__ == "__main__":
    unittest.main()
