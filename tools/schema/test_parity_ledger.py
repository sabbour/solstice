#!/usr/bin/env python3
"""Tests for the format 2.0.11 parity ledger."""

import copy
import json
import math
import unittest

from parity_ledger import (
    GROUPS,
    MODULATION_DIFFERENTIAL_PROOF,
    OUTPUT,
    ROUTING_DIFFERENTIAL_PROOF,
    SCHEMA,
    SOURCE_DIFFERENTIAL_PROOF,
    V1_HARNESS,
    V2_HARNESS,
    campaign_record,
    generate_ledger,
    host_record,
    index_matrix,
    rendered,
    symmetric_ledger_input,
    symmetric_record,
    validate_ledger,
)
from control_groups import load_groups


class ParityLedgerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
        sections = load_groups(cls.schema, GROUPS)
        cls.section_by_id = index_matrix(sections)
        cls.rows = generate_ledger()

    def test_checked_in_ledger_matches_generator(self):
        self.assertEqual(OUTPUT.read_text(encoding="utf-8"), rendered(self.rows))

    def test_missing_field_fails(self):
        rows = copy.deepcopy(self.rows)
        rows.pop()
        with self.assertRaisesRegex(ValueError, "missing fields"):
            validate_ledger(rows, self.schema, self.section_by_id)

    def test_duplicate_field_fails(self):
        rows = copy.deepcopy(self.rows)
        rows.append(copy.deepcopy(rows[0]))
        with self.assertRaisesRegex(ValueError, "duplicate ledger field"):
            validate_ledger(rows, self.schema, self.section_by_id)

    def test_unknown_status_fails(self):
        rows = copy.deepcopy(self.rows)
        rows[0]["differential_proof_status"] = "unknown"
        with self.assertRaisesRegex(ValueError, "unknown differential proof status"):
            validate_ledger(rows, self.schema, self.section_by_id)

    def test_silence_never_passes_or_fails_a_field(self):
        def case(status):
            return {"report": "routing", "raw": "0", "status": status,
                    "detail": status, "evidenceFile": "evidence.json"}

        self.assertEqual(campaign_record(
            {}, [case("silence-pass"), case("silence-pass")])["status"],
            "field-silence-pass")
        self.assertEqual(campaign_record(
            {}, [case("silence-pass"), case("metric-pass")])["status"],
            "field-metric-pass")
        self.assertEqual(campaign_record(
            {}, [case("metric-pass"), case("audible-pass")])["status"],
            "field-audible-pass")
        self.assertEqual(campaign_record(
            {}, [case("audible-pass"), case("mismatch")])["status"],
            "field-mismatch")
        self.assertEqual(campaign_record(
            {}, [case("mismatch"), case("blocked")])["status"],
            "field-blocked")
        with self.assertRaisesRegex(ValueError, "unknown case statuses"):
            campaign_record({}, [case("passed")])

    def test_non_audible_host_exclusion_still_needs_value_checks(self):
        field = {"id": "Modulation Legacy Mode", "dependencies": []}
        proof = {
            "renderExcluded": True,
            "renderExclusion": "Off and On render alike.",
            "checks": {"readback": True, "clamp": True},
        }
        self.assertEqual(
            host_record(field, {field["id"]: proof})["status"], "passed")
        proof["checks"]["clamp"] = False
        self.assertEqual(
            host_record(field, {field["id"]: proof})["status"], "failed")

    def test_v1_evidence_is_marked_for_rerun(self):
        for row in self.rows:
            if row["differential_harness"] == V1_HARNESS:
                self.assertIn("symmetric harness", row["next_action"])
            elif row["differential_harness"] == V2_HARNESS:
                self.assertIn("field sweep", row["next_action"])
        rows = copy.deepcopy(self.rows)
        rows[0]["differential_harness"] = (
            "" if rows[0]["differential_harness"] else V1_HARNESS)
        with self.assertRaisesRegex(ValueError, "differential harness"):
            validate_ledger(rows, self.schema, self.section_by_id)

    def test_symmetric_intake_preserves_historical_links(self):
        for path, count in (
            (ROUTING_DIFFERENTIAL_PROOF, 216),
            (SOURCE_DIFFERENTIAL_PROOF, 43),
            (MODULATION_DIFFERENTIAL_PROOF, 155),
        ):
            relative = path.relative_to(SCHEMA.parents[1]).as_posix()
            self.assertEqual(sum(
                relative in row["scalar_evidence_file"]
                or relative in row["historical_evidence_file"]
                for row in self.rows
            ), count)

    def test_symmetric_intake_links_case_evidence_without_aliasing_or_proving_fields(self):
        report = {
            "schema": "solstice.differential-campaign",
            "schemaVersion": 2,
            "caseCount": 2,
            "statusCounts": {
                "blocked": 1, "mismatch": 0, "metric-pass": 0,
                "audible-pass": 1, "silence-pass": 0,
            },
            "cases": [
                {"id": "audible", "family": "sources", "status": "audible-pass",
                 "fieldIds": ["Source 1 Noise Width"], "firstFailure": None},
                {"id": "blocked", "family": "sources", "status": "blocked",
                 "fieldIds": ["Source 1 Noise Width", "Source 1 Type"],
                 "firstFailure": {"stage": "solstice-compile", "message": "Missing asset."}},
            ],
        }
        field_ids = {"Source 1 Type", "Source 2 Noise Width"}
        result = symmetric_ledger_input(report, field_ids, "report.json")
        self.assertEqual(result["fields"], {"Source 1 Type": ["blocked"]})
        self.assertEqual(result["nonSchemaFieldIds"], {"Source 1 Noise Width": ["audible", "blocked"]})
        self.assertEqual(result["fieldTotals"]["fieldsWithCaseOutcome"]["audible-pass"], 0)
        self.assertEqual(result["fieldTotals"]["fieldsProvenByThisInput"], 0)
        self.assertEqual(result["fieldProofRequirements"], {
            "mutation": "One actual field mutation in an active reference context.",
            "audibleControl": "An audible Equator2 control that changes for the mutation.",
        })
        self.assertEqual(result["cases"]["blocked"]["firstFailure"], report["cases"][1]["firstFailure"])
        self.assertEqual(symmetric_record(["blocked"], result)["status"], "blocked")

        report["cases"][1]["id"] = "audible"
        with self.assertRaisesRegex(ValueError, "duplicate symmetric case ID"):
            symmetric_ledger_input(report, field_ids, "report.json")
        report["statusCounts"]["blocked"] = 0
        with self.assertRaisesRegex(ValueError, "status counts"):
            symmetric_ledger_input(report, field_ids, "report.json")

    def test_checked_in_symmetric_input_matches_complete_campaign(self):
        path = OUTPUT.with_name("equator2-differential-symmetric-42.json")
        report = json.loads(path.read_text(encoding="utf-8"))
        self.assertEqual(report["caseCount"], 42)
        self.assertEqual(report["statusCounts"], {
            "silence-pass": 1, "metric-pass": 13, "audible-pass": 28,
            "mismatch": 0, "blocked": 0,
        })
        self.assertEqual([anchor["position"] for anchor in report["anchors"]],
                         [0, 10, 20, 30, 40, 42])
        expected = symmetric_ledger_input(
            report, {field["id"] for field in self.schema["fields"]},
            path.relative_to(SCHEMA.parents[1]).as_posix())
        actual = OUTPUT.with_name("parity-ledger-symmetric-input.json").read_text(encoding="utf-8")
        self.assertEqual(actual, json.dumps(expected, indent=2) + "\n")
        linked = [row for row in self.rows if row["differential_harness"] == V2_HARNESS]
        self.assertEqual(len(linked), 19)
        self.assertEqual(expected["fieldTotals"]["linkedFields"], 19)
        self.assertEqual(expected["fieldTotals"]["fieldsProvenByThisInput"], 0)
        self.assertEqual({row["schema_id"] for row in linked}, expected["fields"].keys())
        for row in linked:
            case_ids = expected["fields"][row["schema_id"]]
            self.assertEqual(row["differential_proof_status"], symmetric_record(case_ids, expected)["status"])
            for case_id in case_ids:
                self.assertIn(case_id, row["differential_proof_result"])

    def test_v2_case_rollup_keeps_all_five_outcomes(self):
        order = ["silence-pass", "metric-pass", "audible-pass", "mismatch", "blocked"]
        evidence = {"evidenceFile": "report.json", "cases": {
            status: {"status": status, "firstFailure": None} for status in order
        }}
        for index, status in enumerate(order):
            record = symmetric_record(order[:index + 1], evidence)
            self.assertEqual(record["status"], status)
            self.assertEqual(record["harness"], V2_HARNESS)

    def test_report_numbers_reproduce_case_decisions(self):
        report = json.loads(OUTPUT.with_name(
            "equator2-differential-symmetric-42.json").read_text(encoding="utf-8"))
        for case in report["cases"]:
            with self.subTest(case=case["id"]):
                status = case["status"]
                metrics = case["metrics"]
                if status == "silence-pass":
                    self.assertFalse(metrics)
                    for engine in ("equator2", "solstice"):
                        runs = case["runs"][engine]
                        self.assertEqual(len(runs), case["audio"]["repeatsPerEngine"])
                        self.assertLessEqual(max(run["peak"] for run in runs), 1 / 32768)
                elif status in ("metric-pass", "audible-pass"):
                    self.assertTrue(metrics)
                    self.assertTrue(all(metric["matches"] for metric in metrics.values()))
                    if status == "audible-pass":
                        change = case["audibleChange"]
                        self.assertGreater(change["difference"], change["tolerance"])
                failure = case["firstFailure"]
                if failure and failure["stage"] == "metric":
                    self.assertFalse(metrics[failure["message"]]["matches"])
                for metric in metrics.values():
                    if metric["kind"] == "statistic":
                        noise = 3 * math.hypot(metric["equator2StandardError"],
                                               metric["solsticeStandardError"])
                    else:
                        self.assertEqual(metric["kind"], "paired")
                        noise = metric["equator2RepeatNoise"] + metric["solsticeRepeatNoise"]
                    tolerance = (noise + metric["equator2LoadHistory"]
                                 + metric["solsticeLoadHistory"] + metric["minimumTolerance"])
                    difference = abs(metric["equator2"] - metric["solstice"])
                    self.assertAlmostEqual(metric["tolerance"], tolerance, places=12)
                    self.assertAlmostEqual(metric["difference"], difference, places=12)
                    self.assertEqual(metric["matches"], difference <= tolerance)


if __name__ == "__main__":
    unittest.main()
