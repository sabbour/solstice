import importlib.util
import json
import os
import shutil
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

import numpy as np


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
            Path(__file__).with_name("train_and_export.py"),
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
            Path(__file__).with_name("train_and_export.py"),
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

    def test_missing_binding_stops_before_training(self):
        data = self.root / "dataset"
        (data / "factory-data" / "privacy.json").write_text("{}")
        with mock.patch.object(pipeline, "run") as run:
            with self.assertRaisesRegex(SystemExit, "missing required dataset binding"):
                pipeline.main(["--data", str(data), "--out",
                               str(self.root / "output")])
        run.assert_not_called()

    @unittest.skipUnless(
        (Path(os.environ.get(
            "PRISM_IMPL_FOLDER",
            Path(__file__).resolve().parents[3])) /
         "tools" / "prism" / "synthesis" / "train.py").exists(),
        "requires the repository PRISM training source")
    def test_runner_pipeline_reaches_actual_train_rows(self):
        impl = Path(os.environ.get(
            "PRISM_IMPL_FOLDER",
            Path(__file__).resolve().parents[3]))
        train_source = impl / "tools" / "prism" / "synthesis"
        azure = types.ModuleType("azure")
        identity = types.ModuleType("azure.identity")
        identity.ManagedIdentityCredential = object
        blob = types.ModuleType("azure.storage.blob")
        blob.BlobServiceClient = object
        storage = types.ModuleType("azure.storage")
        with mock.patch.dict(sys.modules, {
                "azure": azure,
                "azure.identity": identity,
                "azure.storage": storage,
                "azure.storage.blob": blob,
        }):
            spec = importlib.util.spec_from_file_location(
                "prism_runner", Path(__file__).with_name("runner.py"))
            runner = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(runner)

        downloaded = self.root / "download"
        work = self.root / "runner-work"
        for name in ("data", "code", "out"):
            (work / name).mkdir(parents=True, exist_ok=True)
        feature_source = downloaded / "data" / "factory-data"
        feature_source.mkdir(parents=True)
        np.savez(
            feature_source / "0000.npz",
            features=np.ones((1, 2, 2, 3), dtype=np.float16),
            grids=np.ones((1, 128), dtype=np.uint8),
            features_other=np.full((1, 2, 2, 3), 2, dtype=np.float16),
            features_combined=np.full((1, 2, 2, 3), 3, dtype=np.float16))
        (feature_source / "0000.json").write_text(json.dumps([{
            "preset": 0, "class_id": 0, "variant": 0,
        }]))
        (feature_source / "privacy.json").write_text(json.dumps({
            "binding": "binding-runner",
        }))
        code_source = downloaded / "code"
        code_source.mkdir(parents=True)
        shutil.copy2(Path(__file__).with_name("pipeline.py"),
                     code_source / "pipeline.py")
        shutil.copy2(Path(__file__).with_name("train_and_export.py"),
                     code_source / "train_and_export.py")
        (code_source / "export_checkpoint.py").write_text(
            "import json\n"
            "from pathlib import Path\n"
            "def export(checkpoint, dataset, output):\n"
            "    target = Path(output) / 'parity.json'\n"
            "    target.write_text(json.dumps({'checkpoint': str(checkpoint), "
            "'dataset': str(dataset), 'verified': True}))\n")
        (code_source / "train.py").write_text(
            "import argparse, importlib.util, json, sys\n"
            "from pathlib import Path\n"
            f"sys.path.insert(0, {str(train_source)!r})\n"
            "spec = importlib.util.spec_from_file_location("
            "'real_prism_train', Path(" + repr(str(train_source)) +
            ") / 'train.py')\n"
            "real_train = importlib.util.module_from_spec(spec)\n"
            "spec.loader.exec_module(real_train)\n"
            "def main():\n"
            "    parser = argparse.ArgumentParser()\n"
            "    parser.add_argument('--dataset', type=Path, required=True)\n"
            "    parser.add_argument('--output', type=Path, required=True)\n"
            "    parser.add_argument('--feature-mode', default='fine')\n"
            "    parser.add_argument('--stem-set', default='other')\n"
            "    parser.add_argument('--augmentation', type=Path)\n"
            "    args = parser.parse_args()\n"
            "    rows = real_train.rows("
            "args.dataset, args.feature_mode, args.stem_set)\n"
            "    feature = rows[0][1].get().tolist()\n"
            "    args.output.mkdir(parents=True, exist_ok=True)\n"
            "    (args.output / 'labels.json').write_text(json.dumps({"
            "'classes': 1, 'presets': {'0': {}}, 'assets': {}, "
            "'feature': feature, 'dataset': str(args.dataset)}))\n")

        def download(client, container, prefix, target):
            shutil.copytree(downloaded / container, target, dirs_exist_ok=True)

        environment = {
            "AZURE_CLIENT_ID": "client",
            "PRISM_STORAGE_ACCOUNT": "account",
            "PRISM_RUN_ID": "run",
            "PRISM_DATASET": "dataset",
            "PRISM_CODE": "code",
            "PRISM_ENTRY": "pipeline.py",
            "PRISM_ARGS": "--stem-set combined",
            "PRISM_SYNC_SECONDS": "3600",
        }
        with mock.patch.dict(os.environ, environment), \
                mock.patch.object(runner, "WORK", work), \
                mock.patch.object(runner, "DATA", work / "data"), \
                mock.patch.object(runner, "CODE", work / "code"), \
                mock.patch.object(runner, "OUT", work / "out"), \
                mock.patch.object(runner, "service", return_value=object()), \
                mock.patch.object(runner, "download", side_effect=download), \
                mock.patch.object(runner, "upload"), \
                mock.patch.object(runner, "gpu_name", return_value="test"):
            with self.assertRaisesRegex(SystemExit, "^0$"):
                runner.main()

        labels = json.loads((work / "out" / "labels.json").read_text())
        self.assertEqual("binding-runner", labels["dataset_binding"])
        self.assertEqual(
            str(work / "data" / "factory-data"), labels["dataset"])
        self.assertEqual(3, labels["feature"][0][0][0])
        parity = json.loads((work / "out" / "parity.json").read_text())
        self.assertTrue(parity["verified"])
        self.assertEqual(
            str(work / "data" / "factory-data"), parity["dataset"])


if __name__ == "__main__":
    unittest.main()
