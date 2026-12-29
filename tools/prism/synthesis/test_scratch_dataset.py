import gzip
import json
from pathlib import Path
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch

import numpy as np

import lab
import scratch_dataset as data


class ScratchDataTests(unittest.TestCase):
    def test_independent_labels_schema_and_native_unison(self):
        rows = [data.label(68, index, .1) for index in range(100)]
        self.assertEqual(rows, [data.label(68, index, .1) for index in range(100)])
        self.assertNotEqual(rows[0], data.label(69, 0, .1))
        self.assertEqual(len({str(row["theta"]) for row in rows}), len(rows))
        self.assertEqual({row["theta"]["unison"] for row in rows}, {1, 2, 3, 4, 5})
        self.assertEqual({row["theta"]["wave"] for row in rows}, set(lab.WAVES))
        for row in rows:
            data.validate_ops(row["ops"], data.schema())
            self.assertFalse(row["validated"])
            raw = next(float(op[2]) for op in row["ops"] if op[:2] == ["param", "Source 1 Wavetable Unison"])
            self.assertEqual(1 + round(raw * 4), row["theta"]["unison"])
        self.assertTrue(any(row["theta"]["noise"] for row in rows))
        self.assertTrue(any(row["theta"]["filter"] not in ("off", "LP12", "LP24", "BP", "HP12") for row in rows))
        self.assertEqual(len(next(item for item in data.contract() if item["id"] == "Filter 1 Type")["choices"]), 15)
        self.assertTrue(any(row["theta"]["lfo"] != "none" for row in rows))
        self.assertTrue(any(row["theta"]["chorus"] or row["theta"]["delay"] or row["theta"]["reverb"] for row in rows))

    def test_family_patch_and_render_plans_do_not_leak(self):
        rows = [data.label(68, index, .1) for index in range(200)]
        groups = {row["split"] for row in rows}
        self.assertEqual(groups, {"train", "validation"})
        self.assertEqual({row["split"] for row in rows if row["theta"]["wave"] == "pulse"}, {"validation"})
        self.assertEqual(len({row["patch"] for row in rows}), len(rows))
        for group in groups:
            selected = [row for row in rows if row["split"] == group]
            self.assertEqual({plan["pitch"] for row in selected for plan in row["plans"]}, set(data.PITCHES[group]))
            self.assertEqual({plan["velocity"] for row in selected for plan in row["plans"]}, set(data.VELOCITIES[group]))
            self.assertEqual({row["split"] for row in selected}, {group})
            for row in selected:
                self.assertEqual(len({plan["seed"] for plan in row["plans"]}), 3)
                for plan in row["plans"]:
                    self.assertEqual(plan["frames"], 96000)
                    self.assertEqual(plan["notes"][0][0], plan["pitch"])
                    self.assertLess(plan["notes"][-1][2], 2)
        self.assertFalse(set(data.PITCHES["train"]) & set(data.PITCHES["validation"]))
        self.assertFalse(set(data.VELOCITIES["train"]) & set(data.VELOCITIES["validation"]))
        self.assertEqual(rows, [data.label(68, index, .1) for index in range(200)])

    def test_masks_and_fixed_effect_slots(self):
        theta = lab.default_theta()
        theta.update(spread=0, lfo_shape=3, unison=5, filter="LP12", lfo="cutoff",
                     lfodepth=.4, delay=.3, reverb=.2)
        ops = data.operations(theta)
        data.validate_ops(ops, data.schema())
        self.assertIn(["effect", 2, "SimpleDelay"], ops)
        self.assertIn(["effect", 3, "RoomReverb"], ops)
        self.assertFalse(data.masks(theta)["effects"]["1"])
        self.assertTrue(data.masks(theta)["effects"]["2"])
        self.assertTrue(data.masks(theta)["routes"]["LFO 1:0->Filter 1:0"])
        self.assertFalse(data.masks(theta)["routes"]["LFO 1:0->Source 1:2"])
        self.assertTrue(data.masks(theta)["fields"]["Source 1 Wavetable Stereo Spread"])
        self.assertFalse(data.masks(theta)["fields"]["Envelope 2:0->Filter 1:0"])
        with self.assertRaisesRegex(ValueError, "outside"):
            data.validate_ops([["param", "Source 1 Level", "2"]], data.schema())

    def test_document_controls_override_requested_draws(self):
        document = (data.ROOT / "test-data/equator2-2.0.11/init-mpe.equatorpreset").read_text()
        document = document.replace('<SLOT0 id="51e4c29db49544c3970d13482978978b" name="Digital"/>',
                                    '<SLOT0 id="pulse"/>')
        document = document.replace('id="Source 1 Wavetable Unison" value="0.0"',
                                    'id="Source 1 Wavetable Unison" value="0.75"')
        document = document.replace('id="Source 1 Wavetable Stereo Spread" value="0.0"',
                                    'id="Source 1 Wavetable Stereo Spread" value="0.6"')
        theta, fields = data.document_label(document)
        self.assertEqual(theta["wave"], "pulse")
        self.assertEqual(theta["unison"], 4)
        self.assertEqual(theta["spread"], .6)
        self.assertTrue(data.masks(theta)["fields"]["Source 1 Wavetable Stereo Spread"])
        self.assertEqual(fields["Source 1 Wavetable Unison"], "0.75")

    def test_plans_only_resumes_and_crosses_shards(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            output = Path(temporary) / "outside"
            with patch.object(data, "ROOT", Path(temporary) / "repo"):
                args = SimpleNamespace(output=output, start=99, count=3, shard_size=100, seed=68,
                                       validation_fraction=.1, plans_only=True, verify=False, render=False)
                data.generate(args)
                data.generate(args)
            paths = sorted((output / "documents").glob("*.json.gz"))
            self.assertEqual(len(paths), 2)
            rows = [row for path in paths for row in data.read_json(path)]
            self.assertEqual([row["patch"] for row in rows], [99, 100, 101])
            self.assertTrue(all(not row["validated"] for row in rows))
            models = [row for path in sorted(output.glob("[0-9]*.json")) for row in data.read_json(path)]
            self.assertEqual([row["patch"] for row in models], [99, 99, 99, 100, 100, 100, 101, 101, 101])
            self.assertTrue(all(row["valid"] == 100 and row["values"]["Source 1 Wavetable Unison"] in ("1", "2", "3", "4", "5")
                                for row in models))
            self.assertEqual({item["id"] for item in data.contract()}, set(models[0]["active"]))
            self.assertEqual(len(data.contract()), 56)

    def test_native_render_reuses_document_seed_and_feature_masks(self):
        row = data.label(68, 0, .1)
        document = (data.ROOT / "test-data/equator2-2.0.11/init-mpe.equatorpreset").read_text()
        document = document.replace('<SLOT0 id="51e4c29db49544c3970d13482978978b" name="Digital"/>',
                                    f'<SLOT0 id="{row["theta"]["wave"]}"/>')
        document = document.replace('id="Source 1 Wavetable Unison" value="0.0"',
                                    f'id="Source 1 Wavetable Unison" value="{(row["theta"]["unison"] - 1) / 4}"')
        calls = []
        class Renderer:
            def render(self, ops, notes, frames, **kwargs):
                calls.append((ops, notes, frames, kwargs))
                if kwargs.get("save"):
                    kwargs["save"].write_text(document)
                return np.full((frames, 2), .1, dtype=np.float32)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            output = Path(temporary)
            (output / "probe").mkdir()
            arrays = data.render(Renderer(), row, output, True)
        self.assertTrue(row["validated"])
        self.assertTrue(row["document_sha256"])
        self.assertEqual(len(arrays), 3)
        self.assertEqual(arrays[0][0].shape, (200, 2, 128))
        self.assertEqual(arrays[0][1].shape, (200, 16))
        self.assertEqual(sum(arrays[0][2]), 100)
        self.assertEqual(len(calls), 6)
        self.assertEqual(calls[0][3]["seed"], row["plans"][0]["seed"])
        self.assertEqual(calls[1][3]["seed"], row["plans"][0]["seed"])
        self.assertEqual(calls[2][0], [])


if __name__ == "__main__":
    unittest.main()
