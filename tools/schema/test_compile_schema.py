#!/usr/bin/env python3
"""Test evidence generation failures and read-only fallback."""

import hashlib
import json
import tempfile
import unittest
from pathlib import Path

import compile_controls
import compile_schema


ROOT = Path(__file__).resolve().parents[2]


def fixture_bytes():
    return b"confirmed export\n"


def fact_for(path, digest):
    return {
        "version": "2.0.11",
        "facts": [{
            "fieldId": "Source 1 Level",
            "property": "range",
            "default": "0.5",
            "rawMin": "0.0",
            "rawMax": "1.0",
            "fixtures": [{"path": path, "sha256": digest}],
            "changes": [{
                "export": path,
                "changedSpans": [{
                    "span": "PARAM.Source 1 Level.value",
                    "before": {"raw": "0.0"},
                    "after": {"raw": "0.5"},
                }],
            }],
            "hosts": ["equator2"],
            "displayValues": [{"unit": "dB", "text": "-6.0 dB"}],
        }],
    }


def proof_record(field, passed=True, minimum="0.0", maximum="1.0", **extra):
    record = {
        "field": field,
        "values": [
            {"check": "minimum", "written": minimum, "read": minimum},
            {"check": "maximum", "written": maximum, "read": maximum},
        ],
        "renderProof": "direct",
        "renderSource": field,
        "pass": passed,
        "checks": {"readback": True, "clamp": True, "render": passed},
    }
    record.update(extra)
    return record


