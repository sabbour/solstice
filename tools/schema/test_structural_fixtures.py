#!/usr/bin/env python3
"""Test the structural fixture facts and their check."""

import json
import tempfile
import unittest
from pathlib import Path

import structural_fixtures as sf

REPO = Path(__file__).resolve().parents[2]
EVIDENCE = REPO / "test-data" / "equator2-2.0.11" / "evidence"

HEAD = (
    '<?xml version="1.0" encoding="UTF-8"?>\r\n\r\n'
    '<EQUATOR_PRESET version="2.0.11" uuid="{uuid}" tags="Uncategorized,5D"\r\n'
    '                description="">\r\n'
    "  <MODMATRIX>\r\n"
)
ROUTE = (
    '    <CONNECTION source="LFO 1:0" dest="Effect 1:0" weight="1.0">\r\n'
    "      <CURVE_STATE>\r\n"
    '        <NODE x="0.0" y="0.0" coef="0.0"/>\r\n'
    '        <NODE x="1.0" y="1.0" coef="0.0"/>\r\n'
    "      </CURVE_STATE>\r\n"
    "    </CONNECTION>\r\n"
)
TAIL = (
    "  </MODMATRIX>\r\n"
    '  <PARAM id="Effect 1 Type" value="{type}"/>\r\n'
    "{extra}"
    "</EQUATOR_PRESET>\r\n"
)


def document(uuid, effect_type="0.0", extra="", routes=""):
    return (HEAD.format(uuid=uuid) + routes
            + TAIL.format(type=effect_type, extra=extra)).encode("utf-8")


class StructuralFixtureTest(unittest.TestCase):
    def make_set(self, kind, before, after):
        temporary = tempfile.TemporaryDirectory()
        repo = Path(temporary.name)
        folder = repo / "evidence" / "batch"
        folder.mkdir(parents=True)
        (folder / "before.equatorpreset").write_bytes(before)
        (folder / "after.equatorpreset").write_bytes(after)
        record = {"pairs": [{
            "before": {"path": "evidence/batch/before.equatorpreset"},
            "after": {"path": "evidence/batch/after.equatorpreset"},
            "kind": kind,
            "gesture": "Click a tile.",
        }]}
        path = folder / "structural.json"
        path.write_text(json.dumps(record), encoding="utf-8")
        self.addCleanup(temporary.cleanup)
        return repo, path

    def test_repository_fixtures_name_spans_defaults_and_routes(self):
        self.assertEqual(sf.run(EVIDENCE, REPO, write=False), [])
        for path in sorted(EVIDENCE.rglob("structural.json")):
            for pair in json.loads(path.read_text(encoding="utf-8"))["pairs"]:
                self.assertTrue(pair["changedSpans"])
                self.assertIn("nativeDefaults", pair)
                self.assertIn("affectedRoutes", pair)

    def test_effect_type_pair_names_added_defaults(self):
        before = document("a" * 32)
        after = document("b" * 32, "1.0",
                         '  <PARAM id="Effect 1 Bitcrusher Drive" value="0.0"/>\r\n')
        facts = sf.compute(before, after, "effect-type")
        self.assertEqual(facts["nativeDefaults"], {"Effect 1 Bitcrusher Drive": "0.0"})
        self.assertEqual([span["span"] for span in facts["changedSpans"]],
                         ["root.uuid", "replace"])
        self.assertEqual(facts["changedSpans"][1]["after"]["records"][1],
                         '<PARAM id="Effect 1 Bitcrusher Drive" value="0.0"/>')

    def test_route_add_pair_names_the_new_connection(self):
        facts = sf.compute(document("a" * 32), document("b" * 32, routes=ROUTE), "route-add")
        self.assertEqual(facts["nativeDefaults"]["weight"], "1.0")
        self.assertEqual(facts["affectedRoutes"][0]["dest"], "Effect 1:0")
        self.assertEqual(facts["affectedRoutes"][0]["change"], "added")

    def test_check_rejects_a_pair_without_native_defaults(self):
        repo, path = self.make_set(
            "effect-type", document("a" * 32),
            document("b" * 32, "1.0", '  <PARAM id="Effect 1 Bitcrusher Drive" value="0.0"/>\r\n'))
        sf.run(repo / "evidence", repo, write=True)
        record = json.loads(path.read_text(encoding="utf-8"))
        del record["pairs"][0]["nativeDefaults"]
        path.write_text(json.dumps(record), encoding="utf-8")
        errors = sf.run(repo / "evidence", repo, write=False)
        self.assertTrue(any("missing nativeDefaults" in error for error in errors))

    def test_check_rejects_spans_that_differ_from_the_bytes(self):
        repo, path = self.make_set("route-add", document("a" * 32),
                                   document("b" * 32, routes=ROUTE))
        sf.run(repo / "evidence", repo, write=True)
        record = json.loads(path.read_text(encoding="utf-8"))
        record["pairs"][0]["changedSpans"].pop()
        path.write_text(json.dumps(record), encoding="utf-8")
        errors = sf.run(repo / "evidence", repo, write=False)
        self.assertTrue(any("changedSpans differs" in error for error in errors))

    def test_check_rejects_a_route_pair_without_affected_routes(self):
        repo, _ = self.make_set("route-remove", document("a" * 32), document("b" * 32, "1.0"))
        sf.run(repo / "evidence", repo, write=True)
        errors = sf.run(repo / "evidence", repo, write=False)
        self.assertTrue(any("must name its affected routes" in error for error in errors))

    def test_line_ending_change_is_a_changed_span(self):
        after = document("b" * 32).replace(b"\r\n", b"\n")
        facts = sf.compute(document("a" * 32), after, "no-change")
        self.assertNotEqual([span["span"] for span in facts["changedSpans"]], ["root.uuid"])
        self.assertEqual(sf.rebuild(document("a" * 32), after, facts["changedSpans"]), after)

    def test_check_rejects_an_unknown_kind(self):
        repo, _ = self.make_set("effect_type", document("a" * 32), document("b" * 32, "1.0"))
        sf.run(repo / "evidence", repo, write=True)
        errors = sf.run(repo / "evidence", repo, write=False)
        self.assertTrue(any("unknown kind" in error for error in errors))


if __name__ == "__main__":
    unittest.main()
