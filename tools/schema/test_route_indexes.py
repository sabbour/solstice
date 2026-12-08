#!/usr/bin/env python3
"""Test the route index check and the generated planner table."""

import json
import shutil
import tempfile
import unittest
from pathlib import Path

import route_indexes as ri

REPO = Path(__file__).resolve().parents[2]


class RouteIndexTest(unittest.TestCase):
    def copy_repo(self):
        temporary = tempfile.TemporaryDirectory(prefix=".route-index-test-", dir=REPO)
        self.addCleanup(temporary.cleanup)
        repo = Path(temporary.name)
        folder = ri.RECORD.parent
        shutil.copytree(REPO / folder, repo / folder)
        (repo / ri.OUTPUT).parent.mkdir(parents=True)
        shutil.copyfile(REPO / ri.OUTPUT, repo / ri.OUTPUT)
        return repo

    def edit_record(self, repo, change):
        path = repo / ri.RECORD
        record = json.loads(path.read_text(encoding="utf-8"))
        change(record)
        path.write_text(json.dumps(record), encoding="utf-8")

    def test_repository_evidence_and_table_agree(self):
        self.assertEqual(ri.run(REPO, write=False), [])
        record = json.loads((REPO / ri.RECORD).read_text(encoding="utf-8"))
        self.assertEqual(len(record["effectIndexes"]), 121)
        shown_other = {
            route["dest"]
            for item in record["inputs"]
            for route in item["routes"]
            if "shown" in route and not ri.EFFECT.match(route["dest"])
        }
        self.assertEqual(len(shown_other), 90)

    def test_check_rejects_a_shown_name_that_differs_between_inputs(self):
        repo = self.copy_repo()

        def change(record):
            sweep = next(item for item in record["inputs"] if "all-indexes" in item["path"])
            sweep["routes"][13]["shown"] = "Effect 1 - Chorus Speed"
        self.edit_record(repo, change)
        errors = ri.run(repo, write=False)
        self.assertTrue(any("index 13" in error and "does not show" in error for error in errors))

    def test_check_rejects_an_index_without_a_route_on_its_type(self):
        repo = self.copy_repo()

        def change(record):
            entry = next(item for item in record["effectIndexes"] if item["index"] == 13)
            entry["type"] = 1
        self.edit_record(repo, change)
        errors = ri.run(repo, write=False)
        self.assertTrue(any("no input routes this index" in error for error in errors))

    def test_check_rejects_a_hand_edited_table(self):
        repo = self.copy_repo()
        output = repo / ri.OUTPUT
        output.write_text(output.read_text(encoding="utf-8").replace("{4, 13}", "{4, 14}"),
                          encoding="utf-8")
        self.assertTrue(any("out of date" in error for error in ri.run(repo, write=False)))


if __name__ == "__main__":
    unittest.main()
