#!/usr/bin/env python3
"""Generate the 2.0.11 schema and control matrix from confirmed evidence."""

import argparse
import copy
import hashlib
import json
import re
from pathlib import Path


SECTION = re.compile(r"^## (.+)$")
COUNT = re.compile(r"^Parameters: (\d+)$")
ROW = re.compile(r"^\| `([^`]+)` \| `([^`]+)` \|")


def file_hash(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def load_evidence(repo, evidence_root, fields):
    facts = {}
    records = sorted(evidence_root.rglob("confirmed.json"))
    if not records:
        raise SystemExit(f"no confirmed.json files found under {evidence_root}")
    for record_path in records:
        record = json.loads(record_path.read_text(encoding="utf-8"))
        for fact in record.get("facts", []):
            for fixture in fact.get("fixtures", []):
                path = repo / fixture["path"]
                if not path.is_file():
                    raise SystemExit(
                        f"{record_path}: missing export {fixture['path']}"
                    )
                actual = file_hash(path)
                if actual != fixture["sha256"]:
                    raise SystemExit(
                        f"{record_path}: SHA-256 mismatch for {fixture['path']}: "
                        f"expected {fixture['sha256']}, got {actual}"
                    )
            for change in fact.get("changes", []):
                export = repo / change["export"]
                if not export.is_file():
                    raise SystemExit(
                        f"{record_path}: missing changed export {change['export']}"
                    )
                paths = {fixture["path"] for fixture in fact.get("fixtures", [])}
                if change["export"] not in paths:
                    raise SystemExit(
                        f"{record_path}: changed export {change['export']} "
                        "is absent from fixtures"
                    )
            field_id = fact["fieldId"]
            if field_id == "root.uuid":
                continue
            if field_id not in fields:
                raise SystemExit(
                    f"{record_path}: confirmed field {field_id!r} is absent from the schema"
                )
            if field_id in facts and fact["property"] != facts[field_id]["property"]:
                raise SystemExit(
                    f"{record_path}: field {field_id!r} has conflicting facts"
                )
            facts[field_id] = fact
    return facts


def display_transform(field_id):
    if field_id.endswith(" Enabled"):
        return {"formula": "choice", "parameters": {}}, ""
    if field_id.startswith("Source ") and field_id.endswith(" Level"):
        return {
            "formula": "gainDb",
            "parameters": {"curveExponent": 0.6, "gainMultiplier": 1.0},
        }, "dB"
    if field_id.endswith(" Coarse"):
        return {
            "formula": "clampedLinear",
            "parameters": {"scale": 48.0, "minimum": -48.0, "maximum": 48.0},
        }, "semitones"
    if field_id.endswith(" Fine"):
        return {"formula": "cubic", "parameters": {"scale": 99.0}}, "cents"
    if field_id.endswith(" Pan"):
        return {"formula": "linear", "parameters": {"scale": 100.0}}, "%"
    if field_id.endswith(" Cutoff"):
        return {
            "formula": "exponential",
            "parameters": {"scale": 20.0, "base": 750.0},
        }, "Hz"
    if field_id.endswith(" Sustain"):
        return {"formula": "linear", "parameters": {"scale": 100.0}}, "%"
    if field_id.endswith(" Release"):
        return {
            "formula": "square",
            "parameters": {"offset": 0.005, "scale": 31.995},
        }, "s"
    if field_id.endswith(" Frequency"):
        return {"formula": "linear", "parameters": {"scale": 40.0}}, "Hz"
    if field_id.endswith(" Wave Shape") or field_id.endswith(" Type"):
        return {"formula": "choice", "parameters": {}}, ""
    if field_id.endswith(" Attack") or field_id.endswith(" Decay"):
        return {"formula": "raw", "parameters": {}}, ""
    raise SystemExit(f"no display transform is defined for confirmed field {field_id!r}")


def field_dependencies(field_id):
    if field_id == "LFO 1 Frequency":
        return [{"fieldId": "LFO 1 BPM Sync Enabled", "raw": "0.0"}]
    return []


def step_for(field_id, fact):
    if fact["property"] in ("enum", "boolean") or field_id.endswith(" Enabled"):
        return 1.0
    if field_id.endswith(" Coarse"):
        return 1.0 / 48.0
    return None


def apply_fact(field, fact, vst3_paths):
    equator2 = "equator2" in fact.get("hosts", [])
    vst3 = bool(fact.get("changes"))
    for change in fact.get("changes", []):
        target = next(
            span for span in change["changedSpans"]
            if span["span"] == f"PARAM.{field['id']}.value"
        )
        result = vst3_paths.get(change["export"])
        vst3 = vst3 and result is not None
        vst3 = vst3 and result.get("field") == field["id"]
        vst3 = vst3 and result.get("value") == target["after"]["raw"]
    editable = equator2 and vst3
    field["owned"] = editable
    field["writer"] = "replace-param-value" if editable else None
    field["editability"] = (
        "editable" if editable else "read-only"
    )
    field["rawDefault"] = fact["default"]
    field["evidence"] = list(
        dict.fromkeys(fixture["path"] for fixture in fact["fixtures"])
    )
    step = step_for(field["id"], fact)
    if step is None:
        field.pop("step", None)
    else:
        field["step"] = step
    field["displayTransform"], field["unit"] = display_transform(field["id"])

    if fact["property"] == "range":
        field["kind"] = "float"
        field["range"] = {
            "rawMin": float(fact["rawMin"]),
            "rawMax": float(fact["rawMax"]),
        }
        field["rangeTokens"] = {
            "rawMin": fact["rawMin"],
            "rawMax": fact["rawMax"],
        }
        field["enum"] = None
    elif fact["property"] == "enum":
        field["kind"] = "enum"
        field["range"] = None
        field.pop("rangeTokens", None)
        field["enum"] = copy.deepcopy(fact["enum"])
    elif fact["property"] == "boolean":
        field["kind"] = "boolean"
        field["range"] = None
        field.pop("rangeTokens", None)
        field["enum"] = [
            {"raw": fact["observed"]["off"], "label": "Off"},
            {"raw": fact["observed"]["on"], "label": "On"},
        ]
    else:
        raise SystemExit(
            f"field {field['id']!r} has unsupported property {fact['property']!r}"
        )

    field["hostEvidence"] = {
        "equator2": equator2,
        "studioPlayerExe": False,
        "studioPlayerVst3": vst3,
    }
    field["dependencies"] = field_dependencies(field["id"])


def parse_sections(matrix_text):
    sections = []
    section = None
    rows = []
    for line in matrix_text.splitlines():
        heading = SECTION.match(line)
        if heading:
            if section and section != "Structural controls":
                sections.append((section, rows))
            section = heading.group(1)
            rows = []
            continue
        if section and section != "Structural controls":
            match = ROW.match(line)
            if match:
                rows.append(match.groups())
    if section and section != "Structural controls":
        sections.append((section, rows))
    return sections


def update_matrix(matrix_text, schema):
    start = matrix_text.index("**Observed numeric parameters:")
    prefix = matrix_text[:start]
    sections = parse_sections(matrix_text)
    fields = {field["id"]: field for field in schema["fields"]}
    output = [
        prefix.rstrip(),
        "",
        f"**Observed numeric parameters:** {schema['paramCount']}",
        "",
        "The generator keeps confirmed scalar fields editable. Other scalar fields stay read-only.",
        "Equator2 rewrites the Amp Envelope Decay token when Attack changes. Solstice changes only the Attack span.",
        "Studio Player VST3 readback controls editability. Slice G checks Studio Player EXE.",
    ]
    for section, old_rows in sections:
        output.extend(["", f"## {section}", "", f"Parameters: {len(old_rows)}", ""])
        output.extend([
            "| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |",
            "| --- | --- | --- | --- | --- | --- | --- | --- |",
        ])
        for field_id, raw in old_rows:
            field = fields[field_id]
            fact = ""
            step = ""
            if field["range"]:
                fact = (
                    f"{field['rangeTokens']['rawMin']} to "
                    f"{field['rangeTokens']['rawMax']}"
                )
            elif field["enum"]:
                fact = ", ".join(
                    f"{index}: {choice['label']}"
                    for index, choice in enumerate(field["enum"])
                )
            if field.get("step") is not None:
                step = "1/48" if field["step"] == 1.0 / 48.0 else str(field["step"])
            display = (
                field["displayTransform"]["formula"]
                if field.get("displayTransform")
                else ""
            )
            output.append(
                f"| `{field_id}` | `{raw}` | `{field['editability']}` | "
                f"`{field['kind']}` | {fact} | {step} | "
                f"{field.get('unit', '')} | {display} |"
            )

    structural = matrix_text[matrix_text.index("## Structural controls") :]
    output.extend(["", structural.rstrip(), ""])
    return "\n".join(output)


def generate(schema_path, matrix_path, evidence_root, repo):
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    fields = {field["id"]: field for field in schema["fields"]}
    if len(fields) != len(schema["fields"]):
        raise SystemExit("schema contains a duplicate field ID")

    facts = load_evidence(repo, evidence_root, fields)
    host_path = evidence_root / "host-vst3.json"
    vst3_paths = {}
    if host_path.is_file():
        host_record = json.loads(host_path.read_text(encoding="utf-8"))
        for result in host_record.get("hostResults", []):
            if result.get("pass") is not True:
                continue
            vst3_paths[result["export"]] = result
    else:
        host_record = {"hostResults": []}
    baseline_evidence = schema["sourceEvidence"]["path"]
    for field in schema["fields"]:
        if field["id"] in facts:
            apply_fact(field, facts[field["id"]], vst3_paths)
            continue
        field["kind"] = "observed-decimal"
        field["range"] = None
        field.pop("rangeTokens", None)
        field["enum"] = None
        field.pop("step", None)
        field.pop("unit", None)
        field["displayTransform"] = None
        field["dependencies"] = []
        field["editability"] = "read-only"
        field["writer"] = None
        field["owned"] = False
        field["evidence"] = [baseline_evidence]
        field["hostEvidence"] = {
            "equator2": False,
            "studioPlayerExe": False,
            "studioPlayerVst3": False,
        }

    editable = sum(field["editability"] == "editable" for field in schema["fields"])
    schema["implementationState"]["editableFields"] = editable
    schema["implementationState"]["readOnlyFields"] = len(schema["fields"]) - editable
    schema["implementationState"]["outOfScopeFields"] = 0

    schema_text = json.dumps(schema, indent=2, ensure_ascii=False) + "\n"
    matrix_text = update_matrix(matrix_path.read_text(encoding="utf-8"), schema)
    return schema_text, matrix_text


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--schema", type=Path, required=True)
    parser.add_argument("--matrix", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--repo", type=Path)
    parser.add_argument("--check", action="store_true")
    arguments = parser.parse_args()
    repo = arguments.repo or arguments.schema.resolve().parents[1]

    schema_text, matrix_text = generate(
        arguments.schema, arguments.matrix, arguments.evidence, repo
    )
    if arguments.check:
        if arguments.schema.read_text(encoding="utf-8") != schema_text:
            raise SystemExit(
                "schema is stale; run tools/schema/compile_schema.py"
            )
        if arguments.matrix.read_text(encoding="utf-8") != matrix_text:
            raise SystemExit(
                "control matrix is stale; run tools/schema/compile_schema.py"
            )
        return
    arguments.schema.write_text(schema_text, encoding="utf-8", newline="\n")
    arguments.matrix.write_text(matrix_text, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