class CompileSchemaTests(unittest.TestCase):
    @staticmethod
    def add_help_fixture(repo):
        descriptions = repo / "help-descriptions.json"
        descriptions.write_text(
            json.dumps({
                "fields": [
                    {
                        "match": "Source 1 Level",
                        "title": "Level",
                        "summary": "Sets the source level.",
                        "detail": "The value changes the source signal level.",
                    },
                    {
                        "match": "Y",
                        "title": "Y",
                        "summary": "Sets Y.",
                        "detail": "The value changes the stored Y setting.",
                    },
                ],
                "surfaces": [{
                    "id": "page.test",
                    "title": "Test",
                    "summary": "Test the controls.",
                    "detail": "Use the controls in this page.",
                }],
            }),
            encoding="utf-8",
        )
        layout = repo / "layout.md"
        layout.write_text(
            "| `Level` | `Y` | `Test` |",
            encoding="utf-8",
        )
        return descriptions, layout

    def make_fixture_set(self, bad_hash=False):
        temporary = tempfile.TemporaryDirectory(
            prefix=".schema-test-", dir=ROOT / "test-data"
        )
        repo = Path(temporary.name)
        evidence = repo / "evidence" / "batch"
        evidence.mkdir(parents=True)
        export_path = "export.equatorpreset"
        (repo / export_path).write_bytes(fixture_bytes())
        digest = hashlib.sha256(fixture_bytes()).hexdigest()
        if bad_hash:
            digest = "0" * 64
        (evidence / "confirmed.json").write_text(
            json.dumps(fact_for(export_path, digest)), encoding="utf-8"
        )
        (repo / "evidence" / "host-vst3.json").write_text(
            json.dumps({"fields": [proof_record("Source 1 Level")]}),
            encoding="utf-8",
        )
        field_values_path = repo / "field-values.json"
        field_values_path.write_text(
            json.dumps({
                "version": "2.0.11",
                "fields": [
                    {
                        "id": "Source 1 Level",
                        "type": "float",
                        "rawMin": 0.0,
                        "rawMax": 1.0,
                        "default": 0.5,
                        "step": 0.0,
                        "enum": None,
                        "unit": "dB",
                        "display": "slider-to-gain curve",
                        "dependsOn": [],
                    },
                    {
                        "id": "Y",
                        "type": None,
                        "rawMin": None,
                        "rawMax": None,
                        "default": None,
                        "step": None,
                        "enum": None,
                        "unit": None,
                        "display": None,
                        "dependsOn": [],
                    },
                ],
            }),
            encoding="utf-8",
        )
        schema = {
            "sourceEvidence": {"path": export_path},
            "paramCount": 2,
            "fields": [
                {
                    "id": "Source 1 Level",
                    "kind": "observed-decimal",
                    "rawDefault": "0.5",
                },
                {
                    "id": "Y",
                    "kind": "observed-decimal",
                    "rawDefault": "0.25",
                },
            ],
            "implementationState": {},
        }
        matrix = (
            "# Test\n\n"
            "**Observed numeric parameters:** 2\n\n"
            "## Global\n\n"
            "Parameters: 2\n\n"
            "| Native parameter ID | Initial raw value |\n"
            "| --- | --- |\n"
            "| `Source 1 Level` | `0.5` |\n"
            "| `Y` | `0.25` |\n\n"
            "## Structural controls\n\n"
            "- None\n"
        )
        schema_path = repo / "schema.json"
        matrix_path = repo / "matrix.md"
        schema_path.write_text(json.dumps(schema), encoding="utf-8")
        matrix_path.write_text(matrix, encoding="utf-8")
        return temporary, repo, schema_path, matrix_path, field_values_path, evidence

    def test_bad_hash_fails(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set(
            bad_hash=True
        )
        with temporary:
            with self.assertRaisesRegex(SystemExit, "SHA-256 mismatch"):
                compile_schema.generate(
                    schema_path, matrix_path, field_values_path, evidence.parent, repo
                )

    def test_field_without_evidence_stays_read_only(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        with temporary:
            schema_text, _ = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            schema = json.loads(schema_text)
            fields = {field["id"]: field for field in schema["fields"]}
            self.assertEqual(fields["Source 1 Level"]["editability"], "editable")
            self.assertEqual(fields["Y"]["editability"], "read-only")
            self.assertIsNone(fields["Y"]["writer"])

    def test_compile_controls_rejects_editable_field_without_evidence(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        with temporary:
            schema_text, matrix_text = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            schema = json.loads(schema_text)
            schema["fields"][0]["evidence"] = []
            schema_path.write_text(json.dumps(schema), encoding="utf-8")
            matrix_path.write_text(matrix_text, encoding="utf-8")
            help_path, layout_path = self.add_help_fixture(repo)
            with self.assertRaisesRegex(SystemExit, "no confirming evidence"):
                compile_controls.compile_controls(
                    schema_path,
                    matrix_path,
                    repo / "ControlCatalog.cpp",
                    help_path,
                    layout_path,
                )

    def test_compile_controls_rejects_editable_field_without_host_evidence(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        with temporary:
            schema_text, matrix_text = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            schema = json.loads(schema_text)
            schema["fields"][0]["hostEvidence"]["studioPlayerVst3"] = False
            schema_path.write_text(json.dumps(schema), encoding="utf-8")
            matrix_path.write_text(matrix_text, encoding="utf-8")
            help_path, layout_path = self.add_help_fixture(repo)
            with self.assertRaisesRegex(SystemExit, "host evidence"):
                compile_controls.compile_controls(
                    schema_path,
                    matrix_path,
                    repo / "ControlCatalog.cpp",
                    help_path,
                    layout_path,
                )

    def test_compile_controls_rejects_missing_help(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        with temporary:
            schema_text, matrix_text = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            schema_path.write_text(schema_text, encoding="utf-8")
            matrix_path.write_text(matrix_text, encoding="utf-8")
            help_path, layout_path = self.add_help_fixture(repo)
            help = json.loads(help_path.read_text(encoding="utf-8"))
            help["fields"] = help["fields"][:1]
            help_path.write_text(json.dumps(help), encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, 'control "Y" has no help'):
                compile_controls.compile_controls(
                    schema_path, matrix_path, repo / "ControlCatalog.cpp",
                    help_path, layout_path
                )

    def test_compile_controls_rejects_missing_help_label(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        with temporary:
            schema_text, matrix_text = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            schema_path.write_text(schema_text, encoding="utf-8")
            matrix_path.write_text(matrix_text, encoding="utf-8")
            help_path, layout_path = self.add_help_fixture(repo)
            help = json.loads(help_path.read_text(encoding="utf-8"))
            del help["fields"][0]["title"]
            help_path.write_text(json.dumps(help), encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, "has no title"):
                compile_controls.compile_controls(
                    schema_path, matrix_path, repo / "ControlCatalog.cpp",
                    help_path, layout_path
                )

    def test_compile_controls_rejects_unknown_help_field(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        with temporary:
            schema_text, matrix_text = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            schema_path.write_text(schema_text, encoding="utf-8")
            matrix_path.write_text(matrix_text, encoding="utf-8")
            help_path, layout_path = self.add_help_fixture(repo)
            help = json.loads(help_path.read_text(encoding="utf-8"))
            help["fields"].append({
                "match": "Unknown",
                "title": "Unknown",
                "summary": "Sets an unknown field.",
                "detail": "The value changes an unknown field.",
            })
            help_path.write_text(json.dumps(help), encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, 'does not match a schema field'):
                compile_controls.compile_controls(
                    schema_path, matrix_path, repo / "ControlCatalog.cpp",
                    help_path, layout_path
                )

    def test_compile_controls_rejects_ambiguous_help(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        with temporary:
            schema_text, matrix_text = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            schema_path.write_text(schema_text, encoding="utf-8")
            matrix_path.write_text(matrix_text, encoding="utf-8")
            help_path, layout_path = self.add_help_fixture(repo)
            help = json.loads(help_path.read_text(encoding="utf-8"))
            help["fields"].append(dict(help["fields"][0]))
            help_path.write_text(json.dumps(help), encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, "ambiguous help descriptions"):
                compile_controls.compile_controls(
                    schema_path, matrix_path, repo / "ControlCatalog.cpp",
                    help_path, layout_path
                )

    def test_compile_controls_rejects_unknown_related_field(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        with temporary:
            schema_text, matrix_text = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            schema_path.write_text(schema_text, encoding="utf-8")
            matrix_path.write_text(matrix_text, encoding="utf-8")
            help_path, layout_path = self.add_help_fixture(repo)
            help = json.loads(help_path.read_text(encoding="utf-8"))
            help["fields"][0]["related"] = ["Unknown"]
            help_path.write_text(json.dumps(help), encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, 'unknown help ID "Unknown"'):
                compile_controls.compile_controls(
                    schema_path, matrix_path, repo / "ControlCatalog.cpp",
                    help_path, layout_path
                )

    def test_missing_proof_keeps_field_read_only(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        (evidence.parent / "host-vst3.json").unlink()
        with temporary:
            schema_text, _ = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            field = json.loads(schema_text)["fields"][0]
            self.assertEqual(field["editability"], "read-only")
            self.assertFalse(field["hostEvidence"]["studioPlayerVst3"])

    def test_failed_proof_keeps_field_read_only(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        (evidence.parent / "host-vst3.json").write_text(
            json.dumps({
                "fields": [{
                    "field": "Source 1 Level",
                    "pass": False,
                    "checks": {
                        "readback": True,
                        "clamp": True,
                        "render": False,
                    },
                }],
            }),
            encoding="utf-8",
        )
        with temporary:
            schema_text, _ = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            field = json.loads(schema_text)["fields"][0]
            self.assertEqual(field["editability"], "read-only")

    def level_editability(self, records):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        (evidence.parent / "host-vst3.json").write_text(
            json.dumps({"fields": records}), encoding="utf-8"
        )
        with temporary:
            schema_text, _ = compile_schema.generate(
                schema_path, matrix_path, field_values_path, evidence.parent, repo
            )
            return json.loads(schema_text)["fields"][0]["editability"]

    def test_inherited_render_needs_a_passing_direct_render(self):
        inherited = proof_record(
            "Source 1 Level",
            renderProof="inherited",
            renderSource="Source 2 Level",
        )
        self.assertEqual(
            self.level_editability([inherited, proof_record("Source 2 Level")]),
            "editable",
        )
        # A later run of the template failed the direct field, so the old inherited pass is stale.
        self.assertEqual(
            self.level_editability([
                inherited,
                proof_record("Source 2 Level", passed=False),
            ]),
            "read-only",
        )
        self.assertEqual(self.level_editability([inherited]), "read-only")

    def test_proof_of_another_range_keeps_field_read_only(self):
        self.assertEqual(
            self.level_editability([proof_record("Source 1 Level", maximum="0.5")]),
            "read-only",
        )
        self.assertEqual(
            self.level_editability([proof_record("Source 1 Level", minimum="-1.0")]),
            "read-only",
        )

    def test_export_range_mismatch_fails(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        values = json.loads(field_values_path.read_text(encoding="utf-8"))
        values["fields"][0]["rawMin"] = 0.6
        field_values_path.write_text(json.dumps(values), encoding="utf-8")
        with temporary:
            with self.assertRaisesRegex(SystemExit, "mismatch"):
                compile_schema.generate(
                    schema_path,
                    matrix_path,
                    field_values_path,
                    evidence.parent,
                    repo,
                )

    def test_export_display_mismatch_fails(self):
        temporary, repo, schema_path, matrix_path, field_values_path, evidence = self.make_fixture_set()
        record_path = evidence / "confirmed.json"
        record = json.loads(record_path.read_text(encoding="utf-8"))
        record["facts"][0]["displayValues"][0]["unit"] = "Hz"
        record_path.write_text(json.dumps(record), encoding="utf-8")
        with temporary:
            with self.assertRaisesRegex(SystemExit, "display unit mismatch"):
                compile_schema.generate(
                    schema_path,
                    matrix_path,
                    field_values_path,
                    evidence.parent,
                    repo,
                )


if __name__ == "__main__":
    unittest.main()
