import unittest

from repair_dataset import validation_variants


class RepairDatasetTests(unittest.TestCase):
    def test_keeps_every_class_in_train_and_validation(self):
        rows = [
            {"class_id": 7, "variant": 0},
            {"class_id": 7, "variant": 59},
            {"class_id": 12, "variant": 0},
            {"class_id": 12, "variant": 71},
        ]

        held = validation_variants(rows)

        self.assertTrue(all(
            any(row["variant"] not in held[row["class_id"]]
                for row in rows if row["class_id"] == class_id)
            for class_id in held))
        self.assertEqual({71}, held[12])
        self.assertEqual({59}, held[7])

    def test_preserves_sparse_original_class_ids(self):
        self.assertEqual(
            {104, 901}, set(validation_variants([
                {"class_id": 104, "variant": 0},
                {"class_id": 104, "variant": 60},
                {"class_id": 901, "variant": 0},
                {"class_id": 901, "variant": 60},
            ])))


if __name__ == "__main__":
    unittest.main()
