import importlib.util
import unittest
from pathlib import Path
from unittest import mock


spec = importlib.util.spec_from_file_location(
    "prism_pipeline", Path(__file__).with_name("pipeline.py"))
pipeline = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pipeline)


class PipelineTests(unittest.TestCase):
    def test_trains_from_rendered_feature_folders(self):
        data = Path("dataset")
        features = data / "factory-data"
        separated = data / "factory-separated"
        output = Path("output")
        with mock.patch.object(
                pipeline, "require_directory",
                side_effect=[features, separated]) as require:
            with mock.patch.object(pipeline, "run") as run:
                pipeline.main(["--data", str(data), "--out", str(output)])
        self.assertEqual(
            [mock.call(data, "factory-data"),
             mock.call(data, "factory-separated")],
            require.call_args_list)
        run.assert_called_once_with(
            Path(__file__).with_name("train.py"),
            "--dataset", features,
            "--augmentation", separated,
            "--output", output)

    def test_missing_separated_features_is_explicit(self):
        with mock.patch.object(Path, "is_dir", side_effect=[True, False]):
            with self.assertRaisesRegex(
                    SystemExit,
                    "missing required dataset folder: factory-separated"):
                pipeline.main(["--data", "dataset", "--out", "output"])


if __name__ == "__main__":
    unittest.main()
