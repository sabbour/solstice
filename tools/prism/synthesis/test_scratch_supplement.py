import gzip
import json
import importlib.util
import os
from pathlib import Path
import sys
import tempfile
import unittest
from contextlib import contextmanager, nullcontext, redirect_stdout
from io import StringIO
from types import ModuleType, SimpleNamespace
from unittest.mock import patch

import lab
import scratch_dataset as data
import scratch_supplement as supplement
from test_scratch_dataset import FakeRenderer, fake_render


def generate(output, start, count, plans=True, supplement_name=None, verify=False):
    args = SimpleNamespace(output=output, start=start, count=count, shard_size=100, seed=68,
                           validation_fraction=.1, plans_only=plans, verify=verify, render=False,
                           workers=1, supplement=supplement_name)
    data.generate(args)


def fake_verified_render(renderer, row, output, verify):
    result = fake_render(renderer, row, output, verify)
    if verify:
        row["document"] = f"native patch {row['patch']}"
        row["document_sha256"] = data.digest(row["document"].encode())
        for plan in row["plans"]:
            plan["native_replay_verified"] = True
    return result


def rendered(root):
    base, pulse = root / "base", root / "pulse"
    with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
         patch.object(lab, "Renderer", return_value=FakeRenderer()), patch.object(data, "render", side_effect=fake_render):
        generate(base, 0, 15, plans=False)
        generate(pulse, 500000, 2, plans=False, supplement_name="pulse-v1")
    return base, pulse


def snapshot(root):
    return {path.relative_to(root): path.read_bytes() for path in root.rglob("*") if path.is_file()}


def cloud_package(base, package, contract, retained=False):
    import scratch_combine as combine
    import scratch_transfer as transfer
    transfer.package(base, package, contract)
    metadata = data.read_json(package / "transfer.json")
    metadata["format"] = transfer.FORMAT2
    for prefix, shard in metadata["shards"].items():
        native = base / "completion" / (prefix + ".json")
        record = data.read_json(native)
        record["probe_sha256"] = transfer.PROBE_SHA256
        native.write_text(json.dumps(record))
        labels = base / (prefix + ".json.gz")
        if retained:
            rows = data.read_json(labels)
            clean = combine.json_bytes([{key: value for key, value in row.items() if key in combine.SOURCE_LABELS}
                                        for row in rows])
            encoded = gzip.compress(clean, compresslevel=3, mtime=0)
        else:
            encoded = labels.read_bytes()
        source = {"start": record["start"], "end": record["end"], "schema_sha256": record["schema_sha256"],
                  "probe_sha256": record["probe_sha256"], "seed": record["seed"], "version": record["version"],
                  "features_sha256": record["files"][prefix + ".npz"],
                  "labels_sha256": transfer.hash_bytes(encoded), "source_completion_sha256": data.file_digest(native)}
        shard.pop("native")
        shard["source"] = source
        marker = package / "completion" / (prefix + ".json")
        marker.write_text(json.dumps(source))
        shard["completion_sha256"] = data.file_digest(marker)
    (package / "transfer.json").write_text(json.dumps(metadata))


class RemoteStore:
    def __init__(self, package, root):
        import scratch_transfer as transfer
        self.transfer = data.read_json(package / "transfer.json")
        self.root, self.names = root, []
        self.store = transfer.BlobStore(self, "data", "baseline", self.transfer, root / "cache")

    def get_container_client(self, name):
        return self

    def download_blob(self, name, max_concurrency):
        self.names.append(name)
        source = self.root / name.rsplit("/", 1)[-1]
        class Blob:
            def readinto(self, stream):
                stream.write(source.read_bytes())
        return Blob()

    def owns(self, prefix):
        return self.store.owns(prefix)

    def get(self, path):
        return self.store.get(path)


class FakeBlobClient:
    def __init__(self, payloads):
        self.payloads, self.names = payloads, []

    def get_container_client(self, name):
        return self

    def download_blob(self, name, max_concurrency):
        self.names.append(name)
        payload = self.payloads[name]
        class Blob:
            def readinto(self, stream):
                stream.write(payload)
        return Blob()


@contextmanager
def fake_azure(clients):
    azure, identity, storage, blob = (ModuleType(name) for name in
                                      ("azure", "azure.identity", "azure.storage", "azure.storage.blob"))
    azure.__path__ = storage.__path__ = []
    azure.identity, azure.storage, storage.blob = identity, storage, blob
    identity.ManagedIdentityCredential = lambda **kwargs: "credential"
    blob.BlobServiceClient = lambda *args, **kwargs: clients[os.environ["PRISM_DATASET"]]
    modules = {"azure": azure, "azure.identity": identity, "azure.storage": storage, "azure.storage.blob": blob}
    missing = object()
    previous = {name: sys.modules.get(name, missing) for name in modules}
    sys.modules.update(modules)
    try:
        with patch.dict(os.environ, {"PRISM_STORAGE_ACCOUNT": "fake", "AZURE_CLIENT_ID": "fake"}):
            yield
    finally:
        for name, value in previous.items():
            if value is missing:
                sys.modules.pop(name, None)
            else:
                sys.modules[name] = value


