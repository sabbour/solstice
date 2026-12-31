#!/usr/bin/env python3
"""Tests for the local differential listening report."""

import array
import contextlib
import copy
import ctypes
import io
import itertools
import json
import math
import os
import shutil
import struct
import sys
import tempfile
import threading
import time
import unittest
import urllib.parse
from pathlib import Path
from unittest import mock

import delay_close
import parity_report
import parity_run


RATE = 48000
FRAMES = parity_report.SPECTRUM_WINDOW * 2
TEST_ROOT = parity_report.REPO / "build" / "differential-report-test"
CAMPAIGN_42 = (parity_report.REPO / "test-data" / "equator2-2.0.11" / "evidence"
               / "equator2-differential-symmetric-42.json")
DATA_START = '<script id="report-data" type="application/json">'
TEST_RUNNER = "A" * 64
TEST_REFERENCE_HASH = "B" * 64
TEST_PROVENANCE = {
    "sourceRevision": "C" * 40,
    "sourceDirty": False,
    "manifestSha256": "D" * 64,
    "runnerSha256": TEST_RUNNER,
    "build": "built-from-source",
}


def write_wav(path, gain):
    samples = array.array("f", (gain * math.sin(index * 0.05) for index in range(FRAMES * 2)))
    data = samples.tobytes()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(struct.pack(
        "<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(data), b"WAVE", b"fmt ", 16,
        parity_report.WAVE_FORMAT_IEEE_FLOAT, 2, RATE, RATE * 8, 8, 32, b"data", len(data)) + data)


def fake_mp3(source, target):
    target.write_bytes(b"ID3" + Path(source).name.encode())


def report_data(html):
    return json.loads(html.split(DATA_START, 1)[1].split("</script>", 1)[0])


def engine_runs(count):
    return [{"audioSha256": f"{run:064x}", "latencyFrames": 0, "peak": 0.5} for run in range(count)]


def engine_evidence():
    return {
        "equator2": {
            "plugin": "Equator2.vst3",
            "version": "2.5.2",
            "vst3Sha256": TEST_REFERENCE_HASH,
        },
        "solstice": {"runnerSha256": TEST_RUNNER},
    }


def write_run(run_dir):
    pairs = []
    rendered = {"mismatch-case": (1, 2), "asset-case": (1,), "anchor-wavetable-default-1": (1,)}
    for case_id, numbers in rendered.items():
        for run in numbers:
            equator2 = f"{case_id}/run-{run}-equator2-a.wav"
            solstice = f"{case_id}/run-{run}-solstice-b.wav"
            write_wav(run_dir / equator2, 0.5)
            write_wav(run_dir / solstice, 0.25)
            pairs.append((case_id, {
                "run": run, "equator2A": equator2, "solsticeB": solstice,
                "equator2TrimmedSha256": parity_report.wav_payload_hash(run_dir / equator2),
                "solsticeTrimmedSha256": parity_report.wav_payload_hash(run_dir / solstice),
            }))
    runs = lambda case_id: [entry for owner, entry in pairs if owner == case_id]
    blocker = {"stage": "load", "message": "Equator2 rejected the preset </script>."}
    index = {
        "format": parity_report.INDEX_FORMAT, "runId": "20261213-000000Z-test",
        "sampleRate": RATE, "channels": 2, "frames": FRAMES, "campaign": "campaign.json",
        "cases": [
            {"caseId": "mismatch-case", "kind": "case", "family": "Sources", "status": "mismatch",
             "firstFailure": {"stage": "metric", "message": "rmsDb"},
             "metrics": {"rmsDb": {"kind": "level", "equator2": -6.0, "solstice": -12.0,
                                   "difference": 6.0, "tolerance": 0.5, "matches": False}},
             "runs": runs("mismatch-case")},
            {"caseId": "blocked-case", "kind": "case", "family": "Effects", "status": "blocked",
             "firstFailure": blocker, "metrics": {}, "runs": []},
            {"caseId": "asset-case", "kind": "case", "family": "Sources", "status": "metric-pass",
             "firstFailure": None, "metrics": {}, "runs": runs("asset-case")},
            {"caseId": "anchor-wavetable-default-1", "kind": "anchor", "position": 0,
             "family": "Load history", "status": "anchor", "firstFailure": None, "metrics": {},
             "runs": runs("anchor-wavetable-default-1")},
        ],
    }
    campaign = {
        "schema": parity_report.CAMPAIGN_SCHEMA, "caseCount": 3,
        "provenance": copy.deepcopy(TEST_PROVENANCE),
        "cases": [
            {"id": "mismatch-case", "status": "mismatch", "source": "pink-noise", "assets": [],
             "runs": {"equator2": engine_runs(2), "solstice": engine_runs(2)},
             "referenceEngine": "Equator2.vst3 2.5.2", "engines": engine_evidence()},
            {"id": "blocked-case", "status": "blocked", "firstFailure": blocker,
             "source": "white-noise", "assets": [], "referenceEngine": "Equator2.vst3 2.5.2",
             "engines": engine_evidence()},
            {"id": "asset-case", "status": "metric-pass", "source": "pink-noise",
             "assets": [{"kind": "wavetable", "id": "table", "inputs": []}],
             "runs": {"equator2": engine_runs(1), "solstice": engine_runs(1)},
             "referenceEngine": "Equator2.vst3 2.5.2", "engines": engine_evidence()},
        ],
        "anchors": [{"id": "anchor-wavetable-default", "position": 0, "measured": True,
                     "runs": {"equator2": engine_runs(1), "solstice": engine_runs(1)},
                     "referenceEngine": "Equator2.vst3 2.5.2", "engines": engine_evidence()}],
    }
    for entry in index["cases"]:
        entry["pairCount"] = len(entry["runs"])
    (run_dir / "index.json").write_text(json.dumps(index), encoding="utf-8")
    (run_dir / "campaign.json").write_text(json.dumps(campaign), encoding="utf-8")
    return index, campaign


class DelayCloseTests(unittest.TestCase):
    def test_reference_gap_expands_only_the_rms_limit(self):
        row = {
            "case": "repeat probe",
            "sameInputConstruction": True, "inputReadbackMatches": True,
            "targetLatencyFrames": 0, "dryInputLatencyFrames": 0,
            "audioFiles": {"runs": [{"solsticeTrimmedSha256": "A" * 64} for _ in range(2)]},
            "metrics": [{"name": "outputRmsDb", "equator2": -20.0},
                        {"name": "peakDb", "difference": 0.5},
                        {"name": "sideRmsDb", "difference": 0.5}],
            "residualTolerance": 0.01 + 1 / 32768,
            "residualRms": 0.012,
        }
        result = delay_close.close_metrics(row)
        self.assertFalse(result["close"])
        self.assertTrue(result["adjustedClose"])
        self.assertAlmostEqual(result["deterministicLowerBound"], 0.005)
        row["residualRms"] = 0.014
        self.assertFalse(delay_close.close_metrics(row)["adjustedClose"])
        row["residualRms"] = 0.005
        row["residualTolerance"] = 1 / 32768
        self.assertFalse(delay_close.close_metrics(row)["adjustedClose"])
        row["residualTolerance"] += 0.01
        row["metrics"][2]["difference"] = 0.51
        self.assertFalse(delay_close.close_metrics(row)["adjustedClose"])
        row["audioFiles"]["runs"][1]["solsticeTrimmedSha256"] = "B" * 64
        with self.assertRaisesRegex(ValueError, "identical native"):
            delay_close.close_metrics(row)


