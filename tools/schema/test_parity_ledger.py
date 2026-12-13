#!/usr/bin/env python3
"""Tests for the format 2.0.11 parity ledger."""

import copy
import collections
import json
import unittest

from parity_ledger import (
    MATRIX,
    MODULATION_DIFFERENTIAL_PROOF,
    OUTPUT,
    ROUTING_DIFFERENTIAL_PROOF,
    SCHEMA,
    SOURCE_DIFFERENTIAL_PROOF,
    V1_HARNESS,
    campaign_record,
    generate_ledger,
    family_summary,
    index_matrix,
    rendered,
    symmetric_ledger_input,
    validate_ledger,
)
from compile_controls import parse_matrix


class ParityLedgerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
        sections = parse_matrix(MATRIX)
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

    def test_v1_evidence_is_marked_for_rerun(self):
        for row in self.rows:
            if row["differential_proof_status"] == "untested":
                self.assertEqual(row["differential_harness"], "")
                continue
            self.assertEqual(row["differential_harness"], V1_HARNESS)
            self.assertIn("symmetric harness", row["next_action"])
        rows = copy.deepcopy(self.rows)
        rows[0]["differential_harness"] = (
            "" if rows[0]["differential_harness"] else V1_HARNESS)
        with self.assertRaisesRegex(ValueError, "differential harness"):
            validate_ledger(rows, self.schema, self.section_by_id)

    def test_campaign_evidence_updates_each_field(self):
        rows = [
            row for row in self.rows
            if ROUTING_DIFFERENTIAL_PROOF.relative_to(
                SCHEMA.parents[1]).as_posix()
            in row["scalar_evidence_file"]
        ]
        self.assertEqual(len(rows), 216)
        self.assertEqual(
            collections.Counter(
                row["differential_proof_status"] for row in rows),
            {"field-mismatch": 196, "field-blocked": 20},
        )
        source_path = SOURCE_DIFFERENTIAL_PROOF.relative_to(
            SCHEMA.parents[1]).as_posix()
        self.assertEqual(sum(
            source_path in row["scalar_evidence_file"] for row in self.rows
        ), 43)
        modulation_path = MODULATION_DIFFERENTIAL_PROOF.relative_to(
            SCHEMA.parents[1]).as_posix()
        self.assertEqual(sum(
            modulation_path in row["scalar_evidence_file"] for row in self.rows
        ), 155)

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
        self.assertEqual(result["cases"]["blocked"]["firstFailure"], report["cases"][1]["firstFailure"])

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
        self.assertEqual([anchor["position"] for anchor in report["anchors"]],
                         [0, 10, 20, 30, 40, 42])
        expected = symmetric_ledger_input(
            report, {field["id"] for field in self.schema["fields"]},
            path.relative_to(SCHEMA.parents[1]).as_posix())
        actual = OUTPUT.with_name("parity-ledger-symmetric-input.json").read_text(encoding="utf-8")
        self.assertEqual(actual, json.dumps(expected, indent=2) + "\n")

    def test_family_summary_matches_complete_status_totals(self):
        summary = family_summary(self.rows)
        self.assertEqual(
            summary["campaignManifestCommit"],
            "f4edcbcb2e9746820daa246f0caae8ae354ae5e4",
        )
        self.assertEqual(summary["fields"], 458)
        self.assertEqual(summary["uniqueFields"], 458)
        self.assertEqual(
            {
                family: (
                    totals["field-blocked"],
                    totals["field-mismatch"],
                    totals["untested"],
                )
                for family, totals in summary["families"].items()
            },
            {
                "effects": (28, 0, 0),
                "filters": (0, 132, 0),
                "global": (2, 0, 8),
                "modulation": (139, 11, 0),
                "mpe": (4, 0, 0),
                "routing": (3, 12, 0),
                "sources": (0, 88, 31),
            },
        )


if __name__ == "__main__":
    unittest.main()
