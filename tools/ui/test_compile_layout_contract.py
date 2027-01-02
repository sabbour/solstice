#!/usr/bin/env python3
"""Test layout fixture validation."""

import json
import tempfile
import unittest
from pathlib import Path

from compile_layout_contract import load_controls, load_geometry


class LayoutFixtureTests(unittest.TestCase):
    def test_invalid_and_duplicate_controls(self):
        row = {"page": "P", "state": "S", "region": "R", "side": "L",
               "occurrence": "1", "label": "Label", "type": "Button", "row": 0}
        cases = [
            ([row, dict(row)], "duplicate layout row"),
            ([dict(row, type="invalid")], "unknown layout control type"),
            ([dict(row, row=-1)], "invalid row index"),
            ([dict(row, label="")], "invalid label"),
        ]
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "controls.json"
            for rows, message in cases:
                with self.subTest(rows=rows):
                    path.write_text(json.dumps({"controls": rows}), encoding="utf-8")
                    with self.assertRaisesRegex(SystemExit, message):
                        load_controls(path)

    def test_duplicate_geometry_rule(self):
        row = {"state": "S", "panel": "P", "bounds": "(1, 2, 3, 4)",
               "evidence": "Bounds measured"}
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "geometry.json"
            path.write_text(json.dumps({"rules": [row, row]}), encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, "duplicate geometry"):
                load_geometry(path)


if __name__ == "__main__":
    unittest.main()
