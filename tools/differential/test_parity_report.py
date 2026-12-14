#!/usr/bin/env python3
"""Tests for the local differential listening report."""

import array
import json
import math
import struct
import tempfile
import unittest
import urllib.parse
from pathlib import Path
from unittest import mock

import parity_report
import parity_run


RATE = 48000
FRAMES = parity_report.SPECTRUM_WINDOW * 2
TEST_ROOT = parity_report.REPO / "build" / "differential-report-test"
DATA_START = '<script id="report-data" type="application/json">'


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


def write_run(run_dir):
    pairs = []
    for case_id in ("mismatch-case", "anchor-wavetable-default-1"):
        for run in (1, 2) if case_id == "mismatch-case" else (1,):
            equator2 = f"{case_id}/run-{run}-equator2-a.wav"
            solstice = f"{case_id}/run-{run}-solstice-b.wav"
            write_wav(run_dir / equator2, 0.5)
            write_wav(run_dir / solstice, 0.25)
            pairs.append((case_id, {"run": run, "equator2A": equator2, "solsticeB": solstice}))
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
            {"caseId": "anchor-wavetable-default-1", "kind": "anchor", "position": 0,
             "family": "Load history", "status": "anchor", "firstFailure": None, "metrics": {},
             "runs": runs("anchor-wavetable-default-1")},
        ],
    }
    campaign = {
        "schema": parity_report.CAMPAIGN_SCHEMA, "caseCount": 2,
        "cases": [
            {"id": "mismatch-case", "status": "mismatch", "source": "Sampler",
             "runs": {"equator2": engine_runs(2), "solstice": engine_runs(2)}},
            {"id": "blocked-case", "status": "blocked", "firstFailure": blocker},
        ],
        "anchors": [{"id": "anchor-wavetable-default", "position": 0, "measured": True,
                     "runs": {"equator2": engine_runs(1), "solstice": engine_runs(1)}}],
    }
    (run_dir / "index.json").write_text(json.dumps(index), encoding="utf-8")
    (run_dir / "campaign.json").write_text(json.dumps(campaign), encoding="utf-8")
    return index, campaign


class ParityReportTests(unittest.TestCase):
    def setUp(self):
        TEST_ROOT.mkdir(parents=True, exist_ok=True)
        self.folder = tempfile.TemporaryDirectory(dir=TEST_ROOT)
        self.run_dir = Path(self.folder.name)
        self.index, self.campaign = write_run(self.run_dir)

    def tearDown(self):
        self.folder.cleanup()

    def test_report_has_one_row_for_each_case_anchor_and_blocker(self):
        output, site, report = parity_report.write_report(self.run_dir / "index.json", workers=1)

        self.assertEqual(output, self.run_dir.resolve() / "report.html")
        self.assertIsNone(site)
        self.assertFalse((self.run_dir / parity_report.SITE_FOLDER).exists())
        cases = {case["id"]: case for case in report["cases"]}
        self.assertEqual(list(cases), ["mismatch-case", "blocked-case", "anchor-wavetable-default-1"])
        self.assertEqual(report["counts"]["mismatch"], 1)
        self.assertEqual(report["counts"]["blocked"], 1)
        self.assertEqual(report["counts"]["anchor"], 1)

        blocked = cases["blocked-case"]
        self.assertEqual(blocked["runs"], [])
        self.assertIsNone(blocked["analysis"])
        self.assertEqual(blocked["firstFailure"], self.campaign["cases"][1]["firstFailure"])

        mismatch = cases["mismatch-case"]
        self.assertEqual(mismatch["firstFailedMetric"], "rmsDb")
        self.assertEqual([run["run"] for run in mismatch["runs"]], [1, 2])
        for case in (mismatch, cases["anchor-wavetable-default-1"]):
            links = [case["analysis"]] + [run[engine]["href"] for run in case["runs"]
                                          for engine in ("equator2", "solstice")]
            for link in links:
                self.assertNotIn(":", link)
                self.assertFalse(link.startswith("/"))
                self.assertTrue((self.run_dir / link).is_file(), link)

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

    def test_site_has_mp3_players_and_no_link_out_of_the_folder(self):
        output, site, report = parity_report.write_report(self.run_dir, workers=2, encoder=fake_mp3)

        site_dir = (self.run_dir / parity_report.SITE_FOLDER).resolve()
        self.assertEqual(site, site_dir / "index.html")
        files = [path for path in site_dir.rglob("*") if path.is_file()]
        self.assertEqual([path for path in files if path.suffix == ".wav"], [])
        self.assertEqual(len([path for path in files if path.suffix == ".mp3"]), 6)
        self.assertTrue((site_dir / ".nojekyll").is_file())
        self.assertTrue((site_dir / "index.json").is_file())
        self.assertTrue((site_dir / "campaign.json").is_file())

        def resolves(base, link):
            self.assertNotIn(":", link)
            self.assertFalse(link.startswith("/"))
            target = (base / urllib.parse.unquote(link)).resolve()
            self.assertTrue(target.is_file(), link)
            return target

        html = site.read_text(encoding="utf-8")
        self.assertNotIn("../", html)
        data = report_data(html)
        self.assertEqual(set(data["links"]), {"index", "campaign"})
        links = list(data["links"].values())
        for case in data["cases"]:
            links += [case["analysis"]] if case["analysis"] else []
            for run in case["runs"]:
                self.assertIsNone(run["folder"])
                for engine in parity_report.ENGINES:
                    self.assertIsNone(run[engine]["href"])
                    self.assertTrue(run[engine]["mp3"].endswith(".mp3"))
                    links.append(run[engine]["mp3"])
        self.assertEqual(len(links), 10)
        for link in links:
            self.assertIn(site_dir, resolves(site_dir, link).parents)

        # The local report plays the same MP3 files and keeps the WAV links.
        for case in report["cases"]:
            for run in case["runs"]:
                for engine in parity_report.ENGINES:
                    self.assertEqual(resolves(self.run_dir, run[engine]["href"]).suffix, ".wav")
                    self.assertIn(site_dir, resolves(self.run_dir, run[engine]["mp3"]).parents)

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


class ParityRunTests(unittest.TestCase):
    def test_environment_replaces_an_old_filter(self):
        base = {"PATH": "bin", "SOLSTICE_DIFFERENTIAL_FILTER": "old"}
        every_case = parity_run.campaign_environment(base, Path("root"), "run", None)
        self.assertNotIn("SOLSTICE_DIFFERENTIAL_FILTER", every_case)
        self.assertEqual(every_case["SOLSTICE_DIFFERENTIAL_RUN_ID"], "run")
        self.assertEqual(every_case["PATH"], "bin")
        selected = parity_run.campaign_environment(base, Path("root"), "run", "chorus")
        self.assertEqual(selected["SOLSTICE_DIFFERENTIAL_FILTER"], "chorus")
        self.assertEqual(base["SOLSTICE_DIFFERENTIAL_FILTER"], "old")


if __name__ == "__main__":
    unittest.main()
