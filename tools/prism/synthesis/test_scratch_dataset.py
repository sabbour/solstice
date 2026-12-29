import gzip
import json
import os
from pathlib import Path
import re
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch

import numpy as np

import lab
import scratch_dataset as data
import scratch_model as model


def args(output, count=2, start=0, plans_only=False, **extra):
    return SimpleNamespace(output=output, start=start, count=count, shard_size=100, seed=68,
                           validation_fraction=.1, plans_only=plans_only, verify=extra.pop("verify", False), render=False, workers=1,
                           **extra)


class FakeRenderer:
    def __init__(self, capabilities=None):
        self.value = {"seed": True} if capabilities is None else capabilities
        self.closed = False

    def capabilities(self):
        return self.value

    def close(self):
        self.closed = True


def fake_render(renderer, row, output, verify):
    row["validated"] = True
    row["document"] = "generated"
    row["document_sha256"] = data.digest(b"generated")
    for plan in row["plans"]:
        plan.update(audio_peak=.1, audio_note_rms=.05)
        if row["split"] == "evaluation" and verify:
            plan.update(audio_sha256=data.digest(b"native"), replay_sha256=data.digest(b"native"))
    return [(np.zeros((200, 2, 128), dtype=np.float16), np.zeros((200, 16), dtype=np.uint8),
             np.arange(200) < 100) for _ in row["plans"]]


def document_for(row):
    document = (data.ROOT / "test-data/equator2-2.0.11/init-mpe.equatorpreset").read_text()
    document = document.replace('<SLOT0 id="51e4c29db49544c3970d13482978978b" name="Digital"/>',
                                f'<SLOT0 id="{row["theta"]["wave"]}"/>')
    values = {"Source 1 Wavetable Unison": (row["theta"]["unison"] - 1) / 4,
              "Source 1 Wavetable Position": row["theta"]["position"],
              "Filter 1 Enabled": int(row["theta"]["filter"] != "off"),
              "Filter 1 Drive": row["theta"]["drive"]}
    if row["theta"]["filter"] != "off":
        values["Filter 1 Type"] = next(item["raw"] for item in data.schema()["Filter 1 Type"]["enum"]
                                        if item["label"] == row["theta"]["filter"])
    for name, value in values.items():
        document = re.sub(rf'(<PARAM id="{name}" value=")[^"]*', lambda match: match[1] + str(value), document)
    return document


