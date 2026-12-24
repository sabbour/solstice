#!/usr/bin/env python3
"""Generate the preset format 2.0.11 schema and control matrix from confirmed evidence."""

import argparse
import hashlib
import json
import re
from pathlib import Path


SECTION = re.compile(r"^## (.+)$")
COUNT = re.compile(r"^Parameters: (\d+)$")
ROW = re.compile(r"^\| `([^`]+)` \| `([^`]+)` \|")
RAW_TOLERANCE = 1e-6


def file_hash(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def load_evidence(repo, evidence_root, fields):
    confirmed_fields = {}
    confirmed_facts = {}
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
            fixture_paths = {
                fixture["path"] for fixture in fact.get("fixtures", [])
            }
            for pair in fact.get("saveBack", []):
                for key in ("loaded", "export", "reference"):
                    path = pair.get(key)
                    if path and path not in fixture_paths:
                        raise SystemExit(
                            f"{record_path}: save-back {key} {path} "
                            "is absent from fixtures"
                        )
            field_id = fact["fieldId"]
            if field_id == "root.uuid":
                continue
            if field_id not in fields:
                raise SystemExit(
                    f"{record_path}: confirmed field {field_id!r} is absent from the schema"
                )
            fact_value = fields[field_id]
            property_name = {
                "range": "float",
                "enum": "enum",
                "boolean": "bool",
            }.get(fact.get("property"))
            if property_name and property_name != fact_value["type"]:
                raise SystemExit(
                    f"{record_path}: type mismatch for field {field_id!r}"
                )
            if "rawMin" in fact and float(fact["rawMin"]) != fact_value["rawMin"]:
                raise SystemExit(
                    f"{record_path}: range mismatch for field {field_id!r}"
                )
            if "rawMax" in fact and float(fact["rawMax"]) != fact_value["rawMax"]:
                raise SystemExit(
                    f"{record_path}: range mismatch for field {field_id!r}"
                )
            for change in fact.get("changes", []):
                for span in change["changedSpans"]:
                    if span["span"] != f"PARAM.{field_id}.value":
                        continue
                    raw = float(span["after"]["raw"])
                    if fact_value["rawMin"] is not None and (
                        raw < fact_value["rawMin"]
                        or raw > fact_value["rawMax"]
                    ):
                        raise SystemExit(
                            f"{record_path}: export value is outside the facts "
                            f"for field {field_id!r}"
                        )
            for display in fact.get("displayValues", []):
                if display.get("unit") != fact_value.get("unit"):
                    raise SystemExit(
                        f"{record_path}: display unit mismatch for field "
                        f"{field_id!r}"
                    )
                if "label" in display and display["label"] not in (
                    fact_value.get("enum") or []
                ):
                    raise SystemExit(
                        f"{record_path}: display label mismatch for field "
                        f"{field_id!r}"
                    )
            confirmed_fields.setdefault(field_id, set()).update(
                fixture["path"] for fixture in fact.get("fixtures", [])
            )
            confirmed_facts.setdefault(field_id, []).append(fact)
    return confirmed_fields, confirmed_facts


def display_transform(field_id, field):
    display = field["display"]
    if field["type"] in ("enum", "bool"):
        return {"formula": "choice", "parameters": {}}, ""
    if display is None:
        # A field without a known display formula shows its raw token.
        return {"formula": "raw", "parameters": {}}, field.get("unit") or ""
    if ("slider-to-gain curve" in display
        or "same slider curve as Source Level" in display):
        multiplier = 10.0 ** 0.3 if field_id == "Preset Level" else 1.0
        return {
            "formula": "gainDb",
            "parameters": {
                "curveExponent": 0.6,
                "gainMultiplier": multiplier,
            },
        }, "dB"
    if "semitones = clamp" in display:
        return {
            "formula": "clampedLinear",
            "parameters": {"scale": 48.0, "minimum": -48.0, "maximum": 48.0},
        }, ""
    if "cents = sign(v)" in display:
        return {"formula": "cubic", "parameters": {"scale": 99.0}}, ""
    if "round(v*100)" in display:
        return {"formula": "linear", "parameters": {"scale": 100.0}}, "%"
    if display == "percent":
        return {"formula": "linear", "parameters": {"scale": 100.0}}, "%"
    if "Hz = 20 * 750^v" in display:
        return {
            "formula": "exponential",
            "parameters": {"scale": 20.0, "base": 750.0},
        }, "Hz"
    if "Hz = 10 * 1500^v" in display:
        return {
            "formula": "exponential",
            "parameters": {"scale": 10.0, "base": 1500.0},
        }, "Hz"
    if "seconds = 0.005 + 31.995*v^2" in display:
        return {
            "formula": "square",
            "parameters": {"offset": 0.005, "scale": 31.995},
        }, "s"
    if "seconds = 0.0001 + 1.9999*v^2" in display:
        return {
            "formula": "square",
            "parameters": {"offset": 0.0001, "scale": 1.9999},
        }, "s"
    if "seconds = 0.0001 + 31.9999*v^2" in display:
        return {
            "formula": "square",
            "parameters": {"offset": 0.0001, "scale": 31.9999},
        }, "s"
    if "seconds = 0.0001 + 4.9999*v" in display:
        return {
            "formula": "linear",
            "parameters": {"offset": 0.0001, "scale": 4.9999},
        }, "s"
    if "seconds = 10*v^3" in display:
        return {"formula": "cubic", "parameters": {"scale": 10.0}}, "s"
    if "Hz = 1 + 99*v" in display:
        return {
            "formula": "linear",
            "parameters": {"offset": 1.0, "scale": 99.0},
        }, "Hz"
    if "multiple = 0.1 + 15.9*v" in display:
        return {
            "formula": "linear",
            "parameters": {"offset": 0.1, "scale": 15.9},
        }, "x"
    if "semitones = 24*v" in display:
        return {"formula": "linear", "parameters": {"scale": 24.0}}, "st"
    if "speed = 4*v - 2" in display:
        return {
            "formula": "linear",
            "parameters": {"offset": -2.0, "scale": 4.0},
        }, ""
    if "forward = round(100*v)" in display:
        return {"formula": "linear", "parameters": {"scale": 100.0}}, ""
    if "Hz = 40*v" in display:
        return {"formula": "linear", "parameters": {"scale": 40.0}}, "Hz"
    if "steps = floor(v^2*253 + 2)" in display:
        return {
            "formula": "square",
            "parameters": {"offset": 2.0, "scale": 253.0},
        }, "steps"
    if "voices = round(v*9 + 1)" in display:
        return {
            "formula": "linear",
            "parameters": {"offset": 1.0, "scale": 9.0},
        }, ""
    if display in ("integer text, no suffix", "signed integer with \"+\" for positive values and suffix \" Oct\"",
                   "integer + \" Voices\""):
        return {"formula": "raw", "parameters": {}}, (
            "Oct" if field_id == "Octave Shift"
            else "Voices" if field_id == "Voice Count"
            else ""
        )
    return {"formula": "raw", "parameters": {}}, field.get("unit") or ""


def field_dependencies(field):
    return [
        {"fieldId": dependency, "raw": "0.0"}
        for dependency in field.get("dependsOn", [])
    ]


def proof_passed(field_proof):
    checks = field_proof.get("checks", {})
    return (
        field_proof.get("pass") is True
        and checks.get("readback") is True
        and checks.get("clamp") is True
        and checks.get("render") is True
    )


def written_values(field_proof, prefix):
    values = set()
    for value in field_proof.get("values", []):
        if value.get("check", "").startswith(prefix):
            try:
                values.add(float(value["written"]))
            except (KeyError, ValueError):
                pass
    return values


def proof_matches_facts(field_proof, field_value):
    """Returns True when the proof wrote the range or choices of the current facts."""
    if field_value["enum"] is not None:
        choices = {float(index) for index in range(len(field_value["enum"]))}
        return written_values(field_proof, "choice ") == choices
    if field_value["rawMin"] is None or field_value["rawMax"] is None:
        return False
    return (
        written_values(field_proof, "minimum") == {float(field_value["rawMin"])}
        and written_values(field_proof, "maximum") == {float(field_value["rawMax"])}
    )


def vst3_proven(field_id, field_value, proof):
    field_proof = proof.get(field_id, {})
    if not proof_passed(field_proof) or not proof_matches_facts(field_proof, field_value):
        return False
    # An inherited render result counts only while the direct render of the template still passes.
    if field_proof.get("renderProof") == "inherited":
        return proof_passed(proof.get(field_proof.get("renderSource"), {}))
    return True


def same_raw(actual, expected):
    return (
        abs(actual - expected)
        <= RAW_TOLERANCE * max(1.0, abs(actual), abs(expected))
    )


def bytes_without_root_uuid(path):
    data = path.read_bytes()
    root = data.find(b"<EQUATOR_PRESET ")
    if root < 0:
        raise SystemExit(f"{path}: preset root is missing")
    marker = data.find(b'uuid="', root)
    if marker < 0:
        raise SystemExit(f"{path}: root uuid is missing")
    start = marker + len(b'uuid="')
    end = data.find(b'"', start)
    if end < 0:
        raise SystemExit(f"{path}: root uuid is unterminated")
    return data[:start] + data[end:]


def param_value(path, field_id):
    marker = (
        b'<PARAM id="' + field_id.encode("utf-8") + b'" value="'
    )
    data = path.read_bytes()
    start = data.find(marker)
    if start < 0 or data.find(marker, start + len(marker)) >= 0:
        return None
    start += len(marker)
    end = data.find(b'"', start)
    if end < 0:
        return None
    try:
        return float(data[start:end].decode("utf-8"))
    except (UnicodeDecodeError, ValueError):
        return None


def save_back_matches(repo, pair, field_id, written):
    loaded = repo / pair.get("loaded", "")
    export = repo / pair.get("export", "")
    if not loaded.is_file() or not export.is_file():
        return False
    return (
        bytes_without_root_uuid(loaded) == bytes_without_root_uuid(export)
        and param_value(loaded, field_id) == written
        and param_value(export, field_id) == written
    )


def export_keeps_maximum(repo, fact, field_id, maximum):
    for change in fact.get("changes", []):
        for span in change.get("changedSpans", []):
            if span.get("span") != f"PARAM.{field_id}.value":
                continue
            try:
                if (
                    float(span["after"]["raw"]) == maximum
                    and param_value(repo / change["export"], field_id) == maximum
                ):
                    return True
            except (KeyError, ValueError, TypeError):
                return False
    return False


def studio_player_uses_scale(field_id, scale, proof, minimum, maximum):
    values = proof.get(field_id, {}).get("values", [])
    if not values:
        return False
    try:
        minimum_proven = any(
            value.get("check") == "minimum"
            and float(value["written"]) == minimum
            for value in values
        )
        maximum_proven = any(
            value.get("check") == "maximum"
            and float(value["written"]) == maximum
            for value in values
        )
        interior_proven = any(
            value.get("check", "").startswith("interior")
            and minimum < float(value["written"]) < maximum
            for value in values
        )
        return minimum_proven and maximum_proven and interior_proven and all(
            same_raw(
                float(value["read"]),
                float(value["written"]) * scale,
            )
            for value in values
        )
    except (KeyError, ValueError, TypeError):
        return False


def studio_player_modulation_destination(field_id, scale, proof):
    route = proof.get(field_id, {}).get("modulationReadback")
    if not isinstance(route, dict):
        return None
    try:
        destination = route["destination"]
        if (
            not isinstance(destination, str)
            or not destination
            or not route.get("readbackText")
            or not same_raw(
                float(route["readField"]),
                float(route["writtenField"]) * scale,
            )
            or not same_raw(
                float(route["readWeight"]),
                float(route["writtenWeight"]) * scale,
            )
        ):
            return None
    except (KeyError, ValueError, TypeError):
        return None
    return destination


def equator2_proven(field_id, field_value, proof, facts, repo):
    minimum = float(field_value["rawMin"])
    maximum = float(field_value["rawMax"])
    for fact in facts:
        save_back = fact.get("saveBack", [])
        written = set()
        complete = bool(save_back)
        for pair in save_back:
            value = None
            try:
                value = float(pair["written"][field_id])
                written.add(value)
            except (KeyError, TypeError, ValueError):
                complete = False
            if (
                value is None
                or not save_back_matches(repo, pair, field_id, value)
            ):
                complete = False
        interior = any(value > minimum and value < maximum for value in written)
        if not complete or not {minimum, maximum}.issubset(written) or not interior:
            continue
        if not export_keeps_maximum(repo, fact, field_id, maximum):
            continue
        note = field_value.get("studioPlayerNote")
        if not isinstance(note, str) or not note:
            raise SystemExit(
                f"Equator2-proven field {field_id!r} has no studioPlayerNote"
            )
        scale = field_value.get("studioPlayerReadScale")
        if not isinstance(scale, (int, float)):
            return False
        route_proof = proof.get(field_id, {}).get("modulationReadback")
        route_valid = (
            route_proof is None
            or studio_player_modulation_destination(
                field_id, float(scale), proof
            ) is not None
        )
        return (
            studio_player_uses_scale(
                field_id,
                float(scale),
                proof,
                minimum,
                maximum,
            )
            and route_valid
        )
    return False


def apply_field(field, field_value, proof, confirmed_fields, confirmed_facts, repo):
    field_id = field["id"]
    transform, unit = display_transform(field_id, field_value)
    structural = (
        "Sampler" in field_id
        or "Granular" in field_id
        or re.fullmatch(r"Source [1-6] Type", field_id)
        or re.fullmatch(r"Effect [0-9]+ Type", field_id)
        or field_id in ("Filter Routing Type", "Effect Routing Type")
    )
    vst3 = vst3_proven(field_id, field_value, proof)
    equator2 = (
        field_value["type"] not in ("enum", "bool")
        and field_value["rawMin"] is not None
        and field_value["rawMax"] is not None
        and equator2_proven(
            field_id,
            field_value,
            proof,
            confirmed_facts.get(field_id, []),
            repo,
        )
    )
    edit_proof = (
        "equator2-save-back" if equator2
        else "studio-player-vst3" if vst3
        else None
    )
    editable = (
        field_value["type"] is not None
        and ((field_value["rawMin"] is not None
              and field_value["rawMax"] is not None)
             or field_value["enum"] is not None)
        and not structural
        and edit_proof is not None
    )
    field["editProof"] = edit_proof
    if "studioPlayerNote" in field_value:
        field["studioPlayerNote"] = field_value["studioPlayerNote"]
    else:
        field.pop("studioPlayerNote", None)
    if "studioPlayerReadScale" in field_value:
        field["studioPlayerReadScale"] = float(
            field_value["studioPlayerReadScale"]
        )
    else:
        field.pop("studioPlayerReadScale", None)
    destination = (
        studio_player_modulation_destination(
            field_id,
            field["studioPlayerReadScale"],
            proof,
        )
        if equator2
        else None
    )
    if destination is not None:
        field["studioPlayerModulationDestination"] = destination
    else:
        field.pop("studioPlayerModulationDestination", None)
    field["owned"] = editable
    field["writer"] = "replace-param-value" if editable else None
    field["editability"] = "editable" if editable else "read-only"
    field["default"] = (
        str(field_value["default"])
        if field_value["default"] is not None
        else None
    )
    field["evidence"] = (
        ["test-data/equator2-2.0.11/evidence/host-vst3.json"]
        if edit_proof
        else []
    )
    if field_id in confirmed_fields:
        field["evidence"].extend(sorted(confirmed_fields[field_id]))
    step = field_value.get("step")
    if not step:
        field.pop("step", None)
    else:
        field["step"] = float(step)
    field["displayTransform"] = transform
    if unit:
        field["unit"] = unit
    else:
        field.pop("unit", None)

    field["kind"] = {
        "float": "float",
        "int": "integer",
        "enum": "enum",
        "bool": "boolean",
    }.get(field_value["type"], "observed-decimal")
    if field_value["type"] == "enum" or field_value["type"] == "bool":
        field["range"] = None
        field.pop("rangeTokens", None)
        field["enum"] = [
            {"raw": str(float(index)), "label": label}
            for index, label in enumerate(field_value["enum"] or [])
        ]
    else:
        field["enum"] = None
        if (field_value["rawMin"] is not None
            and field_value["rawMax"] is not None):
            field["range"] = {
                "rawMin": float(field_value["rawMin"]),
                "rawMax": float(field_value["rawMax"]),
            }
            field["rangeTokens"] = {
                "rawMin": str(float(field_value["rawMin"])),
                "rawMax": str(float(field_value["rawMax"])),
            }
        else:
            field["range"] = None
            field.pop("rangeTokens", None)

    field["hostEvidence"] = {
        "equator2": field_id in confirmed_fields,
        "studioPlayerExe": False,
        "studioPlayerVst3": vst3,
    }
    field["dependencies"] = field_dependencies(field_value)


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
        "Studio Player VST3 readback and Equator2 save-back control editability. Slice G checks Studio Player EXE.",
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


def generate(schema_path, matrix_path, field_values_path, evidence_root, repo):
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    matrix_text = matrix_path.read_text(encoding="utf-8")
    fields = {field["id"]: field for field in schema["fields"]}
    if len(fields) != len(schema["fields"]):
        raise SystemExit("schema contains a duplicate field ID")

    values_record = json.loads(field_values_path.read_text(encoding="utf-8"))
    field_values = {
        value["id"]: value
        for value in values_record.get("fields", [])
    }
    if len(field_values) != len(values_record.get("fields", [])):
        raise SystemExit("field values contain a duplicate field ID")
    if set(field_values) != set(fields):
        raise SystemExit("field values and schema IDs differ")
    fixture_values = {
        field_id: raw
        for _, rows in parse_sections(matrix_text)
        for field_id, raw in rows
    }
    if set(fixture_values) != set(fields):
        raise SystemExit("control matrix and schema IDs differ")
    for field_id, raw in fixture_values.items():
        fields[field_id]["rawDefault"] = raw

    confirmed_fields, confirmed_facts = load_evidence(
        repo, evidence_root, field_values
    )
    host_path = evidence_root / "host-vst3.json"
    proof = {}
    if host_path.is_file():
        host_record = json.loads(host_path.read_text(encoding="utf-8"))
        proof = {
            result["field"]: result
            for result in host_record.get("fields", [])
            if result.get("field")
        }
    for field in schema["fields"]:
        apply_field(
            field,
            field_values[field["id"]],
            proof,
            confirmed_fields,
            confirmed_facts,
            repo,
        )

    editable = sum(field["editability"] == "editable" for field in schema["fields"])
    schema["implementationState"]["editableFields"] = editable
    schema["implementationState"]["readOnlyFields"] = len(schema["fields"]) - editable
    schema["implementationState"]["outOfScopeFields"] = 0

    schema_text = json.dumps(schema, indent=2, ensure_ascii=False) + "\n"
    matrix_text = update_matrix(matrix_text, schema)
    return schema_text, matrix_text


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--schema", type=Path, required=True)
    parser.add_argument("--matrix", type=Path, required=True)
    parser.add_argument("--field-values", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--repo", type=Path)
    parser.add_argument("--check", action="store_true")
    arguments = parser.parse_args()
    repo = arguments.repo or arguments.schema.resolve().parents[1]

    schema_text, matrix_text = generate(
        arguments.schema,
        arguments.matrix,
        arguments.field_values,
        arguments.evidence,
        repo,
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
