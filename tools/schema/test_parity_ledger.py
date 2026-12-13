#!/usr/bin/env python3
"""Tests for the format 2.0.11 parity ledger."""

import copy
import collections
import json
import unittest

from parity_ledger import (
    MATRIX,
    OUTPUT,
    ROUTING_DIFFERENTIAL_PROOF,
    SCHEMA,
    generate_ledger,
    index_matrix,
    rendered,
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

    def test_routing_evidence_updates_each_field(self):
        rows = [
            row for row in self.rows
            if row["scalar_evidence_file"]
            == ROUTING_DIFFERENTIAL_PROOF.relative_to(
                SCHEMA.parents[1]).as_posix()
        ]
        self.assertEqual(len(rows), 216)
        self.assertEqual(
            collections.Counter(
                row["differential_proof_status"] for row in rows),
            {"field-failed": 213, "field-blocked": 3},
        )


if __name__ == "__main__":
    unittest.main()