class ParityReportTests(unittest.TestCase):
    def setUp(self):
        TEST_ROOT.mkdir(parents=True, exist_ok=True)
        self.folder = tempfile.TemporaryDirectory(dir=TEST_ROOT)
        self.run_dir = Path(self.folder.name)
        self.index, self.campaign = write_run(self.run_dir)

    def tearDown(self):
        self.folder.cleanup()

    def test_report_has_one_row_for_each_case_anchor_and_blocker(self):
        output, public, report = parity_report.write_report(self.run_dir / "index.json", workers=1)

        self.assertEqual(output, self.run_dir.resolve() / "report.html")
        self.assertIsNone(public)
        self.assertIsNone(report["public"])
        self.assertFalse((self.run_dir / parity_report.PUBLIC_FOLDER).exists())
        cases = {case["id"]: case for case in report["cases"]}
        self.assertEqual(list(cases),
                         ["mismatch-case", "blocked-case", "asset-case", "anchor-wavetable-default-1"])
        self.assertEqual(report["counts"]["mismatch"], 1)
        self.assertEqual(report["counts"]["blocked"], 1)
        self.assertEqual(report["counts"]["metric-pass"], 1)
        self.assertEqual(report["counts"]["anchor"], 1)

        blocked = cases["blocked-case"]
        self.assertEqual(blocked["runs"], [])
        self.assertIsNone(blocked["analysis"])
        self.assertEqual(blocked["firstFailure"], self.campaign["cases"][1]["firstFailure"])

        mismatch = cases["mismatch-case"]
        self.assertEqual(mismatch["referenceEngine"], "Equator2.vst3 2.5.2")
        self.assertEqual(mismatch["firstFailedMetric"], "rmsDb")
        self.assertEqual([run["run"] for run in mismatch["runs"]], [1, 2])
        for case in (mismatch, cases["asset-case"], cases["anchor-wavetable-default-1"]):
            links = [case["analysis"]] + [run[engine]["href"] for run in case["runs"]
                                          for engine in parity_report.ENGINES]
            for link in links:
                self.assertNotIn(":", link)
                self.assertFalse(link.startswith("/"))
                self.assertTrue((self.run_dir / link).is_file(), link)
            self.assertTrue(all(run[engine]["mp3"] is None for run in case["runs"]
                                for engine in parity_report.ENGINES))

        analysis = (self.run_dir / mismatch["analysis"]).read_text(encoding="ascii")
        prefix = 'window.parityAnalysis("mismatch-case",'
        self.assertTrue(analysis.startswith(prefix))
        plots = json.loads(analysis[len(prefix):].rstrip().removesuffix(");"))
        self.assertEqual([plot["run"] for plot in plots], [1, 2])
        self.assertGreater(plots[0]["levels"]["residualRmsDb"], parity_report.LEVEL_FLOOR_DB)

        html = output.read_text(encoding="utf-8")
        template = parity_report.TEMPLATE.read_text(encoding="utf-8")
        self.assertNotIn("http://", html)
        self.assertNotIn("https://", html)
        self.assertEqual(html.count("</script>"), template.count("</script>"))
        self.assertEqual(report_data(html), report)

    def test_public_bundle_has_only_rows_without_assets(self):
        public_dir = (self.run_dir / parity_report.PUBLIC_FOLDER).resolve()
        stale = public_dir / "asset-case" / "run-1-equator2-a.mp3"
        stale.parent.mkdir(parents=True)
        stale.write_bytes(b"old")

        output, public, report = parity_report.write_report(self.run_dir, workers=2, encoder=fake_mp3)

        self.assertEqual(public, public_dir / "index.html")
        files = sorted(path.relative_to(public_dir).as_posix()
                       for path in public_dir.rglob("*") if path.is_file())
        self.assertEqual(files, [
            "index.html", "mismatch-case/analysis.js",
            "mismatch-case/run-1-equator2-a.mp3", "mismatch-case/run-1-solstice-b.mp3",
            "mismatch-case/run-2-equator2-a.mp3", "mismatch-case/run-2-solstice-b.mp3",
        ])
        self.assertFalse(any(path.suffix in {".wav", ".json"} for path in public_dir.rglob("*")
                             if path.is_file()))
        self.assertFalse(any(part in {"asset-case", "anchor-wavetable-default-1"} for path in
                             public_dir.rglob("*") for part in path.parts if path.is_file()))
        self.assertEqual(report["public"], {"included": 2, "excluded": 2, "reasons": [
            {"reason": parity_report.ASSET_REASON, "count": 1},
            {"reason": parity_report.UNLISTED_REASON, "count": 1},
        ]})

        def resolves(base, link):
            self.assertNotIn(":", link)
            self.assertFalse(link.startswith("/"))
            target = (base / urllib.parse.unquote(link)).resolve()
            self.assertTrue(target.is_file(), link)
            return target

        html = public.read_text(encoding="utf-8")
        self.assertNotIn("../", html)
        data = report_data(html)
        self.assertEqual(data["edition"], "public")
        self.assertEqual(data["links"], {})
        self.assertEqual([case["id"] for case in data["cases"]], ["mismatch-case", "blocked-case"])
        self.assertEqual((data["counts"]["mismatch"], data["counts"]["metric-pass"],
                          data["counts"]["anchor"]), (1, 0, 0))
        self.assertNotIn(".wav", json.dumps(data))
        for case in data["cases"]:
            for run in case["runs"]:
                self.assertIsNone(run["folder"])
                for engine in parity_report.ENGINES:
                    self.assertIsNone(run[engine]["href"])
                    self.assertIn(public_dir, resolves(public_dir, run[engine]["mp3"]).parents)

        # The local report plays an MP3 copy next to the WAV file of every rendered row.
        self.assertEqual(report["edition"], "local")
        for case in report["cases"]:
            for run in case["runs"]:
                for engine in parity_report.ENGINES:
                    wav = resolves(self.run_dir, run[engine]["href"])
                    self.assertEqual(resolves(self.run_dir, run[engine]["mp3"]),
                                     wav.with_suffix(".mp3"))
        self.assertEqual(report_data(output.read_text(encoding="utf-8")), report)

    def test_public_bundle_leaves_out_asset_sources_and_unlisted_assets(self):
        self.assertIsNone(parity_report.public_exclusion({"source": "pink-noise", "assets": []}))
        for source in ("sampler", "multisample", None):
            self.assertEqual(parity_report.public_exclusion({"source": source, "assets": []}),
                             parity_report.SOURCE_REASON)
        self.assertEqual(parity_report.public_exclusion({"source": "pink-noise"}),
                         parity_report.UNLISTED_REASON)
        self.assertEqual(
            parity_report.public_exclusion(
                {"source": "pink-noise", "assets": [{"kind": "instrument"}]}),
            parity_report.ASSET_REASON)

    def test_public_bundle_requires_valid_provenance_and_row_identities(self):
        mutations = {
            "missing-provenance": lambda campaign: campaign.pop("provenance"),
            "invalid-provenance": lambda campaign: campaign["provenance"].__setitem__(
                "manifestSha256", "invalid"),
            "reference-mismatch": lambda campaign: campaign["cases"][0]["engines"][
                "equator2"].__setitem__("plugin", "Other.vst3"),
            "runner-mismatch": lambda campaign: campaign["cases"][0]["engines"][
                "solstice"].__setitem__("runnerSha256", "E" * 64),
        }
        for name, mutate in mutations.items():
            with self.subTest(name=name):
                run_dir = self.run_dir / name
                _, campaign = write_run(run_dir)
                mutate(campaign)
                (run_dir / "campaign.json").write_text(
                    json.dumps(campaign), encoding="utf-8")
                public_dir = run_dir / parity_report.PUBLIC_FOLDER
                public_dir.mkdir()
                (public_dir / "stale.html").write_text("stale", encoding="utf-8")
                wavs = sorted(path for path in run_dir.rglob("*.wav"))
                encoder = mock.Mock(side_effect=fake_mp3)

                output, public, report = parity_report.write_report(
                    run_dir, workers=1, encoder=encoder)

                self.assertEqual(public, None)
                self.assertIsNone(report["public"])
                self.assertTrue(output.is_file())
                self.assertEqual(len(report["cases"]), 4)
                self.assertFalse(public_dir.exists())
                self.assertEqual(sorted(path for path in run_dir.rglob("*.wav")), wavs)
                self.assertFalse(list(run_dir.rglob("*.mp3")))
                self.assertTrue(all(
                    run[engine]["mp3"] is None
                    for case in report["cases"]
                    for run in case["runs"]
                    for engine in parity_report.ENGINES))
                encoder.assert_not_called()

    def test_public_bundle_of_the_42_case_campaign_has_39_rows_without_assets(self):
        campaign = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        rows = [(case["id"], "case", case["status"], len(case["runs"]["equator2"]))
                for case in campaign["cases"]]
        rows += [(f"anchor-{number}", "anchor", "anchor", len(anchor["runs"]["equator2"]))
                 for number, anchor in enumerate(campaign["anchors"], 1)]
        self.assertEqual(len(rows), 48)
        run_dir = self.run_dir / "campaign-42"
        entries = []
        for case_id, kind, status, count in rows:
            runs = []
            for number in range(1, count + 1):
                pair = {
                    "run": number,
                    "equator2A": f"{case_id}/run-{number}-a.wav",
                    "solsticeB": f"{case_id}/run-{number}-b.wav",
                }
                write_wav(run_dir / pair["equator2A"], 0.5)
                write_wav(run_dir / pair["solsticeB"], 0.25)
                pair["equator2TrimmedSha256"] = parity_report.wav_payload_hash(
                    run_dir / pair["equator2A"])
                pair["solsticeTrimmedSha256"] = parity_report.wav_payload_hash(
                    run_dir / pair["solsticeB"])
                runs.append(pair)
            entries.append({"caseId": case_id, "kind": kind, "position": 0, "status": status,
                            "metrics": {}, "pairCount": count, "runs": runs})
        index = dict(self.index, cases=entries)
        (run_dir / "index.json").write_text(json.dumps(index), encoding="utf-8")
        (run_dir / "campaign.json").write_text(json.dumps(campaign), encoding="utf-8")

        _, public, report = parity_report.write_report(run_dir, encoder=fake_mp3)

        # The test reads the asset lists itself and does not use public_exclusion.
        safe = {case["id"] for case in campaign["cases"]
                if case["assets"] == [] and "noise" in case["source"]}
        self.assertEqual(len(safe), 39)
        left_out = {case["id"] for case in campaign["cases"]} - safe
        self.assertEqual(left_out, {"source-wavetable-digital", "source-sampler-nylon-guitar",
                                    "source-granular-textures"})
        self.assertTrue(all(case["assets"] for case in campaign["cases"]
                            if case["id"] in left_out))
        self.assertEqual((report["public"]["included"], report["public"]["excluded"]), (39, 9))
        folders = {path.name for path in public.parent.iterdir() if path.is_dir()}
        self.assertEqual(folders, safe)
        self.assertEqual({case["id"] for case in report_data(public.read_text("utf-8"))["cases"]},
                         safe)
        self.assertEqual([path for path in public.parent.rglob("*.wav")], [])

    def test_ffmpeg_encodes_an_mp3_file(self):
        try:
            import imageio_ffmpeg
            ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
        except (ImportError, RuntimeError):
            ffmpeg = shutil.which("ffmpeg")
        if not ffmpeg:
            self.skipTest("ffmpeg is not available.")
        target = self.run_dir / "encoded.mp3"
        encode = parity_report.mp3_encoder(parity_report.find_ffmpeg(ffmpeg))
        encode(self.run_dir / self.index["cases"][0]["runs"][0]["equator2A"], target)
        header = target.read_bytes()[:3]
        self.assertTrue(header == b"ID3" or header[0] == 0xFF, header)

    def test_missing_ffmpeg_gives_an_explicit_error(self):
        with mock.patch.object(parity_report.shutil, "which", return_value=None):
            with self.assertRaisesRegex(FileNotFoundError, "--ffmpeg PATH"):
                parity_report.find_ffmpeg()
            with self.assertRaisesRegex(FileNotFoundError, "--ffmpeg PATH"):
                parity_report.find_ffmpeg("missing-ffmpeg.exe")

    def test_wav_outside_the_run_folder_stops_the_report(self):
        self.index["cases"][0]["runs"][0]["equator2A"] = "../outside.wav"
        (self.run_dir / "index.json").write_text(json.dumps(self.index), encoding="utf-8")
        with self.assertRaises(ValueError):
            parity_report.write_report(self.run_dir, workers=1)

    def test_outcome_disagreement_stops_the_report(self):
        self.campaign["cases"][0]["status"] = "metric-pass"
        (self.run_dir / "campaign.json").write_text(json.dumps(self.campaign), encoding="utf-8")
        with self.assertRaises(ValueError):
            parity_report.write_report(self.run_dir, workers=1)

    def test_missing_wav_stops_the_report(self):
        (self.run_dir / self.index["cases"][0]["runs"][1]["solsticeB"]).unlink()
        with self.assertRaises(FileNotFoundError):
            parity_report.write_report(self.run_dir, workers=1)

    def test_wav_payload_hash_mismatch_stops_the_report(self):
        item = self.index["cases"][0]["runs"][0]
        item["equator2TrimmedSha256"] = "0" * 64
        (self.run_dir / "index.json").write_text(json.dumps(self.index), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "payload SHA-256"):
            parity_report.write_report(self.run_dir, workers=1)

    def test_index_run_numbers_and_pair_count_must_match(self):
        self.index["cases"][0]["runs"][1]["run"] = 2
        self.index["cases"][0]["runs"][0]["run"] = 2
        (self.run_dir / "index.json").write_text(json.dumps(self.index), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "exactly 1..N"):
            parity_report.write_report(self.run_dir, workers=1)

        self.index, _ = write_run(self.run_dir)
        self.index["cases"][0]["pairCount"] = 1
        (self.run_dir / "index.json").write_text(json.dumps(self.index), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "pairCount"):
            parity_report.write_report(self.run_dir, workers=1)

    def test_musical_report_is_listening_only_and_never_writes_web_audio(self):
        self.campaign["mode"] = "musical"
        for case in self.campaign["cases"]:
            case["listeningOnly"] = True
        (self.run_dir / "campaign.json").write_text(
            json.dumps(self.campaign), encoding="utf-8")

        output, public, report = parity_report.write_report(
            self.run_dir, workers=1, encoder=fake_mp3)

        self.assertIsNone(public)
        self.assertEqual(report["mode"], "musical")
        self.assertTrue(all(
            case["status"] == "listening-only"
            and case["outcome"] == "listening-only"
            for case in report["cases"]))
        self.assertFalse(list(self.run_dir.rglob("*.mp3")))
        self.assertFalse((self.run_dir / "public").exists())
        self.assertTrue(all(
            case["status"] == "listening-only"
            for case in report_data(output.read_text(encoding="utf-8"))["cases"]))