class ScratchSupplementTests(unittest.TestCase):
    def test_scale_range_and_v1_results_are_stable(self):
        self.assertEqual(data.BASE_END, 500000)
        self.assertEqual([(name, value["start"], value["end"]) for name, value in data.SUPPLEMENTS.items()],
                         [("pulse-v1", 500000, 501200), ("pulse-v2", 510000, 520000)])
        self.assertEqual(data.supplement_manifest("pulse-v2"), {
            "name": "pulse-v2", "family": "pulse", "split": "train", "start": 510000, "end": 520000,
            "base_reserved": [0, 500000], "fingerprint_version": 1, "require_replay": True,
            "fingerprint": "canonical requested operations; wavetable excluded", "held_out_base_families": ["pulse"]})
        self.assertEqual(data.label(68, 500000, .1, supplement="pulse-v1")["parameter_fingerprint"],
                         "429d432bcc651289a80428c938e9664b9ee5f7dcff2d4bb0628bf0ddb74e5814")
        self.assertEqual(data.digest(json.dumps(data.label(68, 500000, .1, supplement="pulse-v1"),
                                               sort_keys=True).encode()),
                         "016358f02d9b698c116ab6415a1b27578ebd213630fc16b0b95951a2b92ac309")
        self.assertEqual(data.digest(json.dumps(data.manifest(68, .1, "pulse-v1"), sort_keys=True).encode()),
                         "9ab13138111d2df4c097240a80d539b71ea3bb0b95a1682cb7335bcd69f4ba36")
        for ident in (509999, 520000):
            with self.subTest(ident=ident), self.assertRaisesRegex(ValueError, "outside"):
                data.label(68, ident, .1, supplement="pulse-v2")

    def test_scale_plans_are_deterministic_train_only_and_disjoint(self):
        identities, parameters, notes = set(), set(), set()
        for ident in range(510000, 520000):
            row = data.label(68, ident, .1, supplement="pulse-v2")
            self.assertEqual(row, data.label(68, ident, .1, supplement="pulse-v2"))
            self.assertEqual(row["plans"], data.plans(68, ident, "train"))
            self.assertEqual(row["split"], "train")
            self.assertEqual([op for op in row["ops"] if op[0] == "wavetable"], [["wavetable", 1, "pulse"]])
            data.validate_ops(row["ops"], data.schema())
            for op in row["ops"]:
                if op[0] == "source":
                    self.assertEqual(op, ["source", 2, "Noise"])
            for plan in row["plans"]:
                self.assertEqual(plan["notes"], [[plan["pitch"], .1, 1.0]])
                notes.add((plan["pitch"], plan["velocity"], tuple(map(tuple, plan["notes"]))))
            identities.add(row["patch"])
            parameters.add(row["parameter_fingerprint"])
        self.assertEqual(len(identities), 10000)
        self.assertEqual(len(parameters), 10000)
        self.assertEqual(notes, {(48, 48, ((48, .1, 1.0),)), (60, 80, ((60, .1, 1.0),)),
                                 (72, 112, ((72, .1, 1.0),))})
        old = [data.label(68, ident, .1, supplement="pulse-v1") for ident in range(500000, 501200)]
        self.assertTrue(identities.isdisjoint({row["patch"] for row in old}))
        self.assertTrue(parameters.isdisjoint({row["parameter_fingerprint"] for row in old}))
        for ident in range(100):
            frozen = data.label(68, ident, .1)
            if frozen["theta"]["wave"] == "pulse":
                self.assertEqual(frozen["split"], "validation")
                for plan in frozen["plans"]:
                    self.assertEqual(len(plan["notes"]), 2)
                    self.assertNotIn((plan["pitch"], plan["velocity"], tuple(map(tuple, plan["notes"]))), notes)
                self.assertNotIn(data.parameter_fingerprint(frozen["ops"]), parameters)
                self.assertNotIn(frozen["patch"], identities)

    def test_scale_requires_native_replay_and_rejects_non_builtin_assets(self):
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            output = root / "supplement"
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=FakeRenderer()), \
                 patch.object(data, "render", side_effect=fake_verified_render):
                with self.assertRaisesRegex(ValueError, "--verify is required"):
                    generate(output, 510000, 2, plans=False, supplement_name="pulse-v2")
                generate(output, 510000, 2, supplement_name="pulse-v2")
                with self.assertRaisesRegex(ValueError, "native replay verification"):
                    supplement.check(output)
                generate(output, 510000, 2, plans=False, supplement_name="pulse-v2", verify=True)
                generate(output, 510000, 2, plans=False, supplement_name="pulse-v2", verify=True)
            self.assertEqual(supplement.check(output)["patches"], 2)
            documents = output / "documents" / "005100.json.gz"
            original = data.read_json(documents)
            for change, expected in (("wavetable", "unsupported built-in wavetable"),
                                     ("source", "unsupported source"), ("replay", "native replay verification")):
                rows = data.read_json(documents)
                if change == "wavetable":
                    rows[0]["ops"][0][2] = "scratch-morph"
                elif change == "source":
                    rows[0]["ops"].append(["source", 2, "Sampler"])
                else:
                    rows[0]["plans"][0].pop("native_replay_verified")
                data.write_json(documents, rows)
                marker = output / "completion" / "005100.json"
                value = data.read_json(marker)
                value["files"]["documents/005100.json.gz"] = data.file_digest(documents)
                data.write_json(marker, value)
                with self.subTest(change=change), self.assertRaisesRegex(ValueError, expected):
                    supplement.check(output)
                data.write_json(documents, original)

    def test_scale_replay_is_recorded_by_the_native_renderer(self):
        import numpy as np
        row = data.label(68, 510000, .1, supplement="pulse-v2")
        class Renderer:
            def __init__(self):
                self.calls = 0
            def render(self, ops, notes, frames, save=None, preset=None, **kwargs):
                self.calls += 1
                if save:
                    save.write_text("native")
                return np.full((frames, 2), .1, dtype=np.float32)
        renderer = Renderer()
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary, \
             patch.object(data, "document_label", return_value=(row["theta"], {})):
            data.render(renderer, row, Path(temporary), True)
        self.assertEqual(renderer.calls, 6)
        self.assertTrue(all(plan["native_replay_verified"] for plan in row["plans"]))

    def test_scale_package_and_base_overlap_fail_closed(self):
        import scratch_model
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = root / "base", root / "pulse"
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=FakeRenderer()), \
                 patch.object(data, "render", side_effect=fake_verified_render):
                generate(base, 0, 100)
                generate(pulse, 510000, 2, plans=False, supplement_name="pulse-v2", verify=True)
            self.assertEqual(supplement.check(pulse, [base])["patches"], 2)
            package = root / "package"
            supplement.package(pulse, package, scratch_model.vocabulary(), 510000, 510002)
            self.assertEqual(data.read_json(package / "supplement.json"), data.supplement_manifest("pulse-v2"))
            self.assertEqual(set(data.read_json(package / "parameter-fingerprints.json")), {"510000", "510001"})
            documents = base / "documents" / "000000.json.gz"
            rows = data.read_json(documents)
            row = data.read_json(pulse / "documents" / "005100.json.gz")[0]
            rows[0]["ops"] = row["ops"]
            data.write_json(documents, rows)
            with self.assertRaisesRegex(ValueError, "base and supplement parameters overlap: 0 and 510000"):
                supplement.check(pulse, [base])

    def test_preflight_first_100_shape_and_generic_trainer_boundary(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            native, package = root / "native", root / "package"
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=FakeRenderer()), \
                 patch.object(data, "render", side_effect=fake_verified_render):
                generate(native, 510000, 100, plans=False, supplement_name="pulse-v2", verify=True)
            supplement.package(native, package, model.vocabulary(), 510000, 510100)
            transfer_hash = model.digest(package / "transfer.json")
            result = supplement.preflight(package, model.vocabulary(), "pulse-v2", 510000, 510100, transfer_hash)
            self.assertEqual(result, {"supplement": "pulse-v2", "split": "train", "start": 510000, "end": 510100,
                                      "patches": 100, "rows": 300, "shards": 1, "plans": {"0": 100, "1": 100, "2": 100},
                                      "sources": result["sources"], "transfer_sha256": transfer_hash,
                                      "manifest_sha256": model.digest(package / "manifest.json")})
            self.assertEqual(sum(result["sources"].values()), 300)
            self.assertTrue(all(value >= 0 for value in result["sources"].values()))
            with self.assertRaisesRegex(ValueError, "training and validation rows required"):
                model.rows(package, model.vocabulary())
            with patch.object(sys, "argv", ["scratch_supplement.py", "preflight", "--dataset", str(package),
                                            "--supplement", "pulse-v2", "--start", "510000", "--end", "510100",
                                            "--transfer-sha256", transfer_hash]), redirect_stdout(StringIO()) as stdout:
                supplement.main()
            self.assertEqual(json.loads(stdout.getvalue()), result)
            self.assertEqual(transfer.read_transfer(package, model.vocabulary())["shards"]["005100"]["rows"], 300)

    def test_preflight_rejects_holdout_wrong_version_coverage_and_hashes(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            native, package = root / "native", root / "package"
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=FakeRenderer()), \
                 patch.object(data, "render", side_effect=fake_verified_render):
                generate(native, 510000, 2, plans=False, supplement_name="pulse-v2", verify=True)
            supplement.package(native, package, model.vocabulary(), 510000, 510002)
            manifest = package / "transfer.json"
            labels = package / "005100.json.gz"
            archive = package / "005100.npz"
            fingerprints = package / "parameter-fingerprints.json"
            original = {path: path.read_bytes() for path in (manifest, labels, archive, fingerprints)}
            def pin():
                return model.digest(manifest)
            def restore():
                for path, value in original.items():
                    path.write_bytes(value)
            def update_labels(mutator):
                rows = model.read_json(labels)
                mutator(rows)
                transfer.write(labels, rows)
                value = model.read_json(manifest)
                value["shards"]["005100"]["labels_sha256"] = model.digest(labels)
                transfer.write(manifest, value)
            def run(version="pulse-v2", start=510000, end=510002, expected=None):
                return supplement.preflight(package, model.vocabulary(), version, start, end, expected or pin())
            with self.assertRaisesRegex(ValueError, "SHA-256 is required"):
                supplement.preflight(package, model.vocabulary(), "pulse-v2", 510000, 510002, None)
            with patch.object(sys, "argv", ["scratch_supplement.py", "preflight", "--dataset", str(package),
                                            "--supplement", "pulse-v2", "--start", "510000", "--end", "510002"]), \
                 patch("sys.stderr"), self.assertRaisesRegex(SystemExit, "2"):
                supplement.main()
            with self.assertRaisesRegex(ValueError, "SHA-256 differs"):
                run(expected="0" * 64)
            with self.assertRaisesRegex(ValueError, "not the requested train-only Pulse"):
                run(version="pulse-v1")
            with self.assertRaisesRegex(ValueError, "outside the requested version"):
                run(start=14, end=16)
            with self.assertRaisesRegex(ValueError, "fingerprint coverage differs"):
                run(end=510003)
            for mutator, expected in (
                    (lambda rows: rows[0].update(split=1), "not train-only Pulse"),
                    (lambda rows: rows[0].update(patch=14), "patch or plan coverage"),
                    (lambda rows: rows[0].update(plan=3), "patch or plan coverage"),
                    (lambda rows: rows[0].update(family=0), "not train-only Pulse"),
                    (lambda rows: rows[0]["values"].update({"Source 1 Wavetable Asset": 0}), "source differs"),
                    (lambda rows: (rows[0]["values"].update({"Source 2 Enabled": 1, "Source 2 Type": 0}),
                                    rows[0]["active"].update({"Source 2 Type": True})), "source differs"),
                    (lambda rows: rows[0].update(valid=99), "numeric identities|frame masks"),
                    (lambda rows: rows.pop(), "row coverage differs")):
                restore()
                update_labels(mutator)
                with self.subTest(expected=expected), self.assertRaisesRegex(ValueError, expected):
                    run()
            restore()
            fingerprints.unlink()
            with self.assertRaisesRegex(ValueError, "requires parameter fingerprints"):
                run()
            restore()
            labels.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "label hash differs"):
                run()
            restore()
            value = model.read_json(manifest)
            del value["shards"]["005100"]["npz_sha256"]
            transfer.write(manifest, value)
            with self.assertRaisesRegex(ValueError, "invalid scratch transfer shard"):
                run()
            restore()
            value = model.read_json(manifest)
            value["shards"]["005100"]["npz_sha256"] = "0" * 64
            transfer.write(manifest, value)
            with self.assertRaisesRegex(ValueError, "shard hash differs"):
                run()
            restore()
            archive.unlink()
            with self.assertRaisesRegex(ValueError, "feature hash is missing"):
                run()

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

    def test_native_training_combines_disjoint_rows_without_mutating_baseline(self):
        import scratch_model as model
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            original = {path: snapshot(path) for path in (base, pulse)}
            contract = model.vocabulary()
            baseline = model.rows(base, contract)
            self.assertEqual({row["split"] for row, _, _ in baseline}, {"train", "validation"})
            with self.assertRaisesRegex(ValueError, "training and validation rows required"):
                model.rows(pulse, contract)
            with supplement.training_view(base, pulse, root / "output", contract) as examples:
                self.assertEqual(len(examples), len(baseline) + 6)
                self.assertEqual(examples.binding["manifest"], baseline.binding["manifest"])
                self.assertEqual(examples.binding["shards"]["000000"], baseline.binding["shards"]["000000"])
                self.assertEqual({row["patch"] for row, _, _ in examples if row["split"] == "train" and
                                  row.get("family") == "wavetable:pulse"}, {500000, 500001})
                self.assertEqual({row["patch"] for row, _, _ in examples if row["split"] == "validation" and
                                  row.get("family") == "wavetable:pulse"}, {14})
                self.assertEqual(model.coverage(examples, contract)["Source 1 Wavetable Asset"]["choices"]["train"]["pulse"], 6)
                self.assertEqual(model.coverage(examples, contract)["Source 1 Wavetable Asset"]["choices"]["validation"]["pulse"], 3)
            self.assertEqual({path: snapshot(path) for path in (base, pulse)}, original)

    def test_packaged_and_mixed_training_keep_contracts_and_old_packages(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            transfer.package(base, base_package, contract)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            self.assertEqual(set(data.read_json(pulse_package / "parameter-fingerprints.json")),
                             {"500000", "500001"})
            for baseline, extra in ((base_package, pulse_package), (base, pulse_package), (base_package, pulse)):
                with self.subTest(baseline=baseline.name, supplement=extra.name):
                    with supplement.training_view(baseline, extra, root / "output", contract, [base]) as examples:
                        self.assertEqual(len(examples), 51)
                        self.assertEqual({row["split"] for row, _, _ in examples if row["patch"] >= 500000}, {"train"})
                        self.assertEqual({row["split"] for row, _, _ in examples if row["patch"] == 14}, {"validation"})
            (pulse_package / "parameter-fingerprints.json").unlink()
            with self.assertRaisesRegex(ValueError, "no parameter fingerprints"):
                with supplement.training_view(base, pulse_package, root / "output", contract):
                    pass

    def test_packaged_baseline_requires_native_proof_and_rejects_parameter_overlap(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            transfer.package(base, base_package, contract)
            with self.assertRaisesRegex(ValueError, "packaged baseline requires --base native document shards"):
                with supplement.training_view(base_package, pulse_package, root / "output", contract):
                    pass
            with self.assertRaisesRegex(ValueError, "packaged baseline requires --base native document shards"):
                with supplement.training_view(base_package, pulse, root / "output", contract):
                    pass
            documents = base / "documents" / "000000.json.gz"
            baseline = data.read_json(documents)
            extra = data.read_json(pulse / "documents" / "005000.json.gz")[0]
            baseline[14]["ops"] = extra["ops"]
            data.write_json(documents, baseline)
            marker = base / "completion" / "000000.json"
            value = data.read_json(marker)
            value["files"]["documents/000000.json.gz"] = data.file_digest(documents)
            marker.write_text(json.dumps(value))
            collision = root / "collision-package"
            transfer.package(base, collision, contract)
            self.assertEqual(data.parameter_fingerprint(baseline[14]["ops"]), extra["parameter_fingerprint"])
            self.assertNotEqual(baseline[14]["patch"], extra["patch"])
            with self.assertRaisesRegex(ValueError, "base and supplement parameters overlap: 14 and 500000"):
                with supplement.training_view(collision, pulse_package, root / "output", contract, [base]):
                    pass
            with self.assertRaisesRegex(ValueError, "native baseline completion differs from transfer"):
                with supplement.training_view(base_package, pulse_package, root / "output", contract, [base]):
                    pass

    def test_packaged_baseline_requires_every_native_shard(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            with patch.object(data, "ROOT", root / "repo"), patch.object(lab, "PROBE", str(data.SCHEMA)), \
                 patch.object(lab, "Renderer", return_value=FakeRenderer()), patch.object(data, "render", side_effect=fake_render):
                generate(base, 100, 2, plans=False)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            transfer.package(base, base_package, contract)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            partial = root / "partial"
            for name in ("documents/000000.json.gz", "completion/000000.json", "000000.json.gz"):
                supplement.link(base / name, partial / name)
            with self.assertRaisesRegex(ValueError, "does not cover packaged baseline shards: 000001"):
                with supplement.training_view(base_package, pulse_package, root / "output", contract, [partial]):
                    pass

    def test_v2_baseline_accepts_v1_supplement_shards(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            transfer.package(base, base_package, contract)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            path = base_package / "transfer.json"
            value = data.read_json(path)
            value["format"] = "prism-scratch-transfer-v2"
            path.write_text(json.dumps(value))
            with patch.object(transfer, "FORMAT", "prism-scratch-transfer-v2"):
                with supplement.training_view(base_package, pulse_package, root / "output", contract, [base]) as examples:
                    self.assertEqual(len(examples), 51)

    def test_streamed_v2_baseline_and_local_supplement_preserve_sources(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            cloud_package(base, base_package, contract, retained=True)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            remote = root / "remote"
            remote.mkdir()
            (remote / "000000.npz").write_bytes((base_package / "000000.npz").read_bytes())
            (base_package / "000000.npz").unlink()
            (base / "000000.npz").unlink()
            nested = root / "native"
            for name in ("completion/000000.json", "documents/000000.json.gz", "000000.json.gz"):
                supplement.link(base / name, nested / "000000" / name)
            original = {path: snapshot(path) for path in (base, pulse, base_package, pulse_package, remote)}
            store = RemoteStore(base_package, remote)
            with supplement.training_view(base_package, pulse_package, root / "output", contract, [nested], store) as examples:
                self.assertEqual(len(examples), 51)
                self.assertEqual({row["split"] for row, _, _ in examples if row["patch"] >= 500000}, {"train"})
                self.assertEqual({row["patch"] for row, _, _ in examples if row["split"] == "validation" and
                                  row["family"] == "wavetable:pulse"}, {14})
                self.assertEqual(store.names, [])
                self.assertIs(examples[0][1].store.store, store)
                self.assertIsNone(examples[-1][1].store)
                model.batch([examples[0], examples[-1]], contract)
                model.batch([examples[0]], contract)
                self.assertEqual(store.names, ["baseline/000000.npz"])
                self.assertEqual(len(list((remote / "cache").iterdir())), 1)
            self.assertEqual({path: snapshot(path) for path in (base, pulse, base_package, pulse_package, remote)
                              if path != remote}, {path: original[path] for path in (base, pulse, base_package, pulse_package)})
            self.assertEqual((remote / "000000.npz").read_bytes(), original[remote][Path("000000.npz")])
            self.assertEqual(len(supplement.baseline_fingerprints(base_package, [base], contract)), 15)

    @unittest.skipUnless(importlib.util.find_spec("torch"), "requires PyTorch")
    def test_mixed_stream_and_local_supplement_have_same_binding_schedule_and_checkpoint(self):
        import torch
        import scratch_model as model
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            cloud_package(base, base_package, contract, retained=True)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            archive = base_package / "000000.npz"
            remote = root / "remote"
            remote.mkdir()
            (remote / archive.name).write_bytes(archive.read_bytes())
            results = []
            for streamed in (False, True):
                if streamed:
                    archive.unlink()
                store = RemoteStore(base_package, remote) if streamed else None
                output = root / ("streamed" if streamed else "local")
                with supplement.training_view(base_package, pulse_package, output, contract, [base], store) as examples:
                    rows = [row for row, _, _ in examples]
                    train_rows = [row for row in examples if row[0]["split"] == "train"]
                    steps = sum((len(shard) + 7) // 8 for shard in model.training_shards(train_rows))
                    generator = torch.Generator().manual_seed(68)
                    order = model.training_order(train_rows, generator)
                    selected = model.family_mixed_batches(train_rows, order, generator, 8, steps)
                    self.assertEqual(len(selected), steps)
                    trained = model.train(examples, contract, output, epochs=1, batch_size=8, max_steps=steps,
                                          family_mixed=True)
                    results.append((examples.binding, rows, selected, trained.state_dict(),
                                    model.read_json(output / "metrics.jsonl")))
                if store:
                    self.assertEqual(store.names, ["baseline/000000.npz"])
                    self.assertEqual(store.store.capacity, 2)
            for left, right in zip(results[0][:3], results[1][:3]):
                self.assertEqual(left, right)
            for key, value in results[0][3].items():
                torch.testing.assert_close(value, results[1][3][key])
            self.assertEqual(results[0][4], results[1][4])
            self.assertEqual(model.Feature.capacity, 2)

    def test_stream_stores_isolate_sibling_outputs_and_eviction(self):
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            datasets, outputs, clients, metadata = [], [], {}, {}
            prefixes = ("000000", "000001", "000002")
            for name in ("first", "second"):
                dataset = root / (name + "-dataset")
                dataset.mkdir()
                (dataset / "transfer.json").write_text("{}")
                datasets.append(dataset)
                outputs.append(root / name)
                payloads = {f"{name}/{prefix}.npz": (b"shared-000000" if prefix == "000000" else
                                                     f"{name}-{prefix}".encode()) for prefix in prefixes}
                clients[name] = FakeBlobClient(payloads)
                metadata[dataset] = {"shards": {prefix: {"npz_sha256": data.digest(payloads[f"{name}/{prefix}.npz"])}
                                                for prefix in prefixes}}
            with fake_azure(clients), patch.object(transfer, "read_transfer", side_effect=lambda dataset, contract: metadata[dataset]):
                stores = []
                for name, dataset, output in zip(("first", "second"), datasets, outputs):
                    with patch.dict(os.environ, {"PRISM_DATASET": name}):
                        stores.append(supplement.stream_store(dataset, output, None))
            first, second = stores
            for prefix in prefixes[:2]:
                self.assertEqual(first.get(Path(prefix + ".npz")).read_bytes(),
                                 clients["first"].payloads[f"first/{prefix}.npz"])
                self.assertEqual(second.get(Path(prefix + ".npz")).read_bytes(),
                                 clients["second"].payloads[f"second/{prefix}.npz"])
            self.assertEqual(first.get(Path("000002.npz")).read_bytes(), b"first-000002")
            self.assertFalse((first.directory / "000000.npz").exists())
            self.assertTrue((second.directory / "000000.npz").exists())
            self.assertEqual(second.get(Path("000000.npz")).read_bytes(), b"shared-000000")
            self.assertEqual(clients["second"].names, ["second/000000.npz", "second/000001.npz"])
            self.assertEqual(second.get(Path("000002.npz")).read_bytes(), b"second-000002")
            self.assertEqual((first.directory / "000002.npz").read_bytes(), b"first-000002")
            self.assertFalse((second.directory / "000001.npz").exists())
            self.assertTrue(first.directory.name.startswith(".scratch-shards-first-"))
            self.assertTrue(second.directory.name.startswith(".scratch-shards-second-"))
            first.close()
            second.close()

    def test_stream_preserves_preexisting_cache_and_owns_unique_directories(self):
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            dataset, output = root / "dataset", root / "output"
            dataset.mkdir()
            (dataset / "transfer.json").write_text("{}")
            old = root / ".scratch-shards-output"
            old.mkdir()
            (old / "000000.npz").write_bytes(b"user shard")
            (old / "keep.txt").write_bytes(b"user file")
            payload = b"downloaded shard"
            client = FakeBlobClient({"baseline/000000.npz": payload})
            metadata = {"shards": {"000000": {"npz_sha256": data.digest(payload)}}}
            with fake_azure({"baseline": client}), patch.dict(os.environ, {"PRISM_DATASET": "baseline"}), \
                 patch.object(transfer, "read_transfer", return_value=metadata):
                first = supplement.stream_store(dataset, output, None)
                second = supplement.stream_store(dataset, output, None)
            try:
                self.assertEqual(first.get(Path("000000.npz")).read_bytes(), payload)
                self.assertEqual((old / "000000.npz").read_bytes(), b"user shard")
                self.assertEqual((old / "keep.txt").read_bytes(), b"user file")
                self.assertNotEqual(first.directory, old)
                self.assertNotEqual(second.directory, old)
                self.assertNotEqual(first.directory, second.directory)
                self.assertEqual(first.directory.parent, root)
                self.assertTrue(first.directory.name.startswith(".scratch-shards-output-"))
                self.assertEqual(second.get(Path("000000.npz")).read_bytes(), payload)
                first.close()
                self.assertFalse(first.directory.exists())
                self.assertTrue((second.directory / "000000.npz").exists())
                self.assertEqual((old / "000000.npz").read_bytes(), b"user shard")
            finally:
                getattr(first, "close", lambda: None)()
                getattr(second, "close", lambda: None)()
            self.assertFalse(second.directory.exists())
            self.assertEqual(snapshot(old), {Path("000000.npz"): b"user shard", Path("keep.txt"): b"user file"})

    def test_stream_failure_cleans_only_its_cache(self):
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            dataset, output = root / "dataset", root / "output"
            dataset.mkdir()
            (dataset / "transfer.json").write_text("{}")
            old = root / ".scratch-shards-output"
            old.write_bytes(b"user cache path")
            client = FakeBlobClient({"baseline/000000.npz": b"wrong"})
            metadata = {"shards": {"000000": {"npz_sha256": data.digest(b"expected")}}}
            with fake_azure({"baseline": client}), patch.dict(os.environ, {"PRISM_DATASET": "baseline"}), \
                 patch.object(transfer, "read_transfer", return_value=metadata):
                with self.assertRaisesRegex(ValueError, "blob shard hash differs"):
                    with supplement.streaming(dataset, output, None, True) as store:
                        directory = store.directory
                        store.get(Path("000000.npz"))
            self.assertFalse(directory.exists())
            self.assertEqual(old.read_bytes(), b"user cache path")
            self.assertEqual(list(root.glob(".scratch-shards-output-*")), [])

    def test_stream_requires_complete_and_consistent_v2_provenance(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            cloud_package(base, base_package, contract)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            (base_package / "000000.npz").unlink()
            store = RemoteStore(base_package, root)
            path = base_package / "transfer.json"
            original = path.read_bytes()
            for field, expected in (("source_completion_sha256", "native baseline completion differs"),
                                    ("labels_sha256", "native baseline labels differ"),
                                    ("features_sha256", "native baseline features differ")):
                with self.subTest(field=field):
                    value = data.read_json(path)
                    value["shards"]["000000"]["source"][field] = "a" * 64
                    marker = base_package / "completion" / "000000.json"
                    previous = marker.read_bytes()
                    marker.write_text(json.dumps(value["shards"]["000000"]["source"]))
                    value["shards"]["000000"]["completion_sha256"] = data.file_digest(marker)
                    path.write_text(json.dumps(value))
                    store.transfer = value
                    with self.assertRaisesRegex(ValueError, expected):
                        with supplement.training_view(base_package, pulse_package, root / "output", contract, [base], store):
                            pass
                    marker.write_bytes(previous)
                    path.write_bytes(original)
            store.transfer = data.read_json(path)
            with self.assertRaisesRegex(ValueError, "packaged baseline requires --base"):
                with supplement.training_view(base_package, pulse_package, root / "output", contract, (), store):
                    pass
            self.assertEqual(store.names, [])
            with self.assertRaisesRegex(ValueError, "requires a packaged baseline"):
                with supplement.training_view(base, pulse_package, root / "output", contract, (), store):
                    pass
            self.assertEqual(store.names, [])
            archive = pulse_package / "005000.npz"
            archive.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "shard hash differs"):
                with supplement.training_view(base_package, pulse_package, root / "output", contract, [base], store):
                    pass
            self.assertEqual(store.names, [])

    def test_training_rejects_overlap_frozen_split_and_contract_changes(self):
        import scratch_model as model
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            marker = pulse / "completion" / "000000.json"
            marker.write_bytes((pulse / "completion" / "005000.json").read_bytes())
            with self.assertRaisesRegex(ValueError, "shard IDs overlap"):
                with supplement.training_view(base, pulse, root / "output", contract):
                    pass
            marker.unlink()
            manifest = base / "manifest.json"
            original = manifest.read_bytes()
            value = data.read_json(manifest)
            value["seed"] = 69
            manifest.write_text(json.dumps(value))
            with self.assertRaisesRegex(ValueError, "shard completion seed differs"):
                with supplement.training_view(base, pulse, root / "output", contract):
                    pass
            manifest.write_bytes(original)
            documents = base / "documents" / "000000.json.gz"
            rows = data.read_json(documents)
            rows[14]["split"] = "train"
            data.write_json(documents, rows)
            with self.assertRaisesRegex(ValueError, "frozen base Pulse patch is not validation"):
                with supplement.training_view(base, pulse, root / "output", contract):
                    pass

    def test_training_cli_uses_existing_trainer_and_checkpoint_binding(self):
        import scratch_model as model
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            output = root / "output"
            calls = {}
            def train(examples, contract, destination, *args, **kwargs):
                calls.update(examples=examples, contract=contract, destination=destination, args=args, kwargs=kwargs)
                return "trained"
            def export(trained, contract, destination, **kwargs):
                calls.update(trained=trained, export=destination, options=kwargs)
            with patch.object(model, "train", side_effect=train), patch.object(model, "export", side_effect=export), \
                 patch.object(supplement, "evaluate_waveforms", return_value={"validation": {}}), \
                 patch.object(sys, "argv", ["scratch_supplement.py", "train", "--dataset", str(base),
                                            "--supplement", str(pulse), "--output", str(output),
                                            "--epochs", "2", "--batch-size", "3", "--shard-cache", "4",
                                            "--max-steps", "5"]):
                supplement.main()
            self.assertEqual(len(calls["examples"]), 51)
            self.assertEqual(calls["destination"], output)
            self.assertEqual(calls["export"], output)
            self.assertEqual(calls["trained"], "trained")
            self.assertEqual(calls["args"][:2], (2, 3))
            self.assertEqual(calls["args"][-1], calls["examples"].binding)
            self.assertEqual(calls["kwargs"], {"max_steps": 5})
            self.assertEqual(calls["options"]["coverage_path"], output / "coverage.json")
            self.assertEqual(model.Feature.capacity, 4)
            model.Feature.capacity = 2
            with patch.object(model, "train", side_effect=train), patch.object(model, "export"), \
                 patch.object(supplement, "evaluate_waveforms", return_value={}), \
                 patch.object(sys, "argv", ["scratch_supplement.py", "train", "--dataset", str(base),
                                            "--supplement", str(pulse), "--output", str(output),
                                            "--family-mixed", "--max-steps", "1"]):
                supplement.main()
            self.assertEqual(calls["kwargs"], {"max_steps": 1, "family_mixed": True})
            for flag in ("--resume",):
                with patch.object(sys, "argv", ["scratch_supplement.py", "train", "--dataset", str(base),
                                                "--supplement", str(pulse), "--output", str(output),
                                                "--family-mixed", flag]), patch("sys.stderr"):
                    with self.assertRaisesRegex(SystemExit, "2"):
                        supplement.main()
            with patch.object(sys, "argv", ["scratch_supplement.py", "evaluate", "--dataset", str(base),
                                            "--output", str(output), "--family-mixed"]), patch("sys.stderr"):
                with self.assertRaisesRegex(SystemExit, "2"):
                    supplement.main()
            unsafe = base / "new-output"
            with patch.object(model, "train") as train, patch.object(sys, "argv", [
                    "scratch_supplement.py", "train", "--dataset", str(base), "--supplement", str(pulse),
                    "--output", str(unsafe)]):
                with self.assertRaisesRegex(ValueError, "outside source datasets"):
                    supplement.main()
            self.assertFalse(unsafe.exists())
            train.assert_not_called()
            for flags in (["--max-steps", "0"], ["--max-steps", "5", "--resume"]):
                with patch.object(sys, "argv", ["scratch_supplement.py", "train", "--dataset", str(base),
                                                "--supplement", str(pulse), "--output", str(output), *flags]), \
                     patch("sys.stderr"):
                    with self.assertRaisesRegex(SystemExit, "2"):
                        supplement.main()
            output = root / "insufficient"
            with patch.object(sys, "argv", ["scratch_supplement.py", "train", "--dataset", str(base),
                                            "--supplement", str(pulse), "--output", str(output),
                                            "--max-steps", "1000"]), \
                 (nullcontext() if importlib.util.find_spec("torch") else
                  patch.dict(sys.modules, {"torch": ModuleType("torch")})):
                with self.assertRaisesRegex(ValueError, "max-steps 1000 exceeds 1 epoch"):
                    supplement.main()
            self.assertFalse(output.exists())

    def test_stream_cli_passes_only_baseline_store_to_existing_trainer(self):
        import scratch_model as model
        import scratch_transfer as transfer
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            cloud_package(base, base_package, contract)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            remote = root / "remote"
            remote.mkdir()
            (remote / "000000.npz").write_bytes((base_package / "000000.npz").read_bytes())
            (base_package / "000000.npz").unlink()
            store = RemoteStore(base_package, remote)
            calls = {}
            def train(examples, contract, output, *args, **kwargs):
                calls.update(examples=examples, binding=args[-1], kwargs=kwargs)
                model.batch([examples[0], examples[-1]], contract)
                return "trained"
            with patch.object(supplement, "stream_store", return_value=store) as stream, \
                 patch.object(model, "train", side_effect=train), patch.object(model, "export"), \
                 patch.object(supplement, "evaluate_waveforms", return_value={}), \
                 patch.object(sys, "argv", ["scratch_supplement.py", "train", "--dataset", str(base_package),
                                            "--supplement", str(pulse_package), "--base", str(base),
                                            "--output", str(root / "output"), "--stream", "--family-mixed"]):
                supplement.main()
            stream.assert_called_once()
            self.assertEqual(len(calls["examples"]), 51)
            self.assertEqual(calls["binding"], calls["examples"].binding)
            self.assertEqual(calls["kwargs"], {"family_mixed": True})
            self.assertEqual(store.names, ["baseline/000000.npz"])
            self.assertEqual(store.store.capacity, 2)

    def test_waveform_metrics_report_precision_recall_and_absent_choices(self):
        import scratch_model as model
        contract = model.vocabulary()
        def item(split, wave):
            value = data.model_rows([data.label(68, 1, .1)])[0]
            value["split"] = split
            value["values"]["Source 1 Wavetable Asset"] = wave
            return value, None, 100
        examples = [item("validation", "pulse"), item("validation", "sine"), item("train", "pulse")]
        result = supplement.waveform_results(examples, ["pulse", "pulse", "sine"], contract)
        self.assertEqual(result["validation"]["pulse"],
                         {"actual": 1, "predicted": 2, "correct": 1, "precision": .5, "recall": 1})
        self.assertEqual(result["validation"]["sine"],
                         {"actual": 1, "predicted": 0, "correct": 0, "precision": None, "recall": 0})
        self.assertEqual(result["train"]["pulse"]["recall"], 0)
        self.assertEqual(result["train"]["sawtooth"]["precision"], None)
        with self.assertRaisesRegex(ValueError, "predictions differ"):
            supplement.waveform_results(examples, ["pulse"], contract)

    @unittest.skipUnless(all(importlib.util.find_spec(name) for name in ("torch", "onnx", "onnxruntime")),
                         "requires PyTorch, ONNX and ONNX Runtime")
    def test_actual_streamed_v2_train_evaluate_export(self):
        import torch
        import scratch_model as model
        import scratch_transfer as transfer
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            cloud_package(base, base_package, contract, retained=True)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            archive = base_package / "000000.npz"
            client = FakeBlobClient({"baseline/000000.npz": archive.read_bytes()})
            archive.unlink()
            (base / "000000.npz").unlink()
            original = {path: snapshot(path) for path in (base, pulse, base_package, pulse_package)}
            output = root / "output"
            old = root / ".scratch-shards-output"
            old.mkdir()
            (old / "000000.npz").write_bytes(b"user shard")
            stores = []
            stream_store = supplement.stream_store
            def capture(dataset, output, contract):
                store = stream_store(dataset, output, contract)
                stores.append(store)
                return store
            arguments = ["--dataset", str(base_package), "--supplement", str(pulse_package),
                         "--base", str(base), "--output", str(output), "--stream", "--batch-size", "8",
                         "--device", "cpu"]
            trained_metrics, evaluated = StringIO(), StringIO()
            with fake_azure({"baseline": client}), patch.dict(os.environ, {"PRISM_DATASET": "baseline"}), \
                 patch.object(supplement, "stream_store", side_effect=capture):
                with redirect_stdout(trained_metrics), patch.object(sys, "argv", [
                        "scratch_supplement.py", "train", *arguments, "--epochs", "1"]):
                    supplement.main()
                self.assertTrue((output / "checkpoint.pt").is_file())
                self.assertTrue((output / "model.onnx").is_file())
                self.assertTrue((output / "manifest.json").is_file())
                with redirect_stdout(evaluated), patch.object(sys, "argv", [
                        "scratch_supplement.py", "evaluate", *arguments]):
                    supplement.main()
            metrics = json.loads(trained_metrics.getvalue())
            self.assertEqual(metrics["validation"]["pulse"]["actual"], 3)
            self.assertEqual(metrics["train"]["pulse"]["actual"], 6)
            self.assertEqual(json.loads(evaluated.getvalue()), metrics)
            self.assertEqual(client.names, ["baseline/000000.npz", "baseline/000000.npz"])
            self.assertEqual(len(stores), 2)
            self.assertTrue(all(store.capacity == 2 for store in stores))
            self.assertNotEqual(stores[0].directory, stores[1].directory)
            self.assertTrue(all(store.directory.parent == root and store.directory.name.startswith(".scratch-shards-output-")
                                and not store.directory.exists() for store in stores))
            self.assertEqual((old / "000000.npz").read_bytes(), b"user shard")
            self.assertEqual({path.name for path in output.iterdir()},
                             {"checkpoint.pt", "coverage.json", "metrics.jsonl", "model.onnx", "manifest.json"})
            manifest = data.read_json(output / "manifest.json")
            self.assertEqual(manifest["model"]["sha256"], model.digest(output / "model.onnx"))
            self.assertEqual(manifest["checkpoint_sha256"], model.digest(output / "checkpoint.pt"))
            self.assertEqual({path: snapshot(path) for path in (base, pulse, base_package, pulse_package)}, original)

    @unittest.skipUnless(all(importlib.util.find_spec(name) for name in ("torch", "onnx", "onnxruntime")),
                         "requires PyTorch, ONNX and ONNX Runtime")
    def test_actual_tiny_train_evaluate_export(self):
        import torch
        import scratch_model as model
        import scratch_transfer as transfer
        previous = torch.get_num_threads()
        torch.set_num_threads(1)
        self.addCleanup(torch.set_num_threads, previous)
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
            root = Path(temporary)
            base, pulse = rendered(root)
            contract = model.vocabulary()
            base_package, pulse_package = root / "base-package", root / "pulse-package"
            transfer.package(base, base_package, contract)
            supplement.package(pulse, pulse_package, contract, 500000, 500002)
            original = {path: snapshot(path) for path in (base, pulse, base_package, pulse_package)}
            output = root / "output"
            trained_metrics = StringIO()
            with redirect_stdout(trained_metrics), patch.object(sys, "argv", [
                    "scratch_supplement.py", "train", "--dataset", str(base_package),
                    "--supplement", str(pulse_package), "--base", str(base), "--output", str(output),
                    "--epochs", "1", "--batch-size", "8", "--device", "cpu"]):
                supplement.main()
            self.assertTrue((output / "checkpoint.pt").is_file())
            self.assertTrue((output / "model.onnx").is_file())
            self.assertTrue((output / "manifest.json").is_file())
            metrics = json.loads(trained_metrics.getvalue())
            self.assertEqual(metrics["validation"]["pulse"]["actual"], 3)
            self.assertEqual(metrics["train"]["pulse"]["actual"], 6)
            evaluated = StringIO()
            with redirect_stdout(evaluated), patch.object(sys, "argv", [
                    "scratch_supplement.py", "evaluate", "--dataset", str(base_package),
                    "--supplement", str(pulse_package), "--base", str(base), "--output", str(output),
                    "--batch-size", "8", "--device", "cpu"]):
                supplement.main()
            self.assertEqual(json.loads(evaluated.getvalue()), metrics)
            self.assertEqual({path: snapshot(path) for path in (base, pulse, base_package, pulse_package)}, original)


if __name__ == "__main__":
    unittest.main()
