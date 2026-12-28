import importlib.util
import unittest
from pathlib import Path
from unittest import mock


spec = importlib.util.spec_from_file_location(
    "prism_pipeline", Path(__file__).with_name("pipeline.py"))
pipeline = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pipeline)


class PipelineTests(unittest.TestCase):
    def test_trains_from_pooled_features_without_separation(self):
        data = Path("dataset")
        features = data / "factory-data"
        output = Path("output")
        with mock.patch.object(Path, "is_dir", side_effect=[True, False]):
            with mock.patch.object(pipeline, "run") as run:
                pipeline.main(["--data", str(data), "--out", str(output)])
        run.assert_called_once_with(
            Path(__file__).with_name("train.py"),
            "--dataset", features,
            "--feature-mode", "pooled",
            "--output", output)

    def test_uses_separated_features_when_present(self):
        with mock.patch.object(Path, "is_dir", side_effect=[True, True]):
            with mock.patch.object(pipeline, "run") as run:
                pipeline.main(["--data", "dataset", "--out", "output"])
        run.assert_called_once_with(
            Path(__file__).with_name("train.py"),
            "--dataset", Path("dataset") / "factory-data",
            "--feature-mode", "pooled",
            "--output", Path("output"),
            "--augmentation", Path("dataset") / "factory-separated")

    def test_missing_feature_folder_is_explicit(self):
        with mock.patch.object(Path, "is_dir", return_value=False):
            with self.assertRaisesRegex(
                    SystemExit,
                    "missing required dataset folder: factory-data"):
                pipeline.main(["--data", "dataset", "--out", "output"])


if __name__ == "__main__":
    unittest.main()