class ParityRunTests(unittest.TestCase):
    def test_musical_campaign_accepts_only_explicit_builtin_sine_metadata(self):
        row = {
            "preset": {"wavetableId": "sine"},
            "assets": [{
                "kind": "wavetable", "id": "sine",
                "inputs": [], "available": False,
            }],
        }
        self.assertTrue(parity_run.musical_builtin_sine_assets(row))

        row["assets"] = []
        self.assertTrue(parity_run.musical_builtin_sine_assets(row))
        for change in (
                {"assets": [{
                    "kind": "wavetable", "id": "other",
                    "inputs": [], "available": False,
                }]},
                {"assets": [{
                    "kind": "wavetable", "id": "sine",
                    "inputs": [{"role": "wavetable", "sha256": "A" * 64}],
                    "available": True,
                }]},
                {"assets": [{"kind": "wavetable", "id": "sine"}]},
                {"preset": {"wavetableId": "other"}}):
            changed = copy.deepcopy(row)
            changed.update(change)
            self.assertFalse(parity_run.musical_builtin_sine_assets(changed))

    def test_musical_campaign_requires_the_exact_four_listening_rows(self):
        runs = {
            "equator2": [
                {"audioSha256": "A" * 64, "latencyFrames": 0, "peak": 0.5},
                {"audioSha256": "B" * 64, "latencyFrames": 0, "peak": 0.4},
            ],
            "solstice": [
                {"audioSha256": "C" * 64, "latencyFrames": 0, "peak": 0.3},
                {"audioSha256": "D" * 64, "latencyFrames": 0, "peak": 0.3},
            ],
            "exactSolsticeRepeats": True,
        }
        campaign = {
            "caseCount": 4,
            "cases": [{
                "id": case_id, "source": "wavetable", "assets": [],
                "preset": {"wavetableId": "sine"},
                "listeningOnly": True, "status": "metric-pass",
                "runs": copy.deepcopy(runs),
            } for case_id in parity_run.MUSICAL_CASE_IDS],
            "anchors": [{
                "id": "anchor-wavetable-default", "position": position,
                "measured": True, "assets": [], "preset": {"wavetableId": "sine"},
                "runs": copy.deepcopy(runs),
            } for position in (0, 4)],
        }
        parity_run.validate_musical_campaign(campaign)

        changed = copy.deepcopy(campaign)
        changed["cases"][2]["id"] = "musical-chord"
        with self.assertRaisesRegex(ValueError, "case IDs"):
            parity_run.validate_musical_campaign(changed)
        missing = copy.deepcopy(campaign)
        missing["anchors"][0]["assets"] = [{"kind": "sample"}]
        with self.assertRaisesRegex(ValueError, "asset-free readiness"):
            parity_run.validate_musical_campaign(missing)
        invalid = copy.deepcopy(campaign)
        invalid["cases"][0]["runs"]["solstice"][1]["peak"] = float("nan")
        with self.assertRaisesRegex(ValueError, "finite audible"):
            parity_run.validate_musical_campaign(invalid)

    def test_source_matrix_rejects_partial_or_reordered_evidence(self):
        with self.assertRaisesRegex(ValueError, "150 frozen cases"):
            parity_run.validate_source_matrix({"cases": [{"id": "source-matrix/noise/baseline"}]})

    def test_source_control_needs_an_audible_change_in_the_same_direction(self):
        control = {"id": "source-matrix/noise/Noise Width/0", "status": "metric-pass",
                   "metrics": {"sideToMidDb": {"solstice": -18, "equator2": -18}}}
        target = {"id": "source-matrix/noise/Noise Width/1", "controlCaseId": control["id"],
                  "status": "audible-pass", "audibleChange": {"metric": "sideToMidDb"},
                  "metrics": {"sideToMidDb": {"solstice": -12, "equator2": -11}}}
        parity_run.validate_source_controls([control, target])
        target["metrics"]["sideToMidDb"]["solstice"] = -19
        with self.assertRaisesRegex(ValueError, "direction"):
            parity_run.validate_source_controls([control, target])
        target["status"] = "metric-pass"
        with self.assertRaisesRegex(ValueError, "no audible control"):
            parity_run.validate_source_controls([control, target])

    def test_source_silence_never_credits_either_control_direction(self):
        control = {"id": "source-matrix/noise/Noise Width/0", "status": "metric-pass",
                   "metrics": {"sideToMidDb": {"solstice": -18, "equator2": -18}}}
        target = {"id": "source-matrix/noise/Noise Width/1", "controlCaseId": control["id"],
                  "status": "silence-pass", "expectedSilence": True}
        parity_run.validate_source_controls([control, target])
        target["status"] = "audible-pass"
        with self.assertRaisesRegex(ValueError, "unexpected signal"):
            parity_run.validate_source_controls([control, target])
        target["status"] = "silence-pass"
        target["audibleChange"] = {"metric": "sideToMidDb"}
        with self.assertRaisesRegex(ValueError, "silence as audible"):
            parity_run.validate_source_controls([control, target])
        target.pop("audibleChange")
        target.pop("expectedSilence")
        target["status"] = "audible-pass"
        control["status"] = "silence-pass"
        target["audibleChange"] = {"metric": "audibleSignal"}
        with self.assertRaisesRegex(ValueError, "silent source control"):
            parity_run.validate_source_controls([control, target])
        target["status"] = "metric-pass"
        with self.assertRaisesRegex(ValueError, "silent source control"):
            parity_run.validate_source_controls([control, target])
        target["status"] = "audible-pass"
        target["audibleChange"]["metric"] = "sideToMidDb"
        with self.assertRaisesRegex(ValueError, "silent source control"):
            parity_run.validate_source_controls([control, target])
        target["audibleChange"] = {"reason": "The source matrix control is silent."}
        target["status"] = "metric-pass"
        parity_run.validate_source_controls([control, target])

    def test_source_matrix_keeps_ten_explicit_silence_checks_and_rejects_unexpected_silence(self):
        frozen = json.loads(parity_run.SOURCE_FIXTURE_PATH.read_text(encoding="utf-8"))
        slots = json.loads(parity_run.SOURCE_SLOTS_PATH.read_text(encoding="utf-8"))
        foundation = parity_run.foundation_reference()["cases"][0]
        metric_names = {row["stochastic"]: set(row["metrics"])
                        for row in parity_run.foundation_reference()["cases"][:6]}
        expected = {"source-matrix/" + row["case"] for row in frozen["cases"]
                    if row["status"] == "expected-silence"}
        expected.update(f"source-matrix/wavetable/no-send/slot-{slot}" for slot in range(1, 7))
        self.assertEqual(len(expected), 10)
        cases = []
        groups = {}
        hashes = {"source-matrix/" + row["case"]: row["presetSha256"] for row in frozen["cases"]}
        hashes.update(slots)
        for case_id, preset_hash in hashes.items():
            group = case_id.split("/")[1]
            stochastic = group in ("noise", "granular")
            repeats = 3 if stochastic else 2
            field = case_id.rsplit("/", 1)[0]
            is_field = "/baseline" not in case_id and "/no-send/" not in case_id
            silent = case_id in expected
            control = groups.get(field) if is_field else None
            case = {
                "id": case_id, "status": "silence-pass" if silent else "metric-pass",
                "expectedSilence": silent, "preset": {"sha256": preset_hash},
                "engines": {"equator2": {"vst3Sha256": frozen["equator2Vst3Sha256"]}},
                "midi": copy.deepcopy(foundation["midi"]),
                "audio": dict(foundation["audio"], repeatsPerEngine=repeats),
                "assets": [], "metrics": {}, "runs": {"exactSolsticeRepeats": True},
                "controlCaseId": control["id"] if control else "",
            }
            asset_rows = [row for row in frozen["cases"] if row["case"].startswith(group + "/")]
            asset_ids = next((row["assets"] for row in asset_rows
                              if "source-matrix/" + row["case"] == case_id),
                             asset_rows[0]["assets"])
            case["assets"] = [{"id": asset_id, "available": True,
                               "inputs": [{"sha256": value} for value in frozen["assets"][asset_id].values()]}
                              for asset_id in asset_ids]
            for engine in parity_report.ENGINES:
                case["runs"][engine] = [
                    {"ok": True, "audioSha256": "A" * 64 if engine == "solstice" else f"{run:064x}",
                     "peak": 0.0 if silent else 0.5}
                    for run in range(repeats)]
            if not silent:
                case["metrics"] = {name: {"matches": True} for name in metric_names[stochastic]}
                metric = "sideToMidDb" if stochastic else "outputRmsDb"
                if control and is_field:
                    case["status"] = "audible-pass"
                    case["audibleChange"] = {"metric": metric}
                    case["metrics"][metric] = {
                        "matches": True, "solstice": -12, "equator2": -11}
                elif is_field:
                    case["metrics"][metric] = {
                        "matches": True, "solstice": -18, "equator2": -18}
                    groups[field] = case
            cases.append(case)
        midi = [item for item in foundation["midi"] if item["frame"] < foundation["audio"]["preRollFrames"]]
        midi += [{"frame": item["frame"] + foundation["audio"]["preRollFrames"], "bytes": item["bytes"]}
                 for item in frozen["midi"]]
        for case in cases:
            case["midi"] = midi
        anchors = [{"id": "anchor-wavetable-default", "position": position, "runs": {
            engine: [{"ok": True, "audioSha256": "A" * 64} for _ in range(2)]
            for engine in parity_report.ENGINES}} for position in range(0, 151, 10)]
        campaign = {"cases": cases, "anchors": anchors, "caseCount": len(cases),
                    "statusCounts": parity_run.foundation_status_counts(cases),
                    "provenance": {"sourceDirty": False}}
        parity_run.validate_source_matrix(campaign)

        for mutation, message in (
            (lambda case: case.__setitem__("expectedSilence", False), "expected-silence role"),
            (lambda case: case.__setitem__("status", "metric-pass"), "unexpected signal"),
            (lambda case: case["runs"]["equator2"][0].__setitem__("peak", 0.5), "not silent"),
            (lambda case: case["runs"]["solstice"][0].__setitem__("peak", 0.5), "not silent"),
            (lambda case: case.__setitem__("audibleChange", {"metric": "audibleSignal"}), "silence as audible"),
        ):
            changed = copy.deepcopy(campaign)
            mutation(next(case for case in changed["cases"] if case["id"] in expected))
            changed["statusCounts"] = parity_run.foundation_status_counts(changed["cases"])
            with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                parity_run.validate_source_matrix(changed)
        unexpected = next(case for case in campaign["cases"] if case["id"] not in expected
                          and case["status"] == "metric-pass")
        changed = copy.deepcopy(campaign)
        case = next(case for case in changed["cases"] if case["id"] == unexpected["id"])
        case["runs"]["equator2"][0]["peak"] = 0.0
        with self.assertRaisesRegex(ValueError, "not audible"):
            parity_run.validate_source_matrix(changed)
        changed = copy.deepcopy(campaign)
        case = next(case for case in changed["cases"] if case["id"] == unexpected["id"])
        case["status"] = "silence-pass"
        changed["statusCounts"] = parity_run.foundation_status_counts(changed["cases"])
        with self.assertRaisesRegex(ValueError, "unexpected signal"):
            parity_run.validate_source_matrix(changed)

    def test_environment_replaces_an_old_filter(self):
        base = {"PATH": "bin", "SOLSTICE_DIFFERENTIAL_FILTER": "old"}
        every_case = parity_run.campaign_environment(base, Path("root"), "run", None)
        self.assertNotIn("SOLSTICE_DIFFERENTIAL_FILTER", every_case)
        self.assertEqual(every_case["SOLSTICE_DIFFERENTIAL_RUN_ID"], "run")
        self.assertEqual(every_case["PATH"], "bin")
        selected = parity_run.campaign_environment(base, Path("root"), "run", "chorus")
        self.assertEqual(selected["SOLSTICE_DIFFERENTIAL_FILTER"], "chorus")
        self.assertEqual(base["SOLSTICE_DIFFERENTIAL_FILTER"], "old")

    def test_source_blocks_are_repaired_in_fresh_processes(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            run_dir = Path(root_name) / "run"
            run_dir.mkdir()
            blocked_id = "source-matrix/sampler/baseline"
            original = {
                "cases": [
                    {"id": blocked_id, "status": "blocked"},
                    {"id": "source-matrix/noise/baseline", "status": "metric-pass"},
                ],
                "statusCounts": {
                    "silence-pass": 0, "metric-pass": 1, "audible-pass": 0,
                    "mismatch": 0, "blocked": 1,
                },
            }
            original_index = {
                "cases": [
                    {"caseId": blocked_id, "status": "blocked", "runs": []},
                    {"caseId": "source-matrix/noise/baseline",
                     "status": "metric-pass", "runs": []},
                ],
            }
            (run_dir / "campaign.json").write_text(
                json.dumps(original), encoding="utf-8")
            (run_dir / "index.json").write_text(
                json.dumps(original_index), encoding="utf-8")

            def run(_command, environment, run_dir):
                self.assertEqual(
                    environment["SOLSTICE_DIFFERENTIAL_EXACT_FILTER"], "1")
                shard = Path(environment["SOLSTICE_DIFFERENTIAL_EXPORT_ROOT"]) / environment[
                    "SOLSTICE_DIFFERENTIAL_RUN_ID"]
                self.assertEqual(run_dir, shard)
                shard.mkdir(parents=True)
                relative = [
                    Path("repaired") / "run-1-equator2-a.wav",
                    Path("repaired") / "run-1-solstice-b.wav",
                ]
                for path in relative:
                    destination = shard / path
                    destination.parent.mkdir(parents=True, exist_ok=True)
                    destination.write_bytes(b"audio")
                case = {"id": blocked_id, "status": "metric-pass"}
                entry = {
                    "caseId": blocked_id,
                    "status": "metric-pass",
                    "pairCount": 1,
                    "runs": [{
                        "run": 1,
                        "equator2A": relative[0].as_posix(),
                        "solsticeB": relative[1].as_posix(),
                    }],
                }
                (shard / "campaign.json").write_text(
                    json.dumps({"cases": [case]}), encoding="utf-8")
                (shard / "index.json").write_text(
                    json.dumps({"cases": [entry]}), encoding="utf-8")
                return 0

            with mock.patch.object(
                    parity_run, "run_bounded_reference_process",
                    side_effect=run) as process:
                self.assertEqual(
                    parity_run.repair_source_blocks(
                        run_dir, Path("runner.exe")), 1)
                process.assert_called_once()
            repaired = json.loads(
                (run_dir / "campaign.json").read_text(encoding="utf-8"))
            repaired_index = json.loads(
                (run_dir / "index.json").read_text(encoding="utf-8"))
            self.assertEqual(
                [case["id"] for case in repaired["cases"]],
                [case["id"] for case in original["cases"]])
            self.assertEqual(repaired["statusCounts"]["blocked"], 0)
            self.assertEqual(repaired_index["cases"][0]["pairCount"], 1)
            self.assertTrue(
                (run_dir / "repaired" / "run-1-equator2-a.wav").is_file())

    def test_source_repair_keeps_later_results_when_first_case_stays_blocked(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            ids = ["source-matrix/granular/Granular Position/1",
                   "source-matrix/granular/Granular Scan Rate/0"]

            def save(directory, names, status):
                for file, key in (("campaign.json", "id"), ("index.json", "caseId")):
                    rows = [{key: name, "status": status} for name in names]
                    (directory / file).write_text(json.dumps({"cases": rows}), encoding="utf-8")

            save(root, ids, "blocked")

            def run(_command, environment, shard):
                name = environment["SOLSTICE_DIFFERENTIAL_FILTER"]
                shard.mkdir(parents=True)
                save(shard, [name], "blocked" if name == ids[0] else "metric-pass")

            with mock.patch.object(parity_run, "run_bounded_reference_process", side_effect=run) as process:
                with self.assertRaisesRegex(ValueError, "Granular Position/1"):
                    parity_run.repair_source_blocks(root, Path("runner.exe"))
            self.assertEqual(process.call_count, 4)
            for file in ("campaign.json", "index.json"):
                rows = json.loads((root / file).read_text(encoding="utf-8"))["cases"]
                self.assertEqual([r["status"] for r in rows], ["blocked", "metric-pass"])

    def test_successful_repair_preserves_rejected_prefix_outside_scored_runs(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            name = "source-matrix/granular/Granular Scan Rate/0"

            def save(directory, status):
                for file, key in (("campaign.json", "id"), ("index.json", "caseId")):
                    row = {key: name, "status": status, "runs": []}
                    (directory / file).write_text(json.dumps({"cases": [row]}), encoding="utf-8")

            save(root, "blocked")
            prefix = root / "source-repairs" / "case-001-attempt-1" / "failed-prefixes" / "repeat-3.wav"

            def run(_command, _environment, shard):
                shard.mkdir(parents=True)
                if not prefix.exists():
                    prefix.parent.mkdir()
                    prefix.write_bytes(b"rejected")
                    save(shard, "blocked")
                else:
                    save(shard, "metric-pass")

            with mock.patch.object(parity_run, "run_bounded_reference_process", side_effect=run):
                self.assertEqual(parity_run.repair_source_blocks(root, Path("runner.exe")), 1)
            self.assertEqual(prefix.read_bytes(), b"rejected")
            self.assertEqual(json.loads((root / "index.json").read_text())["cases"][0]["runs"], [])

    def test_provenance_records_source_manifest_and_runner_hashes(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            executable = Path(root_name) / "runner.exe"
            executable.write_bytes(b"built-runner")
            with mock.patch.object(
                parity_run, "git",
                side_effect=lambda *arguments:
                    "0123456789abcdef" * 2 + "01234567"
                    if arguments[0] == "rev-parse" else "",
            ):
                provenance = parity_run.campaign_provenance(executable)
            self.assertEqual(
                provenance["sourceRevision"],
                "0123456789abcdef" * 2 + "01234567")
            self.assertFalse(provenance["sourceDirty"])
            self.assertEqual(
                provenance["manifestSha256"], parity_run.manifest_hash())
            self.assertEqual(
                provenance["runnerSha256"], parity_run.file_hash(executable))
            self.assertEqual(provenance["build"], "built-from-source")
            parity_report.validate_campaign_provenance(provenance)

    def test_full_campaign_requires_exact_ids_anchors_and_status_counts(self):
        campaign = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        parity_run.validate_campaign(campaign)

        changed_id = copy.deepcopy(campaign)
        changed_id["cases"][0]["id"] += "-old"
        with self.assertRaisesRegex(ValueError, "unknown case ID"):
            parity_run.validate_campaign(changed_id)

        changed_anchor = copy.deepcopy(campaign)
        changed_anchor["anchors"][2]["position"] = 21
        with self.assertRaisesRegex(ValueError, "exact positions"):
            parity_run.validate_campaign(changed_anchor)

        changed_counts = copy.deepcopy(campaign)
        changed_counts["statusCounts"]["audible-pass"] -= 1
        changed_counts["statusCounts"]["metric-pass"] += 1
        with self.assertRaisesRegex(ValueError, "statusCounts do not match"):
            parity_run.validate_campaign(changed_counts)

        swapped = copy.deepcopy(campaign)
        audible = next(
            case for case in swapped["cases"] if case["status"] == "audible-pass")
        metric = next(
            case for case in swapped["cases"] if case["status"] == "metric-pass")
        audible["status"], metric["status"] = metric["status"], audible["status"]
        with self.assertRaisesRegex(ValueError, "frozen Foundation reference"):
            parity_run.validate_campaign(swapped)

        changed_input = copy.deepcopy(campaign)
        changed_input["cases"][0]["preset"]["sha256"] = "F" * 64
        with self.assertRaisesRegex(ValueError, "frozen Foundation reference"):
            parity_run.validate_campaign(changed_input)

        dirty = copy.deepcopy(campaign)
        dirty["provenance"]["sourceDirty"] = True
        with self.assertRaisesRegex(ValueError, "clean source tree"):
            parity_run.validate_campaign(dirty)

        missing_live_repeats = copy.deepcopy(campaign)
        missing_live_repeats["provenance"]["sourceRevision"] = "D" * 40
        missing_master = next(
            case for case in missing_live_repeats["cases"]
            if case["id"] == "global-master-level")
        missing_master["readback"]["performance"].update({
            "masterParameterId": 1335647034,
            "masterParameterName": "Volume",
        })
        with self.assertRaisesRegex(ValueError, "repeat 1"):
            parity_run.validate_campaign(missing_live_repeats)

        missing_provenance = copy.deepcopy(campaign)
        del missing_provenance["provenance"]
        with self.assertRaisesRegex(ValueError, "provenance"):
            parity_run.validate_campaign(missing_provenance)

        changed_runner = copy.deepcopy(campaign)
        changed_runner["cases"][0]["engines"]["solstice"]["runnerSha256"] = "F" * 64
        with self.assertRaisesRegex(ValueError, "runner hash"):
            parity_run.validate_campaign(changed_runner)

        changed_reference = copy.deepcopy(campaign)
        changed_reference["anchors"][0]["engines"]["equator2"]["vst3Sha256"] = "E" * 64
        with self.assertRaisesRegex(ValueError, "within the campaign"):
            parity_run.validate_campaign(changed_reference)

    def test_routing_and_filter_campaigns_bind_frozen_inputs_and_pairs(self):
        source = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        groups = (
            (
                parity_run.EXPECTED_FILTER_CASE_IDS,
                parity_run.EXPECTED_FILTER_ANCHORS,
                parity_run.EXPECTED_FILTER_STATUS_COUNTS,
                parity_run.EXPECTED_FILTER_PAIR_COUNT,
            ),
            (
                parity_run.EXPECTED_ROUTING_CASE_IDS,
                parity_run.EXPECTED_ROUTING_ANCHORS,
                parity_run.EXPECTED_ROUTING_STATUS_COUNTS,
                parity_run.EXPECTED_ROUTING_PAIR_COUNT,
            ),
        )
        for ids, anchor_schedule, status_counts, pair_count in groups:
            campaign = copy.deepcopy(source)
            campaign["cases"] = [
                copy.deepcopy(case)
                for case_id in ids
                for case in source["cases"]
                if case["id"] == case_id
            ]
            for case in campaign["cases"]:
                if ids == parity_run.EXPECTED_FILTER_CASE_IDS:
                    case["status"] = "metric-pass"
                case["routingFilterClose"] = {
                    "pass": True,
                    "strictStatus": (
                        "silence-pass"
                        if case["status"] == "silence-pass"
                        else "metric-pass"
                    ),
                    "metrics": [],
                }
            campaign["anchors"] = []
            for number, (_, position) in enumerate(anchor_schedule):
                anchor = copy.deepcopy(source["anchors"][number])
                anchor["position"] = position
                campaign["anchors"].append(anchor)
            campaign["caseCount"] = len(ids)
            campaign["statusCounts"] = dict(status_counts)
            parity_run.validate_campaign(campaign, filtered=True)

            changed_input = copy.deepcopy(campaign)
            changed_input["cases"][0]["preset"]["sha256"] = "F" * 64
            with self.assertRaisesRegex(ValueError, "frozen Foundation reference"):
                parity_run.validate_campaign(changed_input, filtered=True)

            dirty = copy.deepcopy(campaign)
            dirty["provenance"]["sourceDirty"] = True
            with self.assertRaisesRegex(ValueError, "clean source tree"):
                parity_run.validate_campaign(dirty, filtered=True)

            close_failed = copy.deepcopy(campaign)
            close_failed["cases"][0]["routingFilterClose"]["pass"] = False
            with self.assertRaisesRegex(ValueError, "accepted close proof"):
                parity_run.validate_campaign(close_failed, filtered=True)

            entries = []
            for case in campaign["cases"]:
                runs = []
                for number, (equator2, solstice) in enumerate(
                        zip(case["runs"]["equator2"], case["runs"]["solstice"]), 1):
                    runs.append({
                        "run": number,
                        "equator2TrimmedSha256": equator2["audioSha256"],
                        "solsticeTrimmedSha256": solstice["audioSha256"],
                    })
                entries.append({
                    "caseId": case["id"],
                    "kind": "case",
                    "pairCount": len(runs),
                    "runs": runs,
                })
            for number, anchor in enumerate(campaign["anchors"], 1):
                runs = [{
                    "run": run,
                    "equator2A": f"anchor-{number}-{run}-a.wav",
                    "solsticeB": f"anchor-{number}-{run}-b.wav",
                } for run in range(1, len(anchor["runs"]["equator2"]) + 1)]
                entries.append({
                    "caseId": f"anchor-wavetable-default-{number}",
                    "kind": "anchor",
                    "position": anchor["position"],
                    "pairCount": len(runs),
                    "runs": runs,
                })
            index = {"campaign": "campaign.json", "cases": entries}
            parity_run.validate_index(index, campaign, filtered=True)
            self.assertEqual(index["completedPairs"], pair_count)
            self.assertEqual(index["wavFileCount"], pair_count * 2)

            incomplete = copy.deepcopy(index)
            incomplete["cases"][0]["runs"].pop()
            with self.assertRaisesRegex(ValueError, "pairCount"):
                parity_run.validate_index(incomplete, campaign, filtered=True)

    def test_attack_slope_campaign_keeps_its_amp_envelope_control(self):
        source = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        output = next(
            case for case in source["cases"]
            if case["id"] == "modulation-amp-envelope-output")
        campaign = copy.deepcopy(source)
        campaign["cases"] = [copy.deepcopy(output), copy.deepcopy(output)]
        campaign["cases"][1]["id"] = "modulation-amp-envelope-attack-slope"
        campaign["cases"][1]["controlCaseId"] = "modulation-amp-envelope-output"
        campaign["caseCount"] = 2
        campaign["statusCounts"] = {}
        parity_run.validate_campaign(campaign, filtered=True)

        reversed_rows = copy.deepcopy(campaign)
        reversed_rows["cases"].reverse()
        with self.assertRaisesRegex(ValueError, "control first"):
            parity_run.validate_campaign(reversed_rows, filtered=True)

    def test_chorus_width_route_requires_its_frozen_pair(self):
        self.check_frozen_pair(
            parity_run.EXPECTED_MODULATION_398_WIDTH_CASE_IDS,
            "C6EB9B3BE90F91C1AE6B245FD44C75695FC19282424EBADC502CE2562A9A6ADE")

    def test_macro_fm_route_requires_its_frozen_pair(self):
        self.check_frozen_pair(
            parity_run.EXPECTED_MODULATION_398_FM_CASE_IDS,
            "03B261DE60FB94CAC05FD38C92DBEEB550DD6DDA023DB39CCB823D0C3E6ACD19")

    def check_frozen_pair(self, pair, preset_hash):
        source = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        campaign = copy.deepcopy(source)
        case = copy.deepcopy(source["cases"][0])
        campaign["cases"] = [copy.deepcopy(case), copy.deepcopy(case)]
        for item, case_id in zip(campaign["cases"], pair):
            item["id"] = case_id
            item["preset"]["sha256"] = preset_hash
        campaign["cases"][0]["controlCaseId"] = ""
        campaign["cases"][1]["controlCaseId"] = campaign["cases"][0]["id"]
        campaign["caseCount"] = 2
        parity_run.validate_campaign(campaign, filtered=True)

        missing = copy.deepcopy(campaign)
        missing["cases"].pop()
        with self.assertRaisesRegex(ValueError, "control and active"):
            parity_run.validate_campaign(missing, filtered=True)
        changed = copy.deepcopy(campaign)
        changed["cases"][0]["preset"]["sha256"] = "F" * 64
        with self.assertRaisesRegex(ValueError, "preset hash changed"):
            parity_run.validate_campaign(changed, filtered=True)

    def test_master_campaign_requires_each_live_volume_repeat(self):
        source = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        master = copy.deepcopy(next(
            case for case in source["cases"]
            if case["id"] == "global-master-level"))
        campaign = copy.deepcopy(source)
        campaign["cases"] = [master]
        campaign["anchors"] = source["anchors"][:2]
        campaign["caseCount"] = 1
        campaign["statusCounts"] = {}
        with self.assertRaisesRegex(ValueError, "repeat 1"):
            parity_run.validate_campaign(campaign, filtered=True)

        expected = {
            "macro1": 0.0, "macro2": 0.0, "macro3": 0.0,
            "macro4": 0.0, "macro5": 0.0, "master": 0.5,
            "masterAvailable": True,
            "masterParameterId": 1335647034,
            "masterParameterName": "Volume",
        }
        for run in master["runs"]["equator2"]:
            run["performance"] = copy.deepcopy(expected)
        parity_run.validate_campaign(campaign, filtered=True)

    def test_full_campaign_requires_all_expected_wav_pairs(self):
        campaign = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        entries = []
        for case in campaign["cases"]:
            entries.append({
                "caseId": case["id"],
                "pairCount": len(case["runs"]["equator2"]),
                "runs": [{"run": number}
                         for number in range(1, len(case["runs"]["equator2"]) + 1)],
            })
        for number, anchor in enumerate(campaign["anchors"], 1):
            entries.append({
                "caseId": f"anchor-wavetable-default-{number}",
                "pairCount": len(anchor["runs"]["equator2"]),
                "runs": [{"run": run_number}
                         for run_number in range(
                             1, len(anchor["runs"]["equator2"]) + 1)],
            })
        index = {"campaign": "campaign.json", "cases": entries}
        parity_run.validate_index(index, campaign)
        self.assertEqual(index["completedPairs"], parity_run.EXPECTED_PAIR_COUNT)
        self.assertEqual(index["expectedPairs"], parity_run.EXPECTED_PAIR_COUNT)
        self.assertEqual(index["minimumPairs"], parity_run.EXPECTED_PAIR_COUNT)

        index["cases"][0]["runs"].pop()
        index["cases"][0]["pairCount"] -= 1
        with self.assertRaisesRegex(ValueError, "expected 2"):
            parity_run.validate_index(index, campaign)

        index["cases"][0]["runs"].append({"run": 2})
        index["cases"][0]["pairCount"] = 2
        index["cases"][0]["runs"][0]["run"] = 2
        with self.assertRaisesRegex(ValueError, "exactly 1..N"):
            parity_run.validate_index(index, campaign)

        index["cases"][0]["runs"][0]["run"] = 1
        index["cases"][0]["pairCount"] = 2
        index["cases"][0]["pairCount"] = 1
        with self.assertRaisesRegex(ValueError, "pairCount"):
            parity_run.validate_index(index, campaign)

        shortened = copy.deepcopy(campaign)
        shortened["cases"][0]["runs"]["equator2"].pop()
        shortened["cases"][0]["runs"]["solstice"].pop()
        index["cases"][0]["pairCount"] = 1
        index["cases"][0]["runs"].pop()
        with self.assertRaisesRegex(ValueError, "135 WAV pairs"):
            parity_run.validate_index(index, shortened)

    def test_chorus_campaign_requires_all_13_full_case_audio_rows(self):
        source = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        pink = next(
            case for case in source["cases"]
            if case["id"] == "pink-noise-dry-strike"
        )
        campaign = copy.deepcopy(source)
        campaign["cases"] = []
        for case_id in parity_run.EXPECTED_CHORUS_CASE_IDS:
            case = copy.deepcopy(pink)
            case["id"] = case_id
            campaign["cases"].append(case)
        campaign["anchors"] = copy.deepcopy(source["anchors"][:3])
        campaign["caseCount"] = 13
        campaign["statusCounts"] = {}
        parity_run.validate_campaign(campaign, filtered=True)
        missing = copy.deepcopy(campaign)
        missing["cases"].pop()
        with self.assertRaisesRegex(ValueError, "exact 13"):
            parity_run.validate_campaign(missing, filtered=True)

        entries = []
        for case in campaign["cases"]:
            entries.append({
                "caseId": case["id"],
                "pairCount": len(case["runs"]["equator2"]),
                "runs": [
                    {"run": number}
                    for number in range(1, len(case["runs"]["equator2"]) + 1)
                ],
            })
        for number, anchor in enumerate(campaign["anchors"], 1):
            entries.append({
                "caseId": f"anchor-wavetable-default-{number}",
                "pairCount": len(anchor["runs"]["equator2"]),
                "runs": [
                    {"run": run}
                    for run in range(1, len(anchor["runs"]["equator2"]) + 1)
                ],
            })
        index = {"campaign": "campaign.json", "cases": entries}
        parity_run.validate_index(index, campaign, filtered=True)
        self.assertEqual(len(campaign["cases"]), 13)
        self.assertEqual(
            sum(entry["pairCount"] for entry in entries[:13]), 39)
        self.assertEqual(index["completedPairs"], 45)
        self.assertEqual(index["expectedPairs"], 45)

    def test_utility_gain_requires_all_18_frozen_controlled_rows(self):
        source = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        pink = next(
            case for case in source["cases"]
            if case["id"] == "pink-noise-dry-strike"
        )
        hashes = parity_run.utility_fixture_hashes()
        campaign = copy.deepcopy(source)
        campaign["provenance"]["sourceDirty"] = False
        campaign["cases"] = []
        comparison = {
            "exact": True,
            "strict": True,
            "close": True,
            "silence": False,
            "oneSidedSilence": False,
            "residualRms": 0.0,
            "referenceRms": 0.1,
            "closeLimit": 0.00316,
            "peakDifferenceDb": 0.0,
            "sideDifferenceDb": 0.0,
            "metrics": {"peakDb": {"matches": True}},
        }
        for case_id in parity_run.EXPECTED_UTILITY_GAIN_CASE_IDS:
            case = copy.deepcopy(pink)
            case["id"] = case_id
            case["controlCaseId"] = parity_run.EXPECTED_UTILITY_CONTROLS.get(
                case_id, "")
            silence = case_id == parity_run.EXPECTED_UTILITY_GAIN_CASE_IDS[1]
            case["status"] = (
                "silence-pass" if silence else
                "audible-pass" if case["controlCaseId"] else "metric-pass")
            case["audio"]["repeatsPerEngine"] = 3
            case["runs"]["pairedInput"] = copy.deepcopy(case["runs"]["equator2"])
            case["runs"]["isolated"] = copy.deepcopy(case["runs"]["solstice"])
            for key in ("exactReferenceRepeats", "exactPairedInputRepeats",
                        "exactIsolatedRepeats", "exactSolsticeRepeats"):
                case[key] = True
            case["sourceSampleIdentity"] = True
            case["preset"]["sha256"] = hashes[case_id]
            case["utilityParityPass"] = True
            case["utilitySilencePass"] = silence
            case["utilityControlPass"] = True
            case["utilityControlSignedResidual"] = 0.0
            case["isolatedUtility"] = copy.deepcopy(comparison)
            case["endToEndUtility"] = copy.deepcopy(comparison)
            case["isolatedUtility"]["silence"] = silence
            case["endToEndUtility"]["silence"] = silence
            if silence:
                case["isolatedUtility"]["referenceRms"] = 0.0
                case["isolatedUtility"]["closeLimit"] = 1 / 32768
                case["endToEndUtility"]["referenceRms"] = 0.0
                case["endToEndUtility"]["closeLimit"] = 1 / 32768
            campaign["cases"].append(case)
        campaign["cases"][0]["endToEndUtility"].update({
            "exact": False, "strict": False, "close": False,
            "residualRms": 0.004,
        })
        campaign["anchors"] = copy.deepcopy(source["anchors"][:3])
        for anchor, position in zip(campaign["anchors"], (0, 10, 18)):
            anchor["position"] = position
        campaign["caseCount"] = 18
        campaign["statusCounts"] = {
            "silence-pass": 1, "metric-pass": 7, "audible-pass": 10,
            "mismatch": 0, "blocked": 0}
        campaign["utilityGainProof"] = {
            "caseCount": 18,
            "passCount": 18,
            "silencePassCount": 1,
            "controlCount": 11,
            "controlPassCount": 11,
            "exactComparisonCount": 18,
            "strictComparisonCount": 18,
            "closeComparisonCount": 18,
        }
        parity_run.validate_campaign(campaign, filtered=True)

        missing = copy.deepcopy(campaign)
        missing["cases"].pop()
        with self.assertRaisesRegex(ValueError, "exact frozen case group"):
            parity_run.validate_campaign(missing, filtered=True)
        wrong_control = copy.deepcopy(campaign)
        wrong_control["cases"][4]["controlCaseId"] = ""
        with self.assertRaisesRegex(ValueError, "one-field control"):
            parity_run.validate_campaign(wrong_control, filtered=True)
        missing_input = copy.deepcopy(campaign)
        missing_input["cases"][0]["runs"].pop("pairedInput")
        with self.assertRaisesRegex(ValueError, "complete pairedInput"):
            parity_run.validate_campaign(missing_input, filtered=True)

        gain_group = copy.deepcopy(campaign)
        gain_group["cases"] = gain_group["cases"][:4]
        gain_group["anchors"] = gain_group["anchors"][:2]
        gain_group["anchors"][1]["position"] = 4
        gain_group["caseCount"] = 4
        gain_group["statusCounts"] = {
            "silence-pass": 1, "metric-pass": 2, "audible-pass": 1,
            "mismatch": 0, "blocked": 0}
        gain_group["utilityGainProof"] = {
            "caseCount": 4,
            "passCount": 4,
            "silencePassCount": 1,
            "controlCount": 2,
            "controlPassCount": 2,
            "exactComparisonCount": 4,
            "strictComparisonCount": 4,
            "closeComparisonCount": 4,
        }
        parity_run.validate_campaign(gain_group, filtered=True)

    def test_phaser_campaign_requires_close_evidence_and_nine_controls(self):
        source = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        pink = next(
            case for case in source["cases"]
            if case["id"] == "pink-noise-dry-strike")
        campaign = copy.deepcopy(source)
        campaign["provenance"]["sourceRevision"] = parity_run.git(
            "rev-parse", "HEAD")
        campaign["cases"] = []
        identities = parity_run.phaser_fixture_identities()
        for case_id in parity_run.EXPECTED_PHASER_CASE_IDS:
            case = copy.deepcopy(pink)
            case["id"] = case_id
            case["status"] = (
                "audible-pass"
                if case_id in parity_run.PHASER_CONTROLS
                else "metric-pass")
            case["preset"]["uuid"], case["preset"]["sha256"] = identities[case_id]
            case["audio"]["repeatsPerEngine"] = 3
            case["runs"]["equator2"] = [
                {"audioSha256": f"{run:064x}", "ok": True}
                for run in range(3)]
            case["runs"]["solstice"] = [
                {"audioSha256": "C" * 64, "ok": True}
                for _ in range(3)]
            case["runs"]["exactSolsticeRepeats"] = True
            case["controlCaseId"] = parity_run.PHASER_CONTROLS.get(case_id, "")
            if case_id.endswith("Phaser Dry / Wet/0"):
                case["exactEmptyRack"] = True
            if case_id in parity_run.PHASER_CONTROLS:
                case["audibleChange"] = {
                    "controlCaseId": parity_run.PHASER_CONTROLS[case_id],
                    "metric": "outputRmsDb",
                    "caseValue": 0.1,
                    "controlValue": 0.08,
                    "difference": 0.02,
                    "tolerance": 0.001,
                    "direction": "higher",
                    "referenceResidualRms": 0.01,
                    "solsticeResidualRms": 0.01,
                }
            campaign["cases"].append(case)
        campaign["caseCount"] = 27
        campaign["statusCounts"] = {
            "silence-pass": 0,
            "metric-pass": 18,
            "audible-pass": 9,
            "mismatch": 0,
            "blocked": 0,
        }
        campaign["anchors"] = copy.deepcopy(source["anchors"][:4])
        for anchor, position in zip(campaign["anchors"], (0, 10, 20, 27)):
            anchor["position"] = position
        parity_run.validate_campaign(campaign, filtered=True)

        short = copy.deepcopy(campaign)
        short["cases"][0]["audio"]["repeatsPerEngine"] = 2
        with self.assertRaisesRegex(ValueError, "three repeats"):
            parity_run.validate_campaign(short, filtered=True)

        wrong_control = copy.deepcopy(campaign)
        target = next(
            case for case in wrong_control["cases"]
            if case["id"] in parity_run.PHASER_CONTROLS)
        target["audibleChange"]["direction"] = "same"
        with self.assertRaisesRegex(ValueError, "same-direction audible"):
            parity_run.validate_campaign(wrong_control, filtered=True)

        entries = [{
            "caseId": case["id"],
            "kind": "case",
            "pairCount": 3,
            "runs": [{"run": number} for number in range(1, 4)],
        } for case in campaign["cases"]]
        for number, anchor in enumerate(campaign["anchors"], 1):
            entries.append({
                "caseId": f"anchor-wavetable-default-{number}",
                "kind": "anchor",
                "position": anchor["position"],
                "pairCount": len(anchor["runs"]["equator2"]),
                "runs": [
                    {"run": run}
                    for run in range(1, len(anchor["runs"]["equator2"]) + 1)
                ],
            })
        index = {"campaign": "campaign.json", "cases": entries}
        parity_run.validate_index(index, campaign, filtered=True)
        self.assertEqual(index["completedPairs"], 89)
        self.assertEqual(index["wavFileCount"], 178)

    def test_isolated_phaser_accepts_close_only_three_repeat_evidence(self):
        identities = parity_run.phaser_fixture_identities()
        rows = []
        bindings = []
        for case_id in parity_run.EXPECTED_PHASER_CASE_IDS:
            row = {
                "case": case_id,
                "presetUuid": identities[case_id][0],
                "presetSha256": identities[case_id][1],
                "status": "metric-pass",
                "closePass": True,
                "residualMatches": True,
                "residualRms": 1.0e-5,
                "residualTolerance": 2.0e-5,
                "exactSolsticeRepeats": True,
                "repeatsPerEngine": 3,
                "dryInputAudioSha256": ["D" * 64] * 3,
                "audioFiles": {"runs": [{
                    "solsticeTrimmedSha256": "A" * 64,
                    "equator2TrimmedSha256": f"{run:064x}",
                } for run in range(3)]},
                "metrics": [
                    {"name": "peakDb", "difference": 0.1},
                    {"name": "sideRmsDb", "difference": 0.1},
                ],
            }
            if case_id.endswith("Phaser Dry / Wet/0"):
                row["exactZeroMix"] = True
            else:
                row["pairedDryAudio"] = {"equator2": [1, 2, 3]}
            rows.append(row)
            bindings.append({
                "case": case_id,
                "presetUuid": identities[case_id][0],
                "presetSha256": identities[case_id][1],
            })
        index = {
            "campaign": "phaser-isolated",
            "selectedCases": 27,
            "renderedCases": 27,
            "reportRows": 27,
            "closePassCount": 27,
            "sourceDirty": False,
            "pairedCaseWavCount": 240,
            "inputs": {
                "repeatsPerEngine": 3,
                "dryInputAudio": {"equator2": [1, 2, 3]},
                "dryInputAudioSha256": ["D" * 64] * 3,
            },
            "cases": bindings,
        }
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root:
            folder = Path(root)
            (folder / "index.json").write_text(json.dumps(index), encoding="utf-8")
            (folder / "evidence.jsonl").write_text(
                "\n".join(json.dumps(row) for row in rows) + "\n",
                encoding="utf-8")
            result = parity_run.validate_phaser_isolated(folder)
            self.assertEqual(result["closePassCount"], 27)

            rows[1]["audioFiles"]["runs"].pop()
            (folder / "evidence.jsonl").write_text(
                "\n".join(json.dumps(row) for row in rows) + "\n",
                encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "three isolated A/B pairs"):
                parity_run.validate_phaser_isolated(folder)

    def test_room_reverb_requires_strict_13_case_transfer_proof(self):
        source = json.loads(CAMPAIGN_42.read_text(encoding="utf-8"))
        pink = next(
            case for case in source["cases"]
            if case["id"] == "pink-noise-dry-strike"
        )
        campaign = copy.deepcopy(source)
        campaign["provenance"]["sourceRevision"] = parity_run.git(
            "rev-parse", "HEAD")
        campaign["cases"] = []
        for case_id in parity_run.EXPECTED_ROOM_REVERB_CASE_IDS:
            case = copy.deepcopy(pink)
            case["id"] = case_id
            campaign["cases"].append(case)
        campaign["anchors"] = copy.deepcopy(source["anchors"][:3])
        for anchor, position in zip(campaign["anchors"], (0, 10, 13)):
            anchor["position"] = position
        campaign["caseCount"] = 13
        campaign["statusCounts"] = {
            "silence-pass": 0,
            "metric-pass": 13,
            "audible-pass": 0,
            "mismatch": 0,
            "blocked": 0,
        }
        residual = 1 / 32769
        source_hash = "A" * 64
        primary_hashes, paired_hashes = parity_run.room_fixture_hashes()
        for case in campaign["cases"]:
            case["status"] = "metric-pass"
            self_control = case["id"] == parity_run.ROOM_REVERB_SELF_CONTROL_ID
            case["selfControl"] = self_control
            case["strictPass"] = True
            case["sourceSampleIdentity"] = not self_control
            case["exactSolsticeRepeats"] = True
            case["exactReferenceRepeats"] = True
            case["exactPairedInputRepeats"] = True
            case["exactIsolatedRepeats"] = True
            case["metricsComplete"] = True
            case["tailMetricsComplete"] = True
            case["metricsPass"] = True
            case["isolatedResidualRms"] = 0.0 if self_control else residual
            case["isolatedResidualBound"] = 1 / 32768
            case["residualPass"] = True
            case["preset"]["sha256"] = primary_hashes[case["id"]]
            case["preset"]["pairedDrySha256"] = paired_hashes[case["id"]]
            case["isolatedMetrics"] = [
                {
                    "name": name,
                    "kind": "paired",
                    "equator2": 0.0,
                    "solstice": 0.0,
                    "equator2RepeatNoise": 0.0,
                    "solsticeRepeatNoise": 0.0,
                    "equator2LoadHistory": 0.0,
                    "solsticeLoadHistory": 0.0,
                    "minimumTolerance": 1.0,
                    "equator2Samples": (
                        1 if name.startswith("tail") else
                        6 if name == "sideToMidDb" or
                        name.startswith("windowBand") else 3),
                    "solsticeSamples": (
                        1 if name.startswith("tail") else
                        6 if name == "sideToMidDb" or
                        name.startswith("windowBand") else 3),
                    "difference": 0.0,
                    "tolerance": 1.0,
                    "matches": True,
                }
                for name in parity_run.ROOM_REVERB_METRIC_NAMES
            ]
            case["metrics"] = {
                metric["name"]: {
                    key: value for key, value in metric.items()
                    if key != "name"
                }
                for metric in case["isolatedMetrics"]
                if metric["name"] in
                parity_run.ROOM_REVERB_DIRECT_METRIC_NAMES
            }
            for engine in ("equator2", "pairedDry", "solstice"):
                case["runs"][engine] = [
                    {"audioSha256": (
                        source_hash
                        if engine == "pairedDry"
                        or self_control and engine == "equator2"
                                     else ("B" if engine == "equator2"
                                           else "C") * 64),
                     "ok": True}
                    for _ in range(3)
                ]
        campaign["roomReverbProof"] = {
            "sourceIdentityAnchorCase": parity_run.EXPECTED_ROOM_REVERB_CASE_IDS[0],
            "caseCount": 13,
            "parityCaseCount": 12,
            "parityPassCount": 12,
            "sourceIdentityPassCount": 12,
            "selfControlCount": 1,
            "selfControlPassCount": 1,
            "exactSolsticeRepeatCount": 13,
            "meanIsolatedResidualRms": residual,
            "maxIsolatedResidualRms": residual,
            "residualBound": 1 / 32768,
        }
        parity_run.validate_campaign(campaign, filtered=True)

        varying_anchor = copy.deepcopy(campaign)
        varying_anchor["anchors"][0]["runs"]["equator2"][1][
            "audioSha256"] = "F" * 64
        parity_run.validate_campaign(varying_anchor, filtered=True)

        failed_row = copy.deepcopy(campaign)
        failed_row["cases"][1]["strictPass"] = False
        with self.assertRaisesRegex(ValueError, "strict pass"):
            parity_run.validate_campaign(failed_row, filtered=True)

        dangling_revision = copy.deepcopy(campaign)
        dangling_revision["provenance"]["sourceRevision"] = (
            "f2baae6544c005c7adbe542ebc58bf8bb290be78")
        with self.assertRaisesRegex(ValueError, "ancestor of branch HEAD"):
            parity_run.validate_campaign(dangling_revision, filtered=True)

        dirty_source = copy.deepcopy(campaign)
        dirty_source["provenance"]["sourceDirty"] = True
        with self.assertRaisesRegex(ValueError, "clean source tree"):
            parity_run.validate_campaign(dirty_source, filtered=True)

        invalid_repeat_hash = copy.deepcopy(campaign)
        invalid_repeat_hash["cases"][0]["runs"]["equator2"][0][
            "audioSha256"] = "same"
        with self.assertRaisesRegex(ValueError, "invalid equator2 SHA-256"):
            parity_run.validate_campaign(invalid_repeat_hash, filtered=True)

        invalid_paired_hash = copy.deepcopy(campaign)
        invalid_paired_hash["cases"][0]["preset"]["pairedDrySha256"] = (
            "not-a-hash")
        with self.assertRaisesRegex(ValueError, "paired input preset identity"):
            parity_run.validate_campaign(invalid_paired_hash, filtered=True)

        invalid_preset_hash = copy.deepcopy(campaign)
        invalid_preset_hash["cases"][0]["preset"]["sha256"] = "not-a-hash"
        with self.assertRaisesRegex(ValueError, "preset SHA-256 identity"):
            parity_run.validate_campaign(invalid_preset_hash, filtered=True)

        unrelated_preset_hash = copy.deepcopy(campaign)
        unrelated_preset_hash["cases"][0]["preset"]["sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "frozen preset SHA-256"):
            parity_run.validate_campaign(unrelated_preset_hash, filtered=True)

        unrelated_paired_hash = copy.deepcopy(campaign)
        unrelated_paired_hash["cases"][0]["preset"]["pairedDrySha256"] = (
            "0" * 64)
        with self.assertRaisesRegex(ValueError, "frozen paired input SHA-256"):
            parity_run.validate_campaign(unrelated_paired_hash, filtered=True)

        count_mismatch = copy.deepcopy(campaign)
        count_mismatch["roomReverbProof"]["parityPassCount"] -= 1
        with self.assertRaisesRegex(ValueError, "aggregate"):
            parity_run.validate_campaign(count_mismatch, filtered=True)

        failed_metric = copy.deepcopy(campaign)
        next(
            metric for metric in
            failed_metric["cases"][0]["isolatedMetrics"]
            if metric["name"] == "band00Db")["matches"] = False
        with self.assertRaisesRegex(ValueError, "isolated metric result"):
            parity_run.validate_campaign(failed_metric, filtered=True)

        unknown_status = copy.deepcopy(campaign)
        unknown_status["cases"][0]["status"] = "not-a-status"
        with self.assertRaisesRegex(ValueError, "unknown row status"):
            parity_run.validate_campaign(unknown_status, filtered=True)

        wrong_pass_status = copy.deepcopy(campaign)
        wrong_pass_status["cases"][0]["status"] = "audible-pass"
        wrong_pass_status["statusCounts"]["metric-pass"] -= 1
        wrong_pass_status["statusCounts"]["audible-pass"] += 1
        with self.assertRaisesRegex(ValueError, "exactly 13 metric-pass"):
            parity_run.validate_campaign(wrong_pass_status, filtered=True)

        contradictory_direct = copy.deepcopy(campaign)
        onset = contradictory_direct["cases"][0]["metrics"]["onsetFrame"]
        onset["equator2"] = 1.0
        onset["solstice"] = 1.0
        onset["difference"] = 0.0
        onset["matches"] = True
        with self.assertRaisesRegex(ValueError, "measurements disagree"):
            parity_run.validate_campaign(contradictory_direct, filtered=True)

        incomplete = copy.deepcopy(campaign)
        incomplete["cases"].pop()
        with self.assertRaisesRegex(ValueError, "exact 13"):
            parity_run.validate_campaign(incomplete, filtered=True)

        residual = copy.deepcopy(campaign)
        residual["roomReverbProof"]["maxIsolatedResidualRms"] = 1 / 32768
        with self.assertRaisesRegex(ValueError, "aggregate"):
            parity_run.validate_campaign(residual, filtered=True)

        equal_bound = copy.deepcopy(campaign)
        for case in equal_bound["cases"]:
            if not case["selfControl"]:
                case["isolatedResidualRms"] = 1 / 32768
        equal_bound["roomReverbProof"]["meanIsolatedResidualRms"] = (
            1 / 32768)
        equal_bound["roomReverbProof"]["maxIsolatedResidualRms"] = (
            1 / 32768)
        with self.assertRaisesRegex(ValueError, "isolated residual bound"):
            parity_run.validate_campaign(equal_bound, filtered=True)

        self_control_bound = copy.deepcopy(campaign)
        next(
            case for case in self_control_bound["cases"]
            if case["selfControl"])["isolatedResidualRms"] = 1 / 32768
        with self.assertRaisesRegex(ValueError, "exceeds its isolated residual"):
            parity_run.validate_campaign(self_control_bound, filtered=True)

        negative_residual = copy.deepcopy(campaign)
        negative_residual["cases"][0]["isolatedResidualRms"] = -1.0e-6
        with self.assertRaisesRegex(ValueError, "exceeds its isolated residual"):
            parity_run.validate_campaign(negative_residual, filtered=True)

        entries = []
        for case in campaign["cases"]:
            runs = [
                {
                    "run": number,
                    "equator2A": (
                        f"{case['id']}-run-{number}-equator2.wav"),
                    "solsticeB": (
                        f"{case['id']}-run-{number}-solstice.wav"),
                    "equator2TrimmedSha256":
                        case["runs"]["equator2"][number - 1]["audioSha256"],
                    "solsticeTrimmedSha256":
                        case["runs"]["solstice"][number - 1]["audioSha256"],
                }
                for number in range(1, len(case["runs"]["equator2"]) + 1)
            ]
            entries.append({
                "caseId": case["id"],
                "kind": "case",
                "pairCount": len(runs),
                "runs": runs,
                "metrics": copy.deepcopy(case["metrics"]),
            })
        for number, anchor in enumerate(campaign["anchors"], 1):
            runs = [
                {
                    "run": run,
                    "equator2A": f"anchor-{number}-run-{run}-equator2.wav",
                    "solsticeB": f"anchor-{number}-run-{run}-solstice.wav",
                }
                for run in range(1, len(anchor["runs"]["equator2"]) + 1)
            ]
            entries.append({
                "caseId": f"anchor-wavetable-default-{number}",
                "kind": "anchor",
                "position": anchor["position"],
                "pairCount": len(runs),
                "runs": runs,
            })
        index = {"campaign": "campaign.json", "cases": entries}
        parity_run.validate_index(index, campaign, filtered=True)
        self.assertEqual(index["completedPairs"], 45)
        self.assertEqual(index["expectedPairs"], 45)
        self.assertEqual(index["wavFileCount"], 90)

        duplicate_wav = copy.deepcopy(index)
        duplicate_wav["cases"][1]["runs"][0]["solsticeB"] = (
            duplicate_wav["cases"][0]["runs"][0]["equator2A"])
        with self.assertRaisesRegex(ValueError, "path is reused"):
            parity_run.validate_index(duplicate_wav, campaign, filtered=True)

        changed_index_metric = copy.deepcopy(index)
        changed_index_metric["cases"][0]["metrics"]["onsetFrame"][
            "matches"] = False
        with self.assertRaisesRegex(ValueError, "index metrics differ"):
            parity_run.validate_index(
                changed_index_metric, campaign, filtered=True)

        changed_audio_hash = copy.deepcopy(index)
        changed_audio_hash["cases"][0]["runs"][0][
            "equator2TrimmedSha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "WAV hashes differ"):
            parity_run.validate_index(
                changed_audio_hash, campaign, filtered=True)

        incomplete_anchor_schedule = copy.deepcopy(index)
        incomplete_anchor_schedule["cases"][-3]["position"] = 11
        with self.assertRaisesRegex(ValueError, "anchor schedule"):
            parity_run.validate_index(
                incomplete_anchor_schedule, campaign, filtered=True)

        incomplete_pairs = copy.deepcopy(campaign)
        first = incomplete_pairs["cases"][0]
        first["audio"]["repeatsPerEngine"] = 2
        for engine in ("equator2", "solstice", "pairedDry"):
            first["runs"][engine].pop()
        incomplete_entries = copy.deepcopy(index)
        incomplete_entries["cases"][0]["pairCount"] = 2
        incomplete_entries["cases"][0]["runs"].pop()
        with self.assertRaisesRegex(ValueError, "39 case pairs"):
            parity_run.validate_index(
                incomplete_entries, incomplete_pairs, filtered=True)

    def test_room_reverb_wav_header_is_part_of_the_proof(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root:
            path = Path(root) / "room.wav"
            write_wav(path, 0.5)
            expected = parity_report.wav_payload_hash(path)
            index = {
                "sampleRate": RATE,
                "channels": 2,
                "frames": FRAMES,
            }
            parity_run._validate_room_reverb_wav(path, index, expected)
            data = bytearray(path.read_bytes())
            struct.pack_into("<I", data, 24, 44100)
            path.write_bytes(data)
            with self.assertRaisesRegex(ValueError, "WAV header differs"):
                parity_run._validate_room_reverb_wav(path, index, expected)

    def test_failed_validation_still_writes_the_partial_report(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            executable = root / "runner.exe"
            executable.write_bytes(b"runner")

            def run(*_arguments, **_keywords):
                folder = root / "run"
                folder.mkdir()
                (folder / "index.json").write_text("{}", encoding="utf-8")
                return 1

            with (
                mock.patch.object(parity_run, "DEFAULT_EXE", executable),
                mock.patch.object(parity_run, "run_id", return_value="run"),
                mock.patch.object(parity_run, "build_runner") as build_runner,
                mock.patch.object(
                    parity_run, "run_bounded_reference_process", side_effect=run),
                mock.patch.object(
                    parity_run, "bind_campaign",
                    side_effect=ValueError("status counts changed")),
                mock.patch.object(
                    parity_run.parity_report, "write_report",
                    return_value=(root / "report.html", None, {})) as write_report,
                mock.patch.object(
                    parity_run.parity_report, "web_audio_encoder",
                    return_value=fake_mp3),
                mock.patch.object(parity_run.parity_report, "print_outputs") as print_outputs,
            ):
                self.assertEqual(
                    parity_run.main(["--root", str(root)]),
                    1)
                build_runner.assert_called_once_with()
                write_report.assert_called_once_with(root / "run", None, None)
                print_outputs.assert_called_once()

    def test_reference_render_timeout_is_a_blocked_worker(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            executable = root / "runner.exe"
            executable.write_bytes(b"runner")

            def run(*_arguments, **_keywords):
                folder = root / "run"
                folder.mkdir()
                blocker = {
                    "status": "blocked",
                    "stage": "reference-render",
                    "caseId": "source-matrix/wavetable/Wavetable Symmetry/1",
                    "run": 1,
                    "timeoutMilliseconds": 120000,
                    "message": "The reference render exceeded its process-safe deadline.",
                }
                (folder / "reference-timeout.json").write_text(
                    json.dumps(blocker), encoding="utf-8")
                return 70

            error_output = io.StringIO()
            with (
                contextlib.redirect_stderr(error_output),
                mock.patch.object(parity_run, "DEFAULT_EXE", executable),
                mock.patch.object(parity_run, "run_id", return_value="run"),
                mock.patch.object(parity_run, "build_runner"),
                mock.patch.object(
                    parity_run, "run_bounded_reference_process", side_effect=run),
                mock.patch.object(
                    parity_run.parity_report, "web_audio_encoder",
                    return_value=fake_mp3),
            ):
                self.assertEqual(parity_run.main(["--root", str(root)]), 1)
            self.assertIn("Blocked at reference-render", error_output.getvalue())
            self.assertIn(
                "source-matrix/wavetable/Wavetable Symmetry/1 repeat 1",
                error_output.getvalue())

    def test_interrupted_source_run_attempts_one_bounded_resume(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            executable = root / "runner.exe"
            executable.write_bytes(b"runner")

            attempts = 0

            def run(_command, environment, _run_dir):
                nonlocal attempts
                attempts += 1
                folder = root / "run"
                if attempts == 2:
                    self.assertEqual(
                        environment["SOLSTICE_DIFFERENTIAL_RESUME_SOURCE"], "1")
                    return 7
                completed = folder / "completed" / "cases"
                completed.mkdir(parents=True)
                checkpoint = {
                    "schema": "solstice.differential-diagnostic-case",
                    "schemaVersion": 1,
                    "diagnostic": True,
                    "canonical": False,
                    "position": 0,
                    "caseId": "source-matrix/wavetable/baseline",
                    "result": {"state": "rendered-unjudged"},
                    "runs": [],
                }
                (completed / "0001.json").write_text(
                    json.dumps(checkpoint), encoding="utf-8")
                (folder / "reference-timeout.json").write_text(json.dumps({
                    "status": "blocked",
                    "stage": "reference-render",
                    "caseId": "source-matrix/wavetable/Wavetable Position/0",
                    "run": 1,
                    "timeoutMilliseconds": 120000,
                    "message": "timeout",
                }), encoding="utf-8")
                return parity_run.REFERENCE_RENDER_TIMEOUT_EXIT_CODE

            with (
                contextlib.redirect_stderr(io.StringIO()),
                mock.patch.object(parity_run, "DEFAULT_EXE", executable),
                mock.patch.object(parity_run, "run_id", return_value="run"),
                mock.patch.object(parity_run, "build_runner"),
                mock.patch.object(
                    parity_run, "run_bounded_reference_process",
                    side_effect=run) as worker,
                mock.patch.object(parity_run, "bind_campaign") as bind,
                mock.patch.object(
                    parity_run.parity_report, "web_audio_encoder",
                    return_value=fake_mp3),
            ):
                self.assertEqual(
                    parity_run.main([
                        "--root", str(root), "--filter", "source-matrix"]),
                    7)
            folder = root / "run"
            self.assertEqual(worker.call_count, 2)
            bind.assert_not_called()
            self.assertTrue((folder / "completed" / "cases" /
                             "0001.json").is_file())
            self.assertFalse((folder / "campaign.json").exists())
            self.assertFalse((folder / "index.json").exists())

    def test_source_timeout_resume_uses_the_same_run_and_finalizers(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            executable = root / "runner.exe"
            executable.write_bytes(b"runner")
            attempts = 0

            def run(_command, environment, run_dir):
                nonlocal attempts
                attempts += 1
                run_dir.mkdir(parents=True, exist_ok=True)
                if attempts == 1:
                    (run_dir / "completed").mkdir()
                    (run_dir / "reference-timeout.json").write_text(
                        json.dumps({
                            "status": "blocked",
                            "stage": "reference-load",
                            "caseId": "source-matrix/wavetable/baseline",
                            "run": 1,
                            "timeoutMilliseconds": 120000,
                            "message": "timeout",
                        }), encoding="utf-8")
                    return parity_run.REFERENCE_RENDER_TIMEOUT_EXIT_CODE
                self.assertFalse(
                    (run_dir / "reference-timeout.json").exists())
                self.assertEqual(
                    environment["SOLSTICE_DIFFERENTIAL_RESUME_SOURCE"], "1")
                (run_dir / "campaign.json").write_text("{}")
                (run_dir / "index.json").write_text("{}")
                return 0

            with (
                contextlib.redirect_stderr(io.StringIO()),
                mock.patch.object(parity_run, "DEFAULT_EXE", executable),
                mock.patch.object(parity_run, "run_id", return_value="run"),
                mock.patch.object(parity_run, "build_runner"),
                mock.patch.object(
                    parity_run, "run_bounded_reference_process",
                    side_effect=run) as worker,
                mock.patch.object(parity_run, "bind_campaign") as bind,
                mock.patch.object(
                    parity_run.parity_report, "write_report",
                    return_value=(root / "report.html", None, {})),
                mock.patch.object(
                    parity_run.parity_report, "print_outputs"),
                mock.patch.object(
                    parity_run.parity_report, "web_audio_encoder",
                    return_value=fake_mp3),
            ):
                self.assertEqual(
                    parity_run.main([
                        "--root", str(root), "--filter", "source-matrix"]),
                    0)
            self.assertEqual(worker.call_count, 2)
            self.assertEqual(bind.call_count, 1)
            self.assertTrue((root / "run" / "completed").is_dir())
            self.assertTrue(
                (root / "run" / "reference-timeout-initial.json").is_file())
            self.assertFalse(
                (root / "run" / "reference-timeout.json").exists())

    def test_finalized_resumed_mismatch_still_binds_and_reports(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            executable = root / "runner.exe"
            executable.write_bytes(b"runner")
            attempts = 0

            def run(_command, _environment, run_dir):
                nonlocal attempts
                attempts += 1
                run_dir.mkdir(parents=True, exist_ok=True)
                if attempts == 1:
                    (run_dir / "reference-stage.json").write_text(
                        json.dumps({
                            "status": "running",
                            "stage": "reference-load",
                            "caseId": "original",
                            "run": 1,
                        }), encoding="utf-8")
                    (run_dir / "reference-timeout.json").write_text(
                        json.dumps({
                            "status": "blocked",
                            "stage": "reference-load",
                            "caseId": "source-matrix/wavetable/baseline",
                            "run": 1,
                            "timeoutMilliseconds": 120000,
                            "message": "timeout",
                        }), encoding="utf-8")
                    return parity_run.REFERENCE_RENDER_TIMEOUT_EXIT_CODE
                self.assertFalse(
                    (run_dir / "reference-stage.json").exists())
                (run_dir / "reference-stage.json").write_text(
                    json.dumps({
                        "status": "running",
                        "stage": "reference-load",
                        "caseId": "stale",
                        "run": 1,
                    }), encoding="utf-8")
                (run_dir / "campaign.json").write_text("{}")
                (run_dir / "index.json").write_text("{}")
                return 7

            with (
                contextlib.redirect_stderr(io.StringIO()),
                mock.patch.object(parity_run, "DEFAULT_EXE", executable),
                mock.patch.object(parity_run, "run_id", return_value="run"),
                mock.patch.object(parity_run, "build_runner"),
                mock.patch.object(
                    parity_run, "run_bounded_reference_process",
                    side_effect=run),
                mock.patch.object(
                    parity_run, "bind_campaign") as bind,
                mock.patch.object(
                    parity_run.parity_report, "write_report",
                    return_value=(root / "report.html", None, {})) as report,
                mock.patch.object(
                    parity_run.parity_report, "print_outputs"),
                mock.patch.object(
                    parity_run.parity_report, "web_audio_encoder",
                    return_value=fake_mp3),
            ):
                self.assertEqual(
                    parity_run.main([
                        "--root", str(root), "--filter", "source-matrix"]),
                    7)
            bind.assert_called_once()
            report.assert_called_once()
            self.assertTrue(
                (root / "run" / "reference-timeout-initial.json").is_file())
            self.assertFalse(
                (root / "run" / "reference-timeout.json").exists())
            self.assertTrue(
                (root / "run" / "reference-stage.json").is_file())

    def test_source_resume_continues_while_workers_make_progress(self):
        def timeout(run_dir, attempt):
            (run_dir / "reference-timeout.json").write_text(json.dumps({
                "status": "blocked",
                "stage": "reference-load",
                "caseId": f"source-matrix/wavetable/case-{attempt}",
                "run": 1,
                "timeoutMilliseconds": 120000,
                "message": "timeout",
            }), encoding="utf-8")
            return parity_run.REFERENCE_RENDER_TIMEOUT_EXIT_CODE

        for progress, expected_code, expected_calls in (
                (True, 0, 4), (False, 1, 4)):
            with self.subTest(progress=progress), tempfile.TemporaryDirectory(
                    dir=TEST_ROOT) as root_name:
                root = Path(root_name)
                executable = root / "runner.exe"
                executable.write_bytes(b"runner")
                attempts = 0

                def run(_command, _environment, run_dir):
                    nonlocal attempts
                    attempts += 1
                    cases = run_dir / "completed" / "cases"
                    cases.mkdir(parents=True, exist_ok=True)
                    if progress or attempts == 1:
                        (cases / f"{attempts:04d}.json").write_text("{}")
                    if progress and attempts == 4:
                        (run_dir / "campaign.json").write_text("{}")
                        (run_dir / "index.json").write_text("{}")
                        return 0
                    return timeout(run_dir, attempts)

                with (
                    contextlib.redirect_stderr(io.StringIO()),
                    contextlib.redirect_stdout(io.StringIO()),
                    mock.patch.object(parity_run, "DEFAULT_EXE", executable),
                    mock.patch.object(parity_run, "run_id", return_value="run"),
                    mock.patch.object(parity_run, "build_runner"),
                    mock.patch.object(
                        parity_run, "run_bounded_reference_process",
                        side_effect=run) as worker,
                    mock.patch.object(parity_run, "bind_campaign"),
                    mock.patch.object(parity_run, "repair_source_blocks",
                                      return_value=0),
                    mock.patch.object(
                        parity_run.parity_report, "write_report",
                        return_value=(root / "report.html", None, {})),
                    mock.patch.object(
                        parity_run.parity_report, "print_outputs"),
                    mock.patch.object(
                        parity_run.parity_report, "web_audio_encoder",
                        return_value=fake_mp3),
                ):
                    self.assertEqual(
                        parity_run.main([
                            "--root", str(root), "--filter", "source-matrix"]),
                        expected_code)
                self.assertEqual(worker.call_count, expected_calls)
                self.assertTrue(
                    (root / "run" / "reference-timeout-initial.json").is_file())
                self.assertTrue(
                    (root / "run" / "reference-timeout-3.json").is_file())

    def test_resume_option_continues_a_stopped_source_run(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            executable = root / "runner.exe"
            executable.write_bytes(b"runner")
            stopped = root / "stopped-run"
            stopped.mkdir()
            (stopped / "reference-timeout-initial.json").write_text("{}")
            (stopped / "reference-timeout.json").write_text("{}")

            def run(_command, environment, run_dir):
                self.assertEqual(run_dir, stopped)
                self.assertEqual(
                    environment["SOLSTICE_DIFFERENTIAL_RUN_ID"], "stopped-run")
                self.assertEqual(
                    environment["SOLSTICE_DIFFERENTIAL_RESUME_SOURCE"], "1")
                self.assertTrue((run_dir / "reference-timeout-2.json").is_file())
                (run_dir / "campaign.json").write_text("{}")
                (run_dir / "index.json").write_text("{}")
                return 0

            with (
                contextlib.redirect_stdout(io.StringIO()),
                mock.patch.object(parity_run, "DEFAULT_EXE", executable),
                mock.patch.object(parity_run, "build_runner"),
                mock.patch.object(
                    parity_run, "run_bounded_reference_process",
                    side_effect=run) as worker,
                mock.patch.object(parity_run, "bind_campaign"),
                mock.patch.object(parity_run, "repair_source_blocks",
                                  return_value=0),
                mock.patch.object(
                    parity_run.parity_report, "write_report",
                    return_value=(root / "report.html", None, {})),
                mock.patch.object(parity_run.parity_report, "print_outputs"),
                mock.patch.object(
                    parity_run.parity_report, "web_audio_encoder",
                    return_value=fake_mp3),
            ):
                self.assertEqual(
                    parity_run.main([
                        "--root", str(root), "--filter", "source-matrix",
                        "--resume", "stopped-run"]),
                    0)
                with contextlib.redirect_stderr(io.StringIO()):
                    with self.assertRaises(SystemExit):
                        parity_run.main([
                            "--root", str(root), "--filter", "chorus",
                            "--resume", "stopped-run"])
            self.assertEqual(worker.call_count, 1)

    def test_resumed_timeout_requires_a_new_blocker_marker(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            root = Path(root_name)
            executable = root / "runner.exe"
            executable.write_bytes(b"runner")
            attempts = 0
            original = None

            def run(_command, _environment, run_dir):
                nonlocal attempts, original
                attempts += 1
                run_dir.mkdir(parents=True, exist_ok=True)
                if attempts == 1:
                    original = {
                        "status": "blocked",
                        "stage": "reference-load",
                        "caseId": "source-matrix/wavetable/baseline",
                        "run": 1,
                        "timeoutMilliseconds": 120000,
                        "message": "original timeout",
                    }
                    (run_dir / "reference-timeout.json").write_text(
                        json.dumps(original), encoding="utf-8")
                    return parity_run.REFERENCE_RENDER_TIMEOUT_EXIT_CODE
                self.assertFalse(
                    (run_dir / "reference-timeout.json").exists())
                return parity_run.REFERENCE_RENDER_TIMEOUT_EXIT_CODE

            error = io.StringIO()
            with (
                contextlib.redirect_stderr(error),
                mock.patch.object(parity_run, "DEFAULT_EXE", executable),
                mock.patch.object(parity_run, "run_id", return_value="run"),
                mock.patch.object(parity_run, "build_runner"),
                mock.patch.object(
                    parity_run, "run_bounded_reference_process",
                    side_effect=run),
                mock.patch.object(
                    parity_run.parity_report, "web_audio_encoder",
                    return_value=fake_mp3),
            ):
                self.assertEqual(
                    parity_run.main([
                        "--root", str(root), "--filter", "source-matrix"]),
                    1)
            archived = root / "run" / "reference-timeout-initial.json"
            self.assertEqual(
                json.loads(archived.read_text(encoding="utf-8")), original)
            self.assertFalse(
                (root / "run" / "reference-timeout.json").exists())
            self.assertIn(
                "without a new blocker marker", error.getvalue())

    def test_reference_process_watchdog_handles_exit_and_message_hang(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            run_dir = Path(root_name)
            environment = dict(os.environ)
            environment["SOLSTICE_REFERENCE_RENDER_TIMEOUT_MS"] = "80"
            self.assertEqual(
                parity_run.run_bounded_reference_process(
                    [sys.executable, "-c", "raise SystemExit(0)"],
                    environment, run_dir),
                0)
            self.assertEqual(
                parity_run.run_bounded_reference_process(
                    [sys.executable, "-c", "raise SystemExit(7)"],
                    environment, run_dir),
                7)

            completed = run_dir / "index.json"
            marker = run_dir / "reference-stage.json"
            script = (
                "import json,sys,time;"
                "from pathlib import Path;"
                "Path(sys.argv[2]).write_text("
                "json.dumps({'cases':[{'caseId':'completed-row'}]}));"
                "Path(sys.argv[1]).write_text(json.dumps({"
                "'status':'running','stage':'reference-load',"
                "'caseId':'Enabled/1','run':1}));"
                "print('Reference stage: Enabled/1 repeat 1 load start',"
                " file=sys.stderr, flush=True);"
                "time.sleep(60)"
            )
            self.assertEqual(
                parity_run.run_bounded_reference_process(
                    [sys.executable, "-c", script, str(marker), str(completed)],
                    environment, run_dir),
                parity_run.REFERENCE_RENDER_TIMEOUT_EXIT_CODE)
            self.assertEqual(
                json.loads(completed.read_text(encoding="utf-8")),
                {"cases": [{"caseId": "completed-row"}]})
            blocker = parity_run.reference_timeout_blocker(run_dir)
            self.assertEqual(blocker["stage"], "reference-load")
            self.assertEqual(blocker["caseId"], "Enabled/1")
            self.assertEqual(blocker["run"], 1)

    def test_reference_stage_marker_rejects_invalid_json_shape(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            run_dir = Path(root_name)
            (run_dir / "reference-stage.json").write_text(
                '{"status":"running","stage":"reference-load",'
                '"caseId":"Enabled/1","run":"one"}',
                encoding="utf-8")
            with self.assertRaisesRegex(
                    ValueError, "valid running reference stage"):
                parity_run.reference_stage_marker(run_dir)
            (run_dir / "reference-timeout.json").write_text(
                '{"status":"blocked","stage":"reference-state",'
                '"caseId":"Enabled/1","run":1,'
                '"timeoutMilliseconds":"late","message":"timeout"}',
                encoding="utf-8")
            with self.assertRaisesRegex(
                    ValueError, "valid blocked reference timeout"):
                parity_run.reference_timeout_blocker(run_dir)

    def test_reference_stage_marker_tolerates_completion_race(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            run_dir = Path(root_name)
            with mock.patch.object(
                    Path, "read_text", side_effect=FileNotFoundError):
                self.assertIsNone(parity_run.reference_stage_marker(run_dir))

            (run_dir / "reference-stage.json").write_text(
                "{", encoding="utf-8")
            with self.assertRaises(json.JSONDecodeError):
                parity_run.reference_stage_marker(run_dir)
            (run_dir / "reference-stage.json").write_text("", encoding="utf-8")
            with self.assertRaises(json.JSONDecodeError):
                parity_run.reference_stage_marker(run_dir)

    def test_reference_stage_marker_retries_permission_then_reads_or_cleans_up(self):
        marker = {
            "status": "running",
            "stage": "reference-load",
            "caseId": "Enabled/1",
            "run": 1,
        }
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            run_dir = Path(root_name)
            with mock.patch.object(
                    Path, "read_text",
                    side_effect=[PermissionError("sharing"), json.dumps(marker)]):
                with mock.patch.object(parity_run.time, "sleep"):
                    self.assertEqual(
                        parity_run.reference_stage_marker(run_dir), marker)
            with mock.patch.object(
                    Path, "read_text",
                    side_effect=[PermissionError("sharing"), FileNotFoundError]):
                with mock.patch.object(parity_run.time, "sleep"):
                    self.assertIsNone(parity_run.reference_stage_marker(run_dir))

            process = mock.Mock()
            process.wait.side_effect = [
                parity_run.subprocess.TimeoutExpired("runner", 0.05),
                0,
            ]
            process.poll.return_value = 0
            with (
                mock.patch.object(
                    parity_run.subprocess, "Popen", return_value=process),
                mock.patch.object(
                    Path, "read_text",
                    side_effect=PermissionError("access is denied")),
                mock.patch.object(parity_run.time, "sleep"),
            ):
                self.assertEqual(
                    parity_run.run_bounded_reference_process(
                        ["runner"], {}, run_dir),
                    0)

            def wait(timeout):
                if timeout == 5:
                    return 0
                raise parity_run.subprocess.TimeoutExpired("runner", timeout)

            process = mock.Mock()
            process.wait.side_effect = wait
            process.poll.return_value = None
            with (
                mock.patch.object(
                    parity_run.subprocess, "Popen", return_value=process),
                mock.patch.object(
                    Path, "read_text",
                    side_effect=PermissionError("access is denied")),
                mock.patch.object(parity_run.time, "sleep"),
                mock.patch.object(
                    parity_run.time, "monotonic",
                    side_effect=itertools.count(1.0, 0.04).__next__),
                self.assertRaisesRegex(
                    RuntimeError,
                    r"Cannot read reference stage marker .* after 20 "
                    r"permission failures: access is denied"),
            ):
                parity_run.run_bounded_reference_process(
                    ["runner"],
                    {"SOLSTICE_REFERENCE_RENDER_TIMEOUT_MS": "80"}, run_dir)
            process.terminate.assert_called_once_with()
            process.kill.assert_not_called()

    @unittest.skipUnless(sys.platform == "win32", "Windows sharing lock test")
    def test_reference_stage_marker_retries_real_windows_share_lock(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            marker_path = Path(root_name) / "reference-stage.json"
            expected = {
                "status": "running",
                "stage": "reference-load",
                "caseId": "FM Modulator 2/2",
                "run": 2,
            }
            marker_path.write_text(json.dumps(expected), encoding="utf-8")
            kernel32 = ctypes.windll.kernel32
            kernel32.CreateFileW.restype = ctypes.c_void_p
            kernel32.CloseHandle.argtypes = [ctypes.c_void_p]
            handle = kernel32.CreateFileW(
                str(marker_path), 0x80000000, 0, None, 3, 0x80, None)
            if handle == ctypes.c_void_p(-1).value:
                raise ctypes.WinError()
            release = threading.Thread(
                target=lambda: (
                    time.sleep(
                        parity_run.REFERENCE_STAGE_READ_RETRY_SECONDS * 3),
                    kernel32.CloseHandle(handle)))
            release.start()
            try:
                self.assertEqual(
                    parity_run.reference_stage_marker(Path(root_name)),
                    expected)
            finally:
                release.join()

    def test_reference_permission_retry_keeps_stage_deadline(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            run_dir = Path(root_name)
            marker = json.dumps({
                "status": "running",
                "stage": "reference-state",
                "caseId": "FM Modulator 2/2",
                "run": 2,
            })
            process = mock.Mock()
            process.wait.side_effect = [
                parity_run.subprocess.TimeoutExpired("runner", 0.05),
                parity_run.subprocess.TimeoutExpired("runner", 0.05),
                parity_run.subprocess.TimeoutExpired("runner", 0.05),
                0,
            ]
            process.poll.return_value = None
            with (
                mock.patch.object(
                    parity_run.subprocess, "Popen", return_value=process),
                mock.patch.object(
                    Path, "read_text",
                    side_effect=[
                        marker, PermissionError("sharing"), marker, marker]),
                mock.patch.object(
                    parity_run.time, "monotonic",
                    side_effect=[1.0, 1.04, 1.08, 1.081]),
                mock.patch.object(parity_run.time, "sleep"),
                mock.patch.object(parity_run, "stop_reference_process") as stop,
            ):
                self.assertEqual(
                    parity_run.run_bounded_reference_process(
                        ["runner"],
                        {"SOLSTICE_REFERENCE_RENDER_TIMEOUT_MS": "80"},
                        run_dir),
                    parity_run.REFERENCE_RENDER_TIMEOUT_EXIT_CODE)
            self.assertEqual(
                parity_run.reference_timeout_blocker(run_dir)["caseId"],
                "FM Modulator 2/2")
            self.assertGreaterEqual(stop.call_count, 1)

    def test_reference_monitor_closes_only_its_child_on_monitor_error(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as root_name:
            run_dir = Path(root_name)
            for exit_code in (0, 7):
                with self.subTest(exit_code=exit_code):
                    process = mock.Mock()
                    process.wait.return_value = exit_code
                    process.poll.return_value = exit_code
                    with mock.patch.object(
                            parity_run.subprocess, "Popen",
                            return_value=process):
                        self.assertEqual(
                            parity_run.run_bounded_reference_process(
                                ["runner"], {}, run_dir),
                            exit_code)
                    process.terminate.assert_not_called()
                    process.kill.assert_not_called()
            for error in (ValueError("invalid marker"), KeyboardInterrupt()):
                with self.subTest(error=type(error).__name__):
                    process = mock.Mock()
                    process.wait.side_effect = [
                        parity_run.subprocess.TimeoutExpired("runner", 0.05),
                        0,
                    ]
                    process.poll.return_value = None
                    with (
                        mock.patch.object(
                            parity_run.subprocess, "Popen",
                            return_value=process),
                        mock.patch.object(
                            parity_run, "reference_stage_marker",
                            side_effect=error),
                        self.assertRaises(type(error)),
                    ):
                        parity_run.run_bounded_reference_process(
                            ["runner"], {}, run_dir)
                    process.terminate.assert_called_once_with()
                    process.kill.assert_not_called()


if __name__ == "__main__":
    unittest.main()
