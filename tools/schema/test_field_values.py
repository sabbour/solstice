#!/usr/bin/env python3
"""Test the field values JSON against the human-readable tables."""

import itertools
import json
import math
import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
BACKTICK = re.compile(r"`([^`]+)`")
RANGE = re.compile(r"([-+]?\d+(?:\.\d+)?)\.\.([-+]?\d+(?:\.\d+)?)")
NUMBER = re.compile(r"[-+]?(?:\d+\.\d+|\d+)")


def cells(line):
    return [cell.strip() for cell in line.strip().strip("|").split("|")]


def expand(pattern, ids, numbers, multipliers):
    filters = ("Filter 1", "Filter 2") + tuple(
        f"Source {number} Filter" for number in range(1, 7)
    )
    envelopes = ("Amp Envelope",) + tuple(
        f"Envelope {number}" for number in range(2, 6)
    )
    for filter_name, envelope_name, number, multiplier in itertools.product(
        filters if "<Filter>" in pattern else ("",),
        envelopes if "<Envelope>" in pattern else ("",),
        numbers if re.search(r"\bN\b", pattern) else (None,),
        multipliers if re.search(r"\bM\b", pattern) else (None,),
    ):
        candidate = pattern.replace("<Filter>", filter_name)
        candidate = candidate.replace("<Envelope>", envelope_name)
        if number is not None:
            candidate = re.sub(r"\bN\b", str(number), candidate)
        if multiplier is not None:
            candidate = re.sub(r"\bM\b", str(multiplier), candidate)
        if candidate in ids:
            yield candidate


def pattern_ids(field_cell, ids):
    numbers = range(1, 7)
    multipliers = range(1, 7)
    both = re.search(r"N and M = (\d+) to (\d+)", field_cell)
    number = re.search(r"(?:^|, )N = (\d+) to (\d+)", field_cell)
    multiplier = re.search(r"(?:^|, )M = (\d+) to (\d+)", field_cell)
    if both:
        numbers = multipliers = range(int(both.group(1)), int(both.group(2)) + 1)
    if number:
        numbers = range(int(number.group(1)), int(number.group(2)) + 1)
    if multiplier:
        multipliers = range(
            int(multiplier.group(1)),
            int(multiplier.group(2)) + 1,
        )
    return {
        candidate
        for pattern in BACKTICK.findall(field_cell)
        for candidate in expand(pattern, ids, numbers, multipliers)
    }


def numeric_default(text):
    if text.strip() == "—":
        return None
    if "55/93" in text:
        return 55 / 93
    match = NUMBER.search(text.replace("−", "-"))
    return float(match.group()) if match else None


def display_unit(display):
    text = display.lower()
    if "percent" in text:
        return "%"
    if "gain in db" in text or "(-" in text and " db)" in text:
        return "dB"
    if "hz" in text:
        return "Hz"
    if "cents" in text:
        return "ct"
    if "semitones" in text:
        return "st"
    if "seconds" in text or "`0.0001 + " in display or "`10 ×" in display:
        return "s"
    if "suffix `steps`" in display:
        return "steps"
    if "suffix `oct`" in display:
        return "oct"
    if "unitless" in text:
        return None
    return None


class FieldValuesTests(unittest.TestCase):
    def test_tables_agree_with_json(self):
        record = json.loads(
            (ROOT / "preset-schema/2.0.11.field-values.json").read_text(
                encoding="utf-8"
            )
        )
        facts = {field["id"]: field for field in record["fields"]}
        self.assertEqual(len(facts), len(record["fields"]))
        text = (ROOT / "docs/specs/FIELD_VALUES.md").read_text(encoding="utf-8")
        table_rows = 0
        covered = set()
        for line in text.splitlines():
            if not line.startswith("| `"):
                continue
            row = cells(line)
            ids = pattern_ids(row[0], facts)
            if not ids:
                continue
            table_rows += 1
            value_type = row[1].split()[0]
            ranges = RANGE.search(row[1].replace("−", "-"))
            if len(row) >= 5:
                default = numeric_default(row[3])
                display = row[4]
            else:
                default_text = row[1]
                default = None
                default_match = re.search(
                    r"Default ([-+]?\d+(?:\.\d+)?)",
                    default_text,
                    re.IGNORECASE,
                )
                if default_match:
                    default = numeric_default(default_match.group(1))
                display = row[2]
            unit = display_unit(display)
            for field_id in ids:
                fact = facts[field_id]
                covered.add(field_id)
                with self.subTest(field=field_id, row=row[0]):
                    if value_type in ("Float", "Continuous", "Integer"):
                        self.assertEqual(
                            fact["type"],
                            "int" if value_type == "Integer" else "float",
                        )
                    if value_type == "Enum":
                        self.assertEqual(fact["type"], "enum")
                    if value_type == "Toggle":
                        self.assertEqual(fact["type"], "bool")
                    if ranges:
                        self.assertAlmostEqual(
                            fact["rawMin"], float(ranges.group(1))
                        )
                        self.assertAlmostEqual(
                            fact["rawMax"], float(ranges.group(2))
                        )
                    if default is not None and fact["default"] is not None:
                        self.assertTrue(
                            math.isclose(
                                float(fact["default"]),
                                default,
                                rel_tol=1e-5,
                                abs_tol=1e-6,
                            ),
                            f"{fact['default']} != {default}",
                        )
                    if unit is not None:
                        self.assertEqual(fact["unit"], unit)
                    if fact["type"] in ("enum", "bool") and fact["enum"] is not None:
                        labels = [
                            label.strip().replace("`", "")
                            for label in display.split(",")
                        ]
                        self.assertEqual(fact["enum"], labels)
        self.assertGreater(table_rows, 40)
        self.assertEqual(covered, set(facts))


if __name__ == "__main__":
    unittest.main()
