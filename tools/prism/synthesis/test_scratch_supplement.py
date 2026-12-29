import json
from pathlib import Path
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch

import lab
import scratch_dataset as data
import scratch_supplement as supplement
from test_scratch_dataset import FakeRenderer, fake_render


def generate(output, start, count, plans=True, supplement_name=None):
    args = SimpleNamespace(output=output, start=start, count=count, shard_size=100, seed=68,
                           validation_fraction=.1, plans_only=plans, verify=False, render=False,
                           workers=1, supplement=supplement_name)
    data.generate(args)


class ScratchSupplementTests(unittest.TestCase):
    def test_reserved_identity_and_frozen_base_split(self):
        self.assertEqual(data.SUPPLEMENTS["pulse-v1"]["start"], 500000)
        self.assertEqual(data.SUPPLEMENTS["pulse-v1"]["end"], 501200)
        self.assertEqual(data.BASE_END, 500000)
        pulse = next(index for index in range(100) if data.label(68, index, .1)["theta"]["wave"] == "pulse")
        self.assertEqual(data.label(68, pulse, .1)["split"], "validation")
        self.assertEqual(data.label(68, pulse, .1, 2)["split"], "validation")
        self.assertNotIn("supplement", data.manifest(68, .1))
        self.assertNotIn("parameter_fingerprint", data.label(68, pulse, .1))
        self.assertEqual(data.manifest(68, .1, "pulse-v1")["supplement"]["base_reserved"], [0, 500000])
        for index in (499999, 501200):
            with self.subTest(index=index), self.assertRaisesRegex(ValueError, "outside"):
                data.label(68, index, .1, supplement="pulse-v1")

    def test_train_only_pulse_reuses_training_plans_and_redraws(self):
        for index in (500000, 500001, 500037, 501199):
            row = data.label(68, index, .1, supplement="pulse-v1")
            self.assertEqual(row, data.label(68, index, .1, supplement="pulse-v1"))
            self.assertEqual(row["split"], "train")
            self.assertEqual(row["family"], "wavetable:pulse")
            self.assertEqual(row["theta"]["wave"], "pulse")
            self.assertEqual(row["plans"], data.plans(68, index, "train"))
            self.assertEqual([plan["pitch"] for plan in row["plans"]], [48, 60, 72])
            self.assertEqual([plan["velocity"] for plan in row["plans"]], [48, 80, 112])
            self.assertEqual([plan["notes"] for plan in row["plans"]],
                             [[[48, .1, 1.0]], [[60, .1, 1.0]], [[72, .1, 1.0]]])
            self.assertNotIn("parameter_fingerprint", data.model_rows([row])[0])
            for attempt in range(1, 8):
                retry = data.label(68, index, .1, attempt, "pulse-v1")
                self.assertEqual(retry["theta"]["wave"], "pulse")
                self.assertEqual(retry["split"], "train")
                self.assertEqual(retry["plans"], row["plans"])
                self.assertEqual(retry["parameter_fingerprint"], data.parameter_fingerprint(retry["ops"]))

    def test_entire_supplement_has_unique_patches_and_parameters(self):
        rows = [data.label(68, index, .1, supplement="pulse-v1") for index in range(500000, 501200)]
        self.assertEqual(len(rows), 1200)
        self.assertEqual(len({row["patch"] for row in rows}), 1200)
        self.assertEqual(len({row["parameter_fingerprint"] for row in rows}), 1200)
        self.assertEqual({row["split"] for row in rows}, {"train"})
        self.assertEqual({row["family"] for row in rows}, {"wavetable:pulse"})

    def test_fingerprints_exclude_wave_and_keep_all_other_parameters(self):
        row = data.label(68, 500000, .1, supplement="pulse-v1")
        other = [list(op) for op in row["ops"]]
        other[0][2] = "sine"
        self.assertEqual(data.parameter_fingerprint(other), row["parameter_fingerprint"])
        other[1][2] = "0.8765432"
        self.assertNotEqual(data.parameter_fingerprint(other), row["parameter_fingerprint"])
        self.assertNotEqual(row["parameter_fingerprint"],
                            data.label(68, 500001, .1, supplement="pulse-v1")["parameter_fingerprint"])

    def test_redraw_preserves_supplement_and_existing_energy_policy(self):
        row = data.label(68, 500000, .1, supplement="pulse-v1")
        attempts = []
        def render(renderer, candidate, output, verify):
            attempts.append(candidate)
            if len(attempts) == 1:
                raise data.UnusableAudio(candidate, 0, "quiet", 1e-5, 1e-5)
            return []
        with patch.object(data, "render", side_effect=render):
            result, arrays = data.render_patch(None, row, Path("."), False, 68, .1, supplement="pulse-v1")
        self.assertEqual(arrays, [])
        self.assertEqual([item["draw_attempt"] for item in attempts], [0, 1])
        self.assertEqual(result["split"], "train")
        self.assertEqual(result["theta"]["wave"], "pulse")
        self.assertEqual(result["draw_rejections"][0]["reason"], "quiet")
        self.assertEqual(result["parameter_fingerprint"], data.parameter_fingerprint(result["ops"]))
        self.assertEqual(data.ENERGY_POLICY, {"version": 1, "peak_exclusive": 1e-6, "note_rms_min": 1e-4,
                                              "scope": "stereo RMS over note intervals", "max_draw_attempts": 8})

    def test_generator_manifest_and_cross_shard_resume(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "supplement"
            with patch.object(data, "ROOT", root / "repo"):
                generate(output, 500099, 3, supplement_name="pulse-v1")
                generate(output, 500099, 3, supplement_name="pulse-v1")
                with self.assertRaisesRegex(ValueError, "patch range must fit in 0..199999"):
                    generate(output, 500099, 3)
                with self.assertRaisesRegex(ValueError, "patch range must fit in 500000..501199"):
                    generate(root / "invalid", 501200, 1, supplement_name="pulse-v1")
            self.assertEqual(supplement.check(output), {"patches": 3, "start": 500099, "end": 500102,
                                                       "parameter_fingerprints": 3, "split": "train",
                                                       "family": "pulse"})
            self.assertEqual(data.read_json(output / "manifest.json")["supplement"],
                             data.read_json(output / "supplement.json"))
            self.assertEqual(sorted(path.name for path in (output / "completion").iterdir()),
                             ["005000.json", "005001.json"])

    def test_overlap_check_and_frozen_base_are_read_only(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, output = root / "base", root / "supplement"
            with patch.object(data, "ROOT", root / "repo"):
                generate(base, 0, 100)
                generate(output, 500000, 2, supplement_name="pulse-v1")
            base_rows = data.read_json(base / "documents" / "000000.json.gz")
            source = (base / "documents" / "000000.json.gz").read_bytes()
            self.assertEqual(supplement.check(output, [base])["patches"], 2)
            with self.assertRaisesRegex(ValueError, "no native document shards"):
                supplement.check(output, [root / "missing"])
            duplicate = data.read_json(output / "documents" / "005000.json.gz")[0]
            base_rows[0]["ops"] = duplicate["ops"]
            data.write_json(base / "documents" / "000000.json.gz", base_rows)
            with self.assertRaisesRegex(ValueError, "parameters overlap"):
                supplement.check(output, [base])
            self.assertEqual(len(data.read_json(base / "documents" / "000000.json.gz")), 100)
            self.assertNotEqual((base / "documents" / "000000.json.gz").read_bytes(), source)

    def test_native_metadata_required_for_check_and_package(self):
        import scratch_model
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "supplement"
            with patch.object(data, "ROOT", root / "repo"):
                generate(output, 500000, 2, supplement_name="pulse-v1")
            native = output / "manifest.json"
            sidecar = output / "supplement.json"
            original, identity = native.read_bytes(), sidecar.read_bytes()
            contract = scratch_model.vocabulary()
            for name, expected in (("native-missing", "missing native scratch supplement metadata"),
                                   ("native-mismatch", "scratch supplement manifests differ"),
                                   ("sidecar-missing", "missing scratch supplement manifest"),
                                   ("sidecar-mismatch", "invalid scratch supplement manifest")):
                with self.subTest(name=name):
                    native.write_bytes(original)
                    sidecar.write_bytes(identity)
                    if name == "native-missing":
                        value = data.read_json(native)
                        value.pop("supplement")
                        data.write_json(native, value)
                    elif name == "native-mismatch":
                        value = data.read_json(native)
                        value["supplement"]["end"] = 501201
                        data.write_json(native, value)
                    elif name == "sidecar-missing":
                        sidecar.unlink()
                    else:
                        value = data.read_json(sidecar)
                        value["start"] = 499999
                        data.write_json(sidecar, value)
                    with self.assertRaisesRegex(ValueError, expected):
                        supplement.check(output)
                    target = root / name
                    with self.assertRaisesRegex(ValueError, expected):
                        supplement.package(output, target, contract, 500000, 500002)
                    self.assertFalse(target.exists())
            native.write_bytes(original)
            sidecar.write_bytes(identity)
            native.unlink()
            with self.assertRaisesRegex(ValueError, "missing scratch dataset manifest"):
                supplement.check(output)

    def test_range_packaging_selects_nonzero_shards_and_preserves_identity(self):
        import scratch_model
        import scratch_transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output, package = root / "supplement", root / "package"
            renderer = FakeRenderer()
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render", side_effect=fake_render):
                generate(output, 500000, 2, plans=False, supplement_name="pulse-v1")
                generate(output, 500100, 2, plans=False, supplement_name="pulse-v1")
            contract = scratch_model.vocabulary()
            result = supplement.package(output, package, contract, 500100, 500102)
            self.assertEqual(list(result["shards"]), ["005001"])
            self.assertEqual(result["shards"]["005001"]["start"], 500100)
            self.assertEqual(result["shards"]["005001"]["end"], 500102)
            self.assertEqual(data.read_json(package / "supplement.json"), data.supplement_manifest("pulse-v1"))
            self.assertEqual(data.read_json(package / "supplement-native-manifest.json"), data.read_json(output / "manifest.json"))
            self.assertNotIn("supplement", data.read_json(package / "manifest.json"))
            transfer = scratch_transfer.read_transfer(package, contract)
            self.assertEqual(transfer["shards"]["005001"]["start"], 500100)
            self.assertEqual([row["patch"] for row in data.read_json(package / "005001.json.gz")],
                             [500100, 500100, 500100, 500101, 500101, 500101])
            with self.assertRaisesRegex(ValueError, "cuts through"):
                supplement.package(output, root / "cut", contract, 500101, 500102)
            self.assertFalse((root / "cut").exists())
            (output / "supplement.json").unlink()
            with self.assertRaisesRegex(ValueError, "missing scratch supplement manifest"):
                supplement.package(output, root / "missing", contract, 500100, 500102)
            self.assertFalse((root / "missing").exists())


if __name__ == "__main__":
    unittest.main()