class ScratchDataTests(unittest.TestCase):
    def test_holdout_ranges_families_and_unseen_note_plans(self):
        for part in ("pilot", "acceptance"):
            start, end = data.HOLDOUT[part]
            rows = [data.label(68, index, .1, holdout=data.HOLDOUT_VERSION) for index in range(start, end)]
            self.assertEqual(len(rows), 60 if part == "pilot" else 6000)
            self.assertEqual(len({row["theta"]["wave"] for row in rows}), 6)
            self.assertEqual(len({row["parameter_fingerprint"] for row in rows}), len(rows))
            for index, row in enumerate(rows):
                ident = start + index
                self.assertEqual(row["split"], "evaluation")
                self.assertEqual(row["theta"]["wave"], data.WAVES[ident % 6])
                self.assertEqual(row["family"], "wavetable:" + data.WAVES[ident % 6])
                self.assertEqual(row["plans"], data.plans(68, ident, "evaluation", data.HOLDOUT_VERSION))
                for plan, notes in zip(row["plans"], data.HOLDOUT_NOTES):
                    self.assertEqual(plan["notes"], [list(note) for note in notes])
                    self.assertEqual(plan["velocity"], 100)
                    self.assertEqual(plan["frames"], 96000)
                    self.assertEqual(plan["seed"], data.holdout_seed(68, ident, plan["plan"], data.HOLDOUT["render_seed_domain"]))
                self.assertEqual(row["plans"][0]["notes"], [[50, .12, 1.02]])
                self.assertEqual(row["plans"][1]["notes"], [[62, .20, .50], [65, .78, 1.18]])
                self.assertEqual(row["plans"][2]["notes"], [[74, .10, .32], [71, .52, .75], [76, .94, 1.30]])
        for ident in (599999, 600060, 600999, 607000):
            with self.assertRaisesRegex(ValueError, "outside the waveform holdout"):
                data.label(68, ident, .1, holdout=data.HOLDOUT_VERSION)
        self.assertEqual(data.label(68, 600000, .1)["split"], data.split(68, 600000, data.patch(68, 600000), .1))
        self.assertNotEqual(data.label(68, 600000, .1, holdout=data.HOLDOUT_VERSION)["theta"],
                            data.label(68, 600000, .1)["theta"])

    def test_holdout_redraw_forces_wave_before_position_and_keeps_plans(self):
        for ident in range(600000, 600006):
            initial = data.label(68, ident, .1, holdout=data.HOLDOUT_VERSION)
            for attempt in range(1, 4):
                row = data.label(68, ident, .1, attempt, holdout=data.HOLDOUT_VERSION)
                self.assertEqual(row["split"], "evaluation")
                self.assertEqual(row["theta"]["wave"], initial["theta"]["wave"])
                self.assertEqual(row["plans"], initial["plans"])
                self.assertEqual(row["parameter_fingerprint"], data.parameter_fingerprint(row["ops"]))
                if initial["theta"]["wave"] != "scratch-morph":
                    self.assertEqual(row["theta"]["position"], 0)
                else:
                    self.assertGreater(row["theta"]["position"], 0)
                    self.assertLess(row["theta"]["position"], 1)
        ident = 600005
        row = data.label(68, ident, .1, holdout=data.HOLDOUT_VERSION)
        def reject(renderer, candidate, output, verify):
            candidate["validated"] = True
            if candidate["draw_attempt"] == 0:
                raise data.UnusableAudio(candidate, 1, "quiet", .1, 0)
            return []
        with patch.object(data, "render", side_effect=reject):
            result, _ = data.render_patch(None, row, Path("."), False, 68, .1, holdout=data.HOLDOUT_VERSION)
        self.assertEqual(result["draw_attempt"], 1)
        self.assertEqual(result["plans"], row["plans"])
        self.assertEqual(result["theta"]["wave"], "scratch-morph")

    def test_holdout_generation_resumes_and_checks_native_baseline(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "holdout"
            with patch.object(data, "ROOT", root / "repo"):
                result = data.generate(args(output, start=600000, count=6, plans_only=True, holdout=data.HOLDOUT_VERSION))
                data.generate(args(output, start=600000, count=6, plans_only=True, holdout=data.HOLDOUT_VERSION))
            self.assertEqual(result["unique_parameters"], 6)
            self.assertFalse(result["baseline_coverage_complete"])
            manifest = data.read_json(output / "manifest.json")
            self.assertEqual(manifest["version"], data.HOLDOUT_VERSION)
            self.assertEqual(manifest["purpose"], "evaluation-only")
            self.assertEqual(manifest["split"], "evaluation")
            self.assertEqual(data.read_json(output / "holdout.json"), data.HOLDOUT)
            marker = data.read_json(output / "completion" / "006000.json")
            self.assertEqual(marker["version"], data.HOLDOUT_VERSION)
            rows = data.read_json(output / "006000.json.gz")
            self.assertEqual({row["split"] for row in rows}, {"evaluation"})
            native = root / "native"
            native.mkdir()
            native_manifest = data.manifest(68, .1)
            data.write_json(native / "manifest.json", native_manifest)
            (native / "documents").mkdir()
            (native / "completion").mkdir()
            row = data.label(68, 1, .1)
            row["validated"] = True
            row.update(document="native baseline", document_sha256=data.digest(b"native baseline"))
            data.write_json(native / "documents" / "000000.json.gz", [row])
            document = native / "documents" / "000000.json.gz"
            marker = dict(version=data.VERSION, mode="render", start=1, end=2, seed=68,
                          schema_sha256=native_manifest["schema_sha256"], feature_contract=data.feature_contract(), probe_sha256="a" * 64,
                          files={"documents/000000.json.gz": data.file_digest(document)})
            data.write_json(native / "completion" / "000000.json", marker)
            self.assertEqual(data.check_holdout(output, [native], native=False, exact=False)["baseline_patches"], 1)
            with self.assertRaisesRegex(ValueError, "plans-only.*no native render completion"):
                data.check_holdout(output, [native], start=600000, end=600006)
            row["ops"] = data.read_json(output / "documents" / "006000.json.gz")[0]["ops"]
            data.write_json(document, [row])
            marker["files"]["documents/000000.json.gz"] = data.file_digest(document)
            data.write_json(native / "completion" / "000000.json", marker)
            with self.assertRaisesRegex(ValueError, "parameters overlap"):
                data.check_holdout(output, [native], native=False, exact=False)
            document.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "document hash differs"):
                data.check_holdout(output, [native], native=False, exact=False)
            (native / "completion" / "000000.json").unlink()
            with self.assertRaisesRegex(ValueError, "missing native baseline completion"):
                data.check_holdout(output, [native], native=False, exact=False)

    def test_native_baseline_fingerprints_require_document_proof_without_feature_archive(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            native = root / "native"
            (native / "documents").mkdir(parents=True)
            (native / "completion").mkdir()
            data.write_json(native / "manifest.json", data.manifest(68, .1))
            row = data.label(68, 1, .1)
            row["validated"] = True
            row.update(document="native baseline", document_sha256=data.digest(b"native baseline"))
            document = native / "documents" / "000000.json.gz"
            marker = native / "completion" / "000000.json"
            def write():
                data.write_json(document, [row])
                data.write_json(marker, dict(version=data.VERSION, mode="render", start=1, end=2, seed=68,
                    schema_sha256=data.manifest(68, .1)["schema_sha256"], feature_contract=data.feature_contract(),
                    probe_sha256="a" * 64, files={"documents/000000.json.gz": data.file_digest(document)}))
            write()
            self.assertEqual(data.native_fingerprints(native), {1: data.parameter_fingerprint(row["ops"])})
            self.assertFalse((native / "000000.npz").exists())
            row.pop("document")
            write()
            with self.assertRaisesRegex(ValueError, "native document hash differs"):
                data.native_fingerprints(native)
            row["document"] = "native baseline"
            row["document_sha256"] = "f" * 64
            write()
            with self.assertRaisesRegex(ValueError, "native document hash differs"):
                data.native_fingerprints(native)
            row["document_sha256"] = data.digest(b"native baseline")
            row["validated"] = False
            write()
            with self.assertRaisesRegex(ValueError, "native document is not validated"):
                data.native_fingerprints(native)

    def test_holdout_native_replay_and_render_shards_keep_evaluation(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "holdout"
            renderer = FakeRenderer()
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render", side_effect=fake_render):
                result = data.generate(args(output, start=600000, count=1, holdout=data.HOLDOUT_VERSION, verify=True))
            self.assertTrue(result["rendered"])
            self.assertTrue(result["verified"])
            self.assertEqual(result["unique_parameters"], 1)
            self.assertEqual(data.check_holdout(output, start=600000, end=600001)["patches"], 1)
            row = data.read_json(output / "documents" / "006000.json.gz")[0]
            self.assertEqual(row["split"], "evaluation")
            self.assertTrue(row["validated"])
            self.assertEqual({plan["audio_peak"] for plan in row["plans"]}, {.1})
            self.assertTrue(all(plan["replay_sha256"] == plan["audio_sha256"] for plan in row["plans"]))
            with self.assertRaisesRegex(ValueError, "patch IDs differ"):
                data.check_holdout(output)
            with self.assertRaisesRegex(ValueError, "outside the requested part"):
                data.check_holdout(output, part="acceptance")
            calls = []
            class Renderer:
                def render(self, ops, notes, frames, **kwargs):
                    calls.append((notes, kwargs))
                    if kwargs.get("save"):
                        kwargs["save"].write_text(document_for(row))
                    return np.full((frames, 2), .1, dtype=np.float32)
            data.render(Renderer(), row, output, True)
            self.assertEqual(len(calls), 6)
            self.assertTrue(all(plan["replay_sha256"] == plan["audio_sha256"] for plan in row["plans"]))
            for index, plan in enumerate(row["plans"]):
                self.assertEqual(calls[index * 2][0], plan["notes"])
                self.assertEqual(calls[index * 2][0], calls[index * 2 + 1][0])
                self.assertEqual(calls[index * 2][1]["velocity"], 100)
                self.assertEqual(calls[index * 2][1]["seed"], plan["seed"])
                self.assertEqual(calls[index * 2 + 1][1]["seed"], plan["seed"])

    def test_native_holdout_check_requires_exact_ids_completion_digests_and_replay(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "holdout"
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=FakeRenderer()), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render", side_effect=fake_render):
                data.generate(args(output, start=600000, count=2, holdout=data.HOLDOUT_VERSION, verify=True))
            with self.assertRaisesRegex(ValueError, "patch IDs differ"):
                data.check_holdout(output, start=600000, end=600003)
            self.assertEqual(data.check_holdout(output, start=600000, end=600002)["patches"], 2)
            prefix = output / "006000"
            marker = data.completion_path(prefix)
            saved = marker.read_bytes()
            marker.unlink()
            with self.assertRaisesRegex(ValueError, "completion shards differ"):
                data.check_holdout(output, start=600000, end=600002)
            marker.write_bytes(saved)
            labels = data.suffix(prefix, ".json.gz")
            original = labels.read_bytes()
            labels.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "completion or digest differs"):
                data.check_holdout(output, start=600000, end=600002)
            labels.write_bytes(original)
            documents = output / "documents" / "006000.json.gz"
            original_documents = documents.read_bytes()
            rows = data.read_json(documents)
            rows[1] = rows[0]
            data.write_json(documents, rows)
            record = data.read_json(marker)
            record["files"]["documents/006000.json.gz"] = data.file_digest(documents)
            data.write_json(marker, record)
            with self.assertRaisesRegex(ValueError, "native document patch identities differ"):
                data.check_holdout(output, start=600000, end=600002)
            documents.write_bytes(original_documents)
            marker.write_bytes(saved)
            rows = data.read_json(documents)
            rows[0]["plans"][1]["replay_sha256"] = "f" * 64
            data.write_json(documents, rows)
            record = data.read_json(marker)
            record["files"]["documents/006000.json.gz"] = data.file_digest(documents)
            data.write_json(marker, record)
            with self.assertRaisesRegex(ValueError, "replay missing or differs"):
                data.check_holdout(output, start=600000, end=600002)
            rows[0]["plans"][1].pop("replay_sha256")
            data.write_json(documents, rows)
            record["files"]["documents/006000.json.gz"] = data.file_digest(documents)
            data.write_json(marker, record)
            with self.assertRaisesRegex(ValueError, "replay missing or differs"):
                data.check_holdout(output, start=600000, end=600002)

    def test_native_holdout_without_replay_is_rejected_then_verified_on_resume(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "holdout"
            calls = []
            def render(renderer, row, output, verify):
                calls.append(verify)
                return fake_render(renderer, row, output, verify)
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=FakeRenderer()), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render", side_effect=render):
                data.generate(args(output, start=600000, count=1, holdout=data.HOLDOUT_VERSION))
                with self.assertRaisesRegex(ValueError, "replay missing or differs"):
                    data.check_holdout(output, start=600000, end=600001)
                data.generate(args(output, start=600000, count=1, holdout=data.HOLDOUT_VERSION, verify=True))
            self.assertEqual(calls, [False, True])
            self.assertEqual(data.check_holdout(output, start=600000, end=600001)["patches"], 1)

    def test_recovered_holdout_transaction_renders_replay_before_reporting_verified(self):
        for initial_mode in ("plans", "render", "verified"):
            with self.subTest(mode=initial_mode), tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
                root = Path(temporary)
                output = root / "holdout"
                calls = []
                def render(renderer, row, output, verify):
                    calls.append(verify)
                    return fake_render(renderer, row, output, verify)
                with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                     patch.object(lab, "Renderer", return_value=FakeRenderer()), patch.object(lab, "LAB", lab.LAB), \
                     patch.object(data, "render", side_effect=render):
                    options = args(output, start=600000, count=1, plans_only=initial_mode == "plans",
                                   holdout=data.HOLDOUT_VERSION, verify=initial_mode == "verified")
                    with patch.object(data, "publish_transaction", side_effect=RuntimeError("interrupted")):
                        with self.assertRaisesRegex(RuntimeError, "interrupted"):
                            data.generate(options)
                    prefix = output / "006000"
                    self.assertTrue(data.transaction_path(prefix).exists())
                    staged = data.read_json(data.transaction_path(prefix))
                    self.assertEqual(staged["completion"]["mode"], "plans" if initial_mode == "plans" else "render")
                    if initial_mode != "plans":
                        staged_rows = data.read_json(output / "transactions" / staged["directory"] / "documents" / "006000.json.gz")
                        self.assertTrue(all(("replay_sha256" in plan) == (initial_mode == "verified")
                                            for row in staged_rows for plan in row["plans"]))
                    result = data.generate(args(output, start=600000, count=1, holdout=data.HOLDOUT_VERSION, verify=True))
                self.assertTrue(result["verified"])
                self.assertEqual(calls, [False, True] if initial_mode == "render" else [True])
                self.assertFalse(data.transaction_path(prefix).exists())
                self.assertEqual(data.check_holdout(output, start=600000, end=600001)["patches"], 1)
                self.assertTrue(all(plan["audio_sha256"] == plan["replay_sha256"]
                                    for row in data.read_json(output / "documents" / "006000.json.gz") for plan in row["plans"]))

    def test_opposite_holdout_part_is_rejected_before_any_publish(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "holdout"
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=FakeRenderer()), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render", side_effect=fake_render):
                data.generate(args(output, start=600000, count=1, holdout=data.HOLDOUT_VERSION, verify=True))
            def snapshot():
                return {path.relative_to(output).as_posix(): path.read_bytes() for path in output.rglob("*") if path.is_file()}
            before = snapshot()
            for plans_only in (True, False):
                with self.subTest(plans_only=plans_only), patch.object(data, "ROOT", root / "repo"), \
                     patch.object(data, "publish_transaction") as publish, patch.object(lab, "Renderer") as renderer:
                    with self.assertRaisesRegex(ValueError, "parts require separate output folders"):
                        data.generate(args(output, start=601000, count=1, plans_only=plans_only,
                                           part="acceptance", holdout=data.HOLDOUT_VERSION))
                    publish.assert_not_called()
                    renderer.assert_not_called()
                self.assertEqual(snapshot(), before)
            self.assertEqual(data.check_holdout(output, start=600000, end=600001)["patches"], 1)

    def test_four_second_features_and_training_mask_keep_the_last_frames(self):
        silence = np.float16(np.log(1e-5))
        frames = np.arange(192000, dtype=np.float32)
        tone = np.sin(2 * np.pi * 440 * frames / 48000).astype(np.float32)
        audio = np.column_stack((tone, tone))
        short = data.features.pooled(audio[:168000], data.FEATURE_BANDS, data.FEATURE_HOP, data.FEATURE_WINDOW)
        full = data.features.pooled(audio, data.FEATURE_BANDS, data.FEATURE_HOP, data.FEATURE_WINDOW)
        self.assertTrue(np.all(short[175:] == silence))
        for frame in (174, 175, 199):
            self.assertGreater(float(full[frame].max()), float(silence))
        self.assertEqual(full.dtype, np.float16)
        extra = np.vstack((audio, [1, 1]))
        np.testing.assert_array_equal(full, data.features.pooled(extra, data.FEATURE_BANDS,
                                                                 data.FEATURE_HOP, data.FEATURE_WINDOW))
        contract = model.vocabulary()
        for length, count in ((0, 0), (96000, 100), (167999, 175), (168000, 175),
                              (168001, 176), (192000, 200), (192001, 200)):
            mask = np.arange(data.features.feature_frames(data.FEATURE_HOP)) * data.FEATURE_HOP < length
            self.assertEqual(int(mask.sum()), count)
            if count:
                self.assertEqual(model.frame_mask(mask, contract)[1], count)

    def test_independent_labels_schema_and_native_unison(self):
        rows = [data.label(68, index, .1) for index in range(100)]
        self.assertEqual(rows, [data.label(68, index, .1) for index in range(100)])
        self.assertNotEqual(rows[0], data.label(69, 0, .1))
        self.assertEqual(len({str(row["theta"]) for row in rows}), len(rows))
        self.assertEqual({row["theta"]["unison"] for row in rows}, {1, 2, 3, 4, 5})
        self.assertEqual({row["theta"]["wave"] for row in rows}, set(data.WAVES))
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

    def test_wavetable_position_and_filter_drive_sample_only_audible_controls(self):
        rows = [data.label(68, index, .1) for index in range(500)]
        self.assertEqual({row["theta"]["filter"] for row in rows if row["theta"]["drive"] > 0},
                         data.DRIVE_FILTERS)
        for row in rows:
            theta = row["theta"]
            values = {op[1]: float(op[2]) for op in row["ops"] if op[0] == "param"}
            self.assertEqual(values["Source 1 Wavetable Morph"], 1)
            for name, field, audible in (("position", "Source 1 Wavetable Position", theta["wave"] == "scratch-morph"),
                                         ("drive", "Filter 1 Drive", theta["filter"] in data.DRIVE_FILTERS)):
                self.assertEqual(row["masks"]["fields"][field], audible)
                self.assertEqual(row["masks"]["controls"][name], audible)
                self.assertEqual(row["active"][field], audible)
                self.assertEqual(field in row["values"], audible)
                if audible:
                    self.assertGreater(theta[name], 0)
                    self.assertLess(theta[name], 1)
                    self.assertAlmostEqual(values[field], theta[name], places=7)
                else:
                    self.assertEqual(theta[name], 0)
                    self.assertEqual(values[field], 0)
        self.assertTrue(any(row["theta"]["wave"] == "scratch-morph" for row in rows))
        self.assertEqual(data.VERSION, "scratch-patch-v3")
        for field in ("Source 1 Wavetable Position", "Filter 1 Drive"):
            self.assertEqual(next(item for item in data.contract() if item["id"] == field),
                             {"id": field, "kind": "continuous", "min": 0, "max": 1})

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

    def test_note_energy_rejects_transients_but_accepts_sustained_audio(self):
        notes = [[60, .1, 1.0]]
        audio = np.zeros((data.FRAMES, 2), dtype=np.float32)
        audio[10000:10007] = 6e-6
        peak, rms = data.audio_energy(audio, notes)
        self.assertGreater(peak, data.MIN_PEAK)
        self.assertLess(rms, data.MIN_NOTE_RMS)
        audio[4800:48000] = 2e-4
        peak, rms = data.audio_energy(audio, notes)
        self.assertGreater(peak, data.MIN_PEAK)
        self.assertGreater(rms, data.MIN_NOTE_RMS)

    def test_redraws_all_plans_keep_ids_splits_seeds_and_saved_labels(self):
        for failed_plan in range(3):
            with self.subTest(plan=failed_plan), tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
                output = Path(temporary)
                (output / "probe").mkdir()
                sentinel = output / "probe" / "003641.equatorpreset"
                sentinel.write_bytes(b"user preset")
                attempts = []
                class Renderer:
                    def render(self, ops, notes, frames, **kwargs):
                        if kwargs.get("save"):
                            attempt = len(attempts)
                            attempts.append(attempt)
                            row = data.label(68, 3641, .1, attempt)
                            kwargs["save"].write_text(document_for(row))
                        attempt = attempts[-1]
                        plan = next(i for i, pitch in enumerate(data.PITCHES["train"]) if pitch == notes[0][0])
                        audio = np.full((frames, 2), .01, dtype=np.float32)
                        if attempt == 0 and plan == failed_plan:
                            audio.fill(0)
                            audio[10000:10007] = 6e-6
                        return audio
                initial = data.label(68, 3641, .1)
                row, arrays = data.render_patch(Renderer(), initial, output, True, 68, .1)
                self.assertEqual(attempts, [0, 1])
                self.assertEqual(row["patch"], 3641)
                self.assertEqual(row["draw_attempt"], 1)
                self.assertEqual(row["draw_rejections"][0]["attempt"], 0)
                self.assertEqual(row["draw_rejections"][0]["plan"], failed_plan)
                self.assertEqual(row["draw_rejections"][0]["reason"], "quiet")
                self.assertAlmostEqual(row["draw_rejections"][0]["peak"], 6e-6, places=12)
                self.assertLess(row["draw_rejections"][0]["note_rms"], data.MIN_NOTE_RMS)
                self.assertEqual(row["split"], initial["split"])
                self.assertEqual([p["seed"] for p in row["plans"]], [p["seed"] for p in initial["plans"]])
                self.assertEqual(row["theta"]["filter"], "SV LP12")
                self.assertTrue(all(p["audio_note_rms"] >= data.MIN_NOTE_RMS for p in row["plans"]))
                self.assertEqual(len(arrays), 3)
                self.assertEqual(data.model_rows([row])[0]["draw_attempt"], 1)
                self.assertEqual(sentinel.read_bytes(), b"user preset")

    def test_redraw_limit_and_silence_remain_bounded(self):
        row = data.label(68, 3641, .1)
        attempts = []
        def reject(renderer, candidate, output, verify):
            attempts.append(candidate["draw_attempt"])
            raise data.UnusableAudio(candidate, 0, "silent", 0.0, 0.0)
        with patch.object(data, "render", side_effect=reject):
            with self.assertRaisesRegex(ValueError, "patch 3641 has no usable draw after 3 attempts"):
                data.render_patch(None, row, Path("."), False, 68, .1, max_attempts=3)
        self.assertEqual(attempts, [0, 1, 2])
        with self.assertRaisesRegex(ValueError, "draw attempts must be positive"):
            data.render_patch(None, row, Path("."), False, 68, .1, max_attempts=0)

    def test_native_silence_stays_rejected_and_invalid_audio_is_not_resampled(self):
        row = data.label(68, 3641, .1)
        class Renderer:
            def render(self, ops, notes, frames, **kwargs):
                if kwargs.get("save"):
                    kwargs["save"].write_text(document_for(row))
                return np.zeros((frames, 2), dtype=np.float32)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            with self.assertRaisesRegex(data.UnusableAudio, "silent native render"):
                data.render(Renderer(), row, Path(temporary), False)
        attempts = []
        def invalid(renderer, candidate, output, verify):
            attempts.append(candidate["draw_attempt"])
            raise ValueError("invalid native render")
        with patch.object(data, "render", side_effect=invalid):
            with self.assertRaisesRegex(ValueError, "invalid native render"):
                data.render_patch(None, row, Path("."), False, 68, .1)
        self.assertEqual(attempts, [0])

    def test_redraws_preserve_held_out_pulse_and_nonpulse_splits(self):
        pulse = next(index for index in range(100) if data.label(68, index, .1)["theta"]["wave"] == "pulse")
        for index in (pulse, 3641):
            initial = data.label(68, index, .1)
            for attempt in range(8):
                row = data.label(68, index, .1, attempt)
                self.assertEqual(row["split"], initial["split"])
                self.assertEqual(row["theta"]["wave"] == "pulse", initial["theta"]["wave"] == "pulse")
                self.assertEqual([p["seed"] for p in row["plans"]], [p["seed"] for p in initial["plans"]])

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
        document = document.replace('id="Filter 1 Drive" value="0.0"',
                                    'id="Filter 1 Drive" value="0.7"')
        document = document.replace('id="Filter 1 Enabled" value="0.0"',
                                    'id="Filter 1 Enabled" value="1.0"')
        document = document.replace('id="Filter 1 Type" value="0.0"',
                                    'id="Filter 1 Type" value="1.0"')
        document = document.replace('<SLOT0 id="pulse"/>', '<SLOT0 id="scratch-morph"/>')
        document = document.replace('id="Source 1 Wavetable Position" value="0.6624744534492493"',
                                    'id="Source 1 Wavetable Position" value="0.8"')
        theta, fields = data.document_label(document)
        self.assertEqual(theta["wave"], "scratch-morph")
        self.assertEqual(theta["unison"], 4)
        self.assertEqual(theta["spread"], .6)
        self.assertEqual(theta["position"], .8)
        self.assertEqual(theta["drive"], .7)
        self.assertEqual(fields["Source 1 Wavetable Position"], "0.8")
        self.assertEqual(fields["Filter 1 Drive"], "0.7")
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
            self.assertEqual(len(data.contract()), 58)

    def test_native_render_reuses_document_seed_and_feature_masks(self):
        row = data.label(68, 0, .1)
        document = (data.ROOT / "test-data/equator2-2.0.11/init-mpe.equatorpreset").read_text()
        document = document.replace('<SLOT0 id="51e4c29db49544c3970d13482978978b" name="Digital"/>',
                                    f'<SLOT0 id="{row["theta"]["wave"]}"/>')
        document = document.replace('id="Source 1 Wavetable Unison" value="0.0"',
                                    f'id="Source 1 Wavetable Unison" value="{(row["theta"]["unison"] - 1) / 4}"')
        document = document.replace('id="Source 1 Wavetable Position" value="0.6624744534492493"',
                                    f'id="Source 1 Wavetable Position" value="{row["theta"]["position"]}"')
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
            sentinel = output / "probe" / "000000.equatorpreset"
            sentinel.write_bytes(b"user preset")
            arrays = data.render(Renderer(), row, output, True)
            self.assertEqual(sentinel.read_bytes(), b"user preset")
            self.assertEqual(list((output / "probe").iterdir()), [sentinel])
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

    def test_probe_failure_preserves_sentinel_and_cleans_only_owned_files(self):
        row = data.label(68, 0, .1)
        class Renderer:
            def render(self, ops, notes, frames, **kwargs):
                saved = kwargs["save"]
                saved.write_bytes(b"partial probe")
                raise RuntimeError("interrupted probe")
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            output = Path(temporary)
            (output / "probe").mkdir()
            sentinel = output / "probe" / "000000.equatorpreset"
            sentinel.write_bytes(b"user preset")
            with self.assertRaisesRegex(RuntimeError, "interrupted probe"):
                data.render(Renderer(), row, output, True)
            self.assertEqual(sentinel.read_bytes(), b"user preset")
            self.assertEqual(list((output / "probe").iterdir()), [sentinel])

    def test_fixed_json_and_archive_staging_names_never_get_overwritten(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            target = root / "000000.json.gz"
            sentinel = root / "000000.json.gz.tmp"
            sentinel.write_bytes(b"user json staging")
            data.write_json(target, {"owned": True})
            self.assertEqual(data.read_json(target), {"owned": True})
            self.assertEqual(sentinel.read_bytes(), b"user json staging")
            self.assertEqual(set(root.iterdir()), {target, sentinel})
            plain = root / "manifest.json"
            plain_sentinel = root / "manifest.json.tmp"
            plain_sentinel.write_bytes(b"user manifest staging")
            data.write_json(plain, {"owned": True})
            self.assertEqual(data.read_json(plain), {"owned": True})
            self.assertEqual(plain_sentinel.read_bytes(), b"user manifest staging")
            output = root / "outside"
            with patch.object(data, "ROOT", root / "repo"):
                data.generate(args(output, count=2, plans_only=True))
            for name in (f"000001.{os.getpid()}.tmp", f"000001.{os.getpid()}.tmp.npz"):
                (output / name).write_bytes(b"user archive staging")
            renderer = FakeRenderer()
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render", side_effect=fake_render):
                data.generate(args(output, start=100, count=2))
            for name in (f"000001.{os.getpid()}.tmp", f"000001.{os.getpid()}.tmp.npz"):
                self.assertEqual((output / name).read_bytes(), b"user archive staging")
            self.assertEqual(len(list(output.glob(".000001.npz.*.tmp"))), 0)

    def test_populated_output_without_manifest_refuses_all_shard_collisions(self):
        for name in ("000000.json", "000000.json.gz", "000000.npz", "documents/000000.json.gz", "notes.txt"):
            with self.subTest(name=name), tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
                root = Path(temporary)
                output = root / "outside"
                sentinel = output / name
                sentinel.parent.mkdir(parents=True)
                sentinel.write_bytes(b"user data")
                with patch.object(data, "ROOT", root / "repo"):
                    with self.assertRaisesRegex(ValueError, "populated without a dataset manifest"):
                        data.generate(args(output, count=2, plans_only=True))
                self.assertEqual(sentinel.read_bytes(), b"user data")
                self.assertFalse((output / "manifest.json").exists())

    def test_known_dataset_refuses_unrelated_shard_and_preserves_resume(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "outside"
            with patch.object(data, "ROOT", root / "repo"):
                data.generate(args(output, start=100, count=2, plans_only=True))
                sentinel = output / "000000.json"
                sentinel.write_bytes(b"user shard")
                with self.assertRaisesRegex(ValueError, "unrecognized dataset file"):
                    data.generate(args(output, count=2, plans_only=True))
                self.assertEqual(sentinel.read_bytes(), b"user shard")
                self.assertFalse((output / "completion" / "000000.json").exists())
                sentinel.unlink()
                data.generate(args(output, start=100, count=2, plans_only=True))
                self.assertTrue(data.completed(output, data.shard(output, 100, 100), "plans", 100, 102, 68))

    def test_raw_renderer_preserves_fixed_sentinel_and_removes_its_unique_file(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            output = Path(temporary)
            scratch = output / "scratch"
            scratch.mkdir()
            sentinel = scratch / f"r{os.getpid()}-0.f32"
            sentinel.write_bytes(b"user audio")
            paths = []
            class Input:
                def write(self, line):
                    request = json.loads(line)
                    path = Path(request["out"])
                    paths.append(path)
                    path.write_bytes(np.asarray([[1, 2]], dtype=np.float32).tobytes())
                def flush(self):
                    pass
            class Output:
                def readline(self):
                    return "ok\n"
            renderer = lab.Renderer.__new__(lab.Renderer)
            renderer.procs = lab.queue.Queue()
            renderer.procs.put((0, type("Process", (), {"stdin": Input(), "stdout": Output()})()))
            renderer.count = 0
            renderer.lock = lab.threading.Lock()
            with patch.object(lab, "LAB", str(output)):
                audio = renderer.render([], [], 1)
                second = renderer.render([], [], 1)
            self.assertTrue(np.array_equal(audio, second))
            self.assertEqual(sentinel.read_bytes(), b"user audio")
            self.assertEqual(len(set(paths)), 2)
            self.assertTrue(all(not path.exists() and path != sentinel for path in paths))

    def test_feature_contract_overrides_conflicting_environment(self):
        row = data.label(68, 0, .1)
        document = (data.ROOT / "test-data/equator2-2.0.11/init-mpe.equatorpreset").read_text()
        document = document.replace('<SLOT0 id="51e4c29db49544c3970d13482978978b" name="Digital"/>',
                                    f'<SLOT0 id="{row["theta"]["wave"]}"/>')
        document = document.replace('id="Source 1 Wavetable Unison" value="0.0"',
                                    f'id="Source 1 Wavetable Unison" value="{(row["theta"]["unison"] - 1) / 4}"')
        document = document.replace('id="Source 1 Wavetable Position" value="0.6624744534492493"',
                                    f'id="Source 1 Wavetable Position" value="{row["theta"]["position"]}"')
        class Renderer:
            def render(self, ops, notes, frames, **kwargs):
                if kwargs.get("save"):
                    kwargs["save"].write_text(document)
                return np.full((frames, 2), .1, dtype=np.float32)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            output = Path(temporary)
            (output / "probe").mkdir()
            with patch.dict(os.environ, {"PRISM_FEATURE_BANDS": "64", "PRISM_FEATURE_HOP": "4800",
                                         "PRISM_FEATURE_WINDOW": "1200"}), \
                 patch.multiple(data.features, BANDS=64, HOP=4800, WINDOW=1200):
                arrays = data.render(Renderer(), row, output, False)
                metadata = data.manifest(68, .1)
        self.assertEqual(arrays[0][0].shape, (200, 2, 128))
        self.assertEqual(arrays[0][1].shape, (200, 16))
        self.assertEqual(sum(arrays[0][2]), 100)
        self.assertEqual((metadata["feature_frames"], metadata["feature_bands"],
                          metadata["feature_hop"], metadata["feature_window"]), (200, 128, 960, 2048))

    def test_render_requires_seed_capability(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            output = Path(temporary) / "outside"
            renderer = FakeRenderer({"version": 1})
            with patch.object(data, "ROOT", Path(temporary) / "repo"), \
                 patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer):
                with self.assertRaisesRegex(ValueError, "seed capability"):
                    data.generate(args(output))
            self.assertTrue(renderer.closed)
            self.assertFalse(list((output / "completion").glob("*.json")))

    def test_probe_capability_rejects_old_reply(self):
        class Input:
            def write(self, line):
                self.request = json.loads(line)
            def flush(self):
                pass
        class Output:
            def __init__(self, reply):
                self.reply = reply
            def readline(self):
                return self.reply
        for reply, expected in (("ok {\"seed\":true,\"version\":1}\n", {"seed": True, "version": 1}),
                                ("err: frames must be between 1 and 192000\n", {})):
            renderer = lab.Renderer.__new__(lab.Renderer)
            renderer.procs = lab.queue.Queue()
            input_ = Input()
            renderer.procs.put((0, type("Process", (), {"stdin": input_, "stdout": Output(reply)})()))
            self.assertEqual(renderer.capabilities(), expected)
            self.assertEqual(input_.request, {"capabilities": True})

    def test_each_publication_interruption_repairs_before_resume(self):
        for target in ("npz", "documents", "model-gzip", "model-json", "completion"):
            with self.subTest(target=target), tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
                output = Path(temporary) / "outside"
                renderer = FakeRenderer()
                original_replace = data.os.replace
                failed = False
                calls = []
                def render(renderer, row, output, verify):
                    calls.append(row["patch"])
                    return fake_render(renderer, row, output, verify)
                def fail(path):
                    if target == "documents":
                        return path.parent == output / "documents"
                    if target == "model-gzip":
                        return path.parent == output and path.name.endswith(".json.gz")
                    if target == "model-json":
                        return path.parent == output and path.name.startswith("000000") and path.suffix == ".json"
                    return target == "completion" and path.parent == output / "completion"
                def replace(source, destination):
                    nonlocal failed
                    if not failed and ((target == "npz" and destination == output / "000000.npz") or
                                       (target != "npz" and fail(destination))):
                        failed = True
                        raise RuntimeError("interrupted")
                    return original_replace(source, destination)
                with patch.object(data, "ROOT", Path(temporary) / "repo"), \
                     patch.object(lab, "PROBE", str(data.SCHEMA)), patch.object(lab, "Renderer", return_value=renderer), \
                     patch.object(lab, "LAB", lab.LAB), patch.object(data, "render", side_effect=render):
                    with patch.object(data.os, "replace", side_effect=replace):
                        with self.assertRaisesRegex(RuntimeError, "interrupted"):
                            data.generate(args(output))
                    data.generate(args(output))
                self.assertEqual(calls, [0, 1])
                prefix = data.shard(output, 0, 100)
                self.assertTrue(data.completed(output, prefix, "render", 0, 2, 68, data.file_digest(data.SCHEMA)))
                self.assertTrue(data.suffix(prefix, ".npz").exists())

    def test_partial_shard_extension_preserves_rows_and_rebuilds_features(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            output = Path(temporary) / "outside"
            renderer = FakeRenderer()
            calls = []
            def render(renderer, row, output, verify):
                calls.append(row["patch"])
                return fake_render(renderer, row, output, verify)
            with patch.object(data, "ROOT", Path(temporary) / "repo"), \
                 patch.object(lab, "PROBE", str(data.SCHEMA)), patch.object(lab, "Renderer", return_value=renderer), \
                 patch.object(lab, "LAB", lab.LAB), patch.object(data, "render", side_effect=render):
                data.generate(args(output, count=2))
                data.generate(args(output, count=2, start=2))
            self.assertEqual(calls, [0, 1, 0, 1, 2, 3])
            prefix = data.shard(output, 0, 100)
            marker = data.read_json(data.completion_path(prefix))
            self.assertEqual((marker["start"], marker["end"]), (0, 4))
            self.assertTrue(data.completed(output, prefix, "render", 0, 4, 68, data.file_digest(data.SCHEMA)))
            with np.load(data.suffix(prefix, ".npz")) as archive:
                self.assertEqual(archive["features"].shape, (12, 200, 2, 128))

    def test_completed_shard_skips_redraws_and_preserves_old_rows(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "outside"
            renderer = FakeRenderer()
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render", side_effect=fake_render):
                data.generate(args(output, count=2))
            prefix = data.shard(output, 0, 100)
            marker = data.completion_path(prefix)
            original = marker.read_bytes()
            document_path = output / "documents" / "000000.json.gz"
            rows = data.read_json(document_path)
            self.assertTrue(all(row["draw_attempt"] == 0 for row in rows))
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render_patch", side_effect=AssertionError("completed shard rerendered")):
                data.generate(args(output, count=2))
            self.assertEqual(marker.read_bytes(), original)
            self.assertEqual(data.read_json(document_path), rows)

    def test_legacy_energy_policy_and_unmeasured_completed_rows_are_rejected(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "outside"
            renderer = FakeRenderer()
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                 patch.object(data, "render", side_effect=fake_render):
                data.generate(args(output, count=2))
            manifest = data.read_json(output / "manifest.json")
            self.assertEqual(manifest["energy_policy"], data.ENERGY_POLICY)
            legacy = dict(manifest)
            legacy.pop("energy_policy")
            (output / "manifest.json").write_text(json.dumps(legacy))
            with patch.object(data, "ROOT", root / "repo"):
                with self.assertRaisesRegex(ValueError, "legacy or incompatible scratch energy policy; use a new output folder"):
                    data.generate(args(output, count=2, plans_only=True))
            (output / "manifest.json").write_text(json.dumps(manifest))
            prefix = data.shard(output, 0, 100)
            marker = data.completion_path(prefix)
            completion = data.read_json(marker)
            data.write_json(marker, dict(completion, version="scratch-patch-v2"))
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB):
                with self.assertRaisesRegex(ValueError, "legacy or incompatible scratch shard completion; use a new output folder"):
                    data.generate(args(output, count=2))
            data.write_json(marker, completion)
            document = output / "documents" / "000000.json.gz"
            rows = data.read_json(document)
            rows[0]["plans"][0].pop("audio_note_rms")
            data.write_json(document, rows)
            data.write_json(data.completion_path(prefix), data.completion(output, prefix, "render", 0, 2, 68,
                                                                        data.file_digest(data.SCHEMA)))
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB):
                with self.assertRaisesRegex(ValueError, "missing or invalid audio_note_rms.*use a new output folder"):
                    data.generate(args(output, count=2))

    def test_changed_file_identity_invalidates_completion(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            output = Path(temporary) / "outside"
            with patch.object(data, "ROOT", Path(temporary) / "repo"):
                data.generate(args(output, count=2, plans_only=True))
                prefix = data.shard(output, 0, 100)
                self.assertTrue(data.completed(output, prefix, "plans", 0, 2, 68))
                labels = data.suffix(prefix, ".json.gz")
                original = labels.read_bytes()
                labels.write_bytes(labels.read_bytes() + b"changed")
                self.assertFalse(data.completed(output, prefix, "plans", 0, 2, 68))
                with self.assertRaisesRegex(ValueError, "recorded dataset file changed"):
                    data.generate(args(output, count=4, plans_only=True))
                self.assertEqual(labels.read_bytes(), original + b"changed")
                labels.write_bytes(original)
                data.generate(args(output, count=4, plans_only=True))
            self.assertTrue(data.completed(output, prefix, "plans", 0, 4, 68))
            self.assertEqual(len(data.read_json(data.suffix(prefix, ".json.gz"))), 12)

    def test_modified_completed_shard_refuses_unrelated_replacements(self):
        for target in ("npz", "documents", "model-gzip", "model-json"):
            with self.subTest(target=target), tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
                root = Path(temporary)
                output = root / "outside"
                renderer = FakeRenderer()
                with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                     patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                     patch.object(data, "render", side_effect=fake_render):
                    data.generate(args(output, count=2))
                prefix = data.shard(output, 0, 100)
                marker = data.completion_path(prefix)
                original_marker = marker.read_bytes()
                path = {"npz": data.suffix(prefix, ".npz"), "documents": output / "documents" / "000000.json.gz",
                        "model-gzip": data.suffix(prefix, ".json.gz"), "model-json": data.suffix(prefix, ".json")}[target]
                path.write_bytes(b"user replacement")
                with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                     patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                     patch.object(data, "render", side_effect=fake_render):
                    with self.assertRaisesRegex(ValueError, "recorded dataset file changed"):
                        data.generate(args(output, count=4))
                self.assertEqual(path.read_bytes(), b"user replacement")
                self.assertEqual(marker.read_bytes(), original_marker)

    def test_unmarked_dataset_shaped_files_are_rejected_without_transaction(self):
        for name in ("000000.json", "000000.json.gz", "documents/000000.json.gz"):
            with self.subTest(name=name), tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
                root = Path(temporary)
                output = root / "outside"
                with patch.object(data, "ROOT", root / "repo"):
                    data.generate(args(output, start=100, count=2, plans_only=True))
                    sentinel = output / name
                    sentinel.parent.mkdir(parents=True, exist_ok=True)
                    if name.startswith("documents"):
                        value = [data.label(68, 0, .1)]
                    else:
                        value = [{"patch": 0, "plan": 0, "values": {}, "active": {}}]
                    data.write_json(sentinel, value)
                    original = sentinel.read_bytes()
                    with self.assertRaisesRegex(ValueError, "unrecognized dataset file"):
                        data.generate(args(output, count=2, plans_only=True))
                    self.assertEqual(sentinel.read_bytes(), original)

    def test_transaction_cleanup_preserves_unrelated_staging_entries(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "outside"
            with patch.object(data, "ROOT", root / "repo"):
                data.generate(args(output, start=100, count=2, plans_only=True))
                prefix = data.shard(output, 0, 100)
                rows = [data.label(68, 0, .1)]
                transaction = data.stage_transaction(output, prefix, "plans", rows, None, 0, 1, 68, None, None)
                record, directory = transaction
                sentinel = directory / "unrelated.txt"
                sentinel.write_bytes(b"user staging")
                changed = directory / "000000.json"
                changed.write_bytes(b"user replacement")
                data.clear_transaction(prefix, transaction)
                self.assertEqual(sentinel.read_bytes(), b"user staging")
                self.assertEqual(changed.read_bytes(), b"user replacement")
                self.assertTrue(directory.exists())
                self.assertFalse(data.transaction_path(prefix).exists())

    def test_transaction_rejects_another_shard_directory(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "outside"
            with patch.object(data, "ROOT", root / "repo"):
                data.generate(args(output, start=100, count=2, plans_only=True))
                prefix = data.shard(output, 0, 100)
                rows = [data.label(68, 0, .1)]
                record, directory = data.stage_transaction(output, prefix, "plans", rows, None, 0, 1, 68, None, None)
                sentinel = directory / "unrelated.txt"
                sentinel.write_bytes(b"user staging")
                record["directory"] = ".000001-foreign"
                data.write_json(data.transaction_path(prefix), record)
                with self.assertRaisesRegex(ValueError, "unrecognized dataset transaction"):
                    data.generate(args(output, count=2, plans_only=True))
                self.assertEqual(sentinel.read_bytes(), b"user staging")

    def test_interrupted_completed_shard_extension_resumes_owned_staging(self):
        for fail_at in ("documents", "model-gzip"):
            with self.subTest(fail_at=fail_at), tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
                root = Path(temporary)
                output = root / "outside"
                renderer = FakeRenderer()
                calls = []
                def render(renderer, row, output, verify):
                    calls.append(row["patch"])
                    return fake_render(renderer, row, output, verify)
                original_replace = data.os.replace
                failed = False
                def replace(source, destination):
                    nonlocal failed
                    if not failed and ((fail_at == "documents" and destination.parent == output / "documents")
                                       or (fail_at == "model-gzip" and destination.parent == output
                                           and destination.name == "000000.json.gz")):
                        failed = True
                        raise RuntimeError("interrupted publication")
                    return original_replace(source, destination)
                with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                     patch.object(lab, "Renderer", return_value=renderer), patch.object(lab, "LAB", lab.LAB), \
                     patch.object(data, "render", side_effect=render):
                    data.generate(args(output, count=2))
                    with patch.object(data.os, "replace", side_effect=replace):
                        with self.assertRaisesRegex(RuntimeError, "interrupted publication"):
                            data.generate(args(output, count=4))
                    self.assertTrue(data.transaction_path(data.shard(output, 0, 100)).exists())
                    data.generate(args(output, count=4))
                self.assertEqual(calls, [0, 1, 0, 1, 2, 3])
                prefix = data.shard(output, 0, 100)
                self.assertTrue(data.completed(output, prefix, "render", 0, 4, 68, data.file_digest(data.SCHEMA)))
                self.assertFalse(data.transaction_path(prefix).exists())
                self.assertFalse(list((output / "transactions").iterdir()))

    def test_unrelated_replacement_during_owned_extension_is_not_repaired(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "outside"
            with patch.object(data, "ROOT", root / "repo"):
                data.generate(args(output, count=2, plans_only=True))
                original_replace = data.os.replace
                failed = False
                def replace(source, destination):
                    nonlocal failed
                    if not failed and destination.parent == output and destination.name == "000000.json.gz":
                        failed = True
                        raise RuntimeError("interrupted publication")
                    return original_replace(source, destination)
                with patch.object(data.os, "replace", side_effect=replace):
                    with self.assertRaisesRegex(RuntimeError, "interrupted publication"):
                        data.generate(args(output, count=4, plans_only=True))
                sentinel = output / "documents" / "000000.json.gz"
                sentinel.write_bytes(b"user replacement during interruption")
                with self.assertRaisesRegex(ValueError, "recorded dataset file changed"):
                    data.generate(args(output, count=4, plans_only=True))
                self.assertEqual(sentinel.read_bytes(), b"user replacement during interruption")


if __name__ == "__main__":
    unittest.main()
