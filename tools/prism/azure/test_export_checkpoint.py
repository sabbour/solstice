import importlib.util
import json
import unittest
from pathlib import Path
from unittest import mock

import numpy as np


class ExportCheckpointTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location(
            "prism_export_checkpoint",
            Path(__file__).with_name("export_checkpoint.py"))
        cls.export = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.export)

    def test_max_difference_checks_every_output(self):
        self.assertEqual(
            3.0,
            self.export.max_difference(
                [np.zeros(1), np.zeros(1)],
                [np.zeros(1), np.asarray([3.0])]))

    def test_max_difference_accepts_matching_mask_values(self):
        values = [np.asarray([-np.inf, 1.0])]
        self.assertEqual(
            0.0, self.export.max_difference(values, values))

    def test_sanitized_assets_hash_private_identities(self):
        assets = {"keep": 0, "sampler:private-id": 1}
        self.assertEqual(
            ["keep", "sampler"],
            [key.split(":", 1)[0] for key in
             self.export.sanitized_assets(assets)])
        self.assertNotIn(
            "private-id", json.dumps(self.export.sanitized_assets(assets)))

    def test_sample_input_rejects_an_empty_dataset(self):
        fake = {
            "feature_mode": "fine",
            "classes": 1,
            "stem_set": "other",
        }
        with mock.patch.object(Path, "glob", return_value=[]):
            with self.assertRaisesRegex(ValueError, "no feature shards"):
                self.export.sample_inputs(
                    fake, Path(__file__).parent)


if __name__ == "__main__":
    unittest.main()
