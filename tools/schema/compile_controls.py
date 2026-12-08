#!/usr/bin/env python3
"""Generate the UI control catalog from the schema and control matrix."""

import argparse
import fnmatch
import json
import re
from pathlib import Path


TOGGLE_SUFFIXES = ("Enabled", "Mute", "Solo", "Bypass")
# Keep specific suffixes such as "Repeat Type" and "Quantise Resolution" before short rules such as "Type".
# These stepper ranges contain fixture values. They are not known ranges until #6 adds evidence.
STEP_RULES = (
    ("Repeat Type", 0.0, 7.0),
    ("Wave Shape", 0.0, 15.0),
    ("Quantise Resolution", 0.0, 127.0),
    ("Type", 0.0, 127.0),
    ("Mode", 0.0, 31.0),
    ("Polarity", 0.0, 1.0),
    ("Voice Count", 1.0, 128.0),
    ("Octave Shift", -5.0, 5.0),
    ("Transpose", -48.0, 48.0),
    ("Coarse", -48.0, 48.0),
    ("Trigger", 0.0, 7.0),
    ("Ring Mod Source", 0.0, 7.0),
    ("FM Modulator 1", 0.0, 7.0),
    ("FM Modulator 2", 0.0, 7.0),
)
ADVANCED_TOKENS = (
    "Attack Slope",
    "Decay Slope",
    "Release Slope",
    "Pluck Off",
    "Comb ",
    "Waveshaper",
    "Keytracking",
    "Mapping Coef",
    "Tone ",
    "Filter Drive",
    "FM Modulator",
    "FM Source Amount",
    "Ring Mod Source",
    "Ring Mod Amount",
    "Effect Routing Feedback",
    "Modulation Legacy",
    "Flip Flop",
)
# Equator2 shows no control for these fields. Solstice keeps their bytes and shows no control either.
HIDDEN_IDS = ("Ring Mod Enabled",)
BIPOLAR_SUFFIXES = ("Pan", "Fine", "Fine Tune", "Waveshaper Bias")
EDITABILITY = {
    "editable": "Editable",
    "read-only": "ReadOnly",
    "out-of-scope": "OutOfScope",
}

SECTION = re.compile(r"^## (.+)$")
COUNT = re.compile(r"^Parameters: (\d+)$")
ROW = re.compile(r"^\| `([^`]+)` \| `([^`]+)` \|")


def parse_matrix(path):
    sections = []
    section = None
    expected_count = None
    rows = []

    def finish_section():
        if section is None:
            return
        if expected_count is None:
            raise SystemExit(f'matrix section "{section}" has no parameter count')
        if len(rows) != expected_count:
            raise SystemExit(
                f'matrix section "{section}" declares {expected_count} fields but has {len(rows)} rows'
            )
        sections.append((section, tuple(rows)))

    # The ID prefix does not always give the section. "Effect Routing Type" belongs to Global.
    for line in path.read_text(encoding="utf-8").splitlines():
        heading = SECTION.match(line)
        if heading:
            finish_section()
            section = heading.group(1)
            expected_count = None
            rows = []
            if section == "Structural controls":
                section = None
            continue
        if section is None:
            continue
        count = COUNT.match(line)
        if count:
            expected_count = int(count.group(1))
            continue
        row = ROW.match(line)
        if row:
            rows.append(row.groups())

    finish_section()
    return sections


def validate(schema, sections):
    fields = schema.get("fields")
    if not isinstance(fields, list):
        raise SystemExit("schema has no fields list")

    schema_fields = {field["id"]: field["rawDefault"] for field in fields}
    if len(schema_fields) != len(fields):
        raise SystemExit("schema contains a duplicate field ID")

    matrix_fields = {}
    total = 0
    for section, rows in sections:
        for schema_id, raw in rows:
            if schema_id in matrix_fields:
                raise SystemExit(f'matrix contains duplicate ID "{schema_id}"')
            matrix_fields[schema_id] = raw
            total += 1
    if total != len(fields):
        raise SystemExit(
            f"matrix contains {total} fields but the schema contains {len(fields)} fields"
        )

    for schema_id, raw in schema_fields.items():
        if schema_id not in matrix_fields:
            raise SystemExit(f'matrix is missing schema ID "{schema_id}"')
        if matrix_fields[schema_id] != raw:
            raise SystemExit(
                f'raw value mismatch for "{schema_id}": matrix has '
                f'{matrix_fields[schema_id]!r}, schema has {raw!r}'
            )
    for schema_id in matrix_fields:
        if schema_id not in schema_fields:
            raise SystemExit(f'matrix ID "{schema_id}" does not exist in the schema')

    if schema.get("paramCount") != len(fields):
        raise SystemExit(
            f'schema paramCount is {schema.get("paramCount")} but fields contains {len(fields)} entries'
        )
    return matrix_fields


def classify(schema_id):
    # "Trigger Enabled" is a Toggle, so check toggles before stepper suffixes.
    if schema_id == "FMEnabled" or schema_id.endswith(TOGGLE_SUFFIXES):
        return "Toggle", 0.0, 1.0, True
    for suffix, minimum, maximum in STEP_RULES:
        if schema_id == suffix or schema_id.endswith(" " + suffix):
            return "Stepper", minimum, maximum, False
    minimum = -1.0 if schema_id.endswith(BIPOLAR_SUFFIXES) else 0.0
    return "Knob", minimum, 1.0, False


def placement(schema_id):
    if "Sampler" in schema_id or "Granular" in schema_id or schema_id in HIDDEN_IDS:
        return "Hidden"
    if any(token in schema_id for token in ADVANCED_TOKENS):
        return "Advanced"
    return "Primary"


def cpp_string(value):
    return json.dumps(value, ensure_ascii=True)


DISPLAY_ENUM = {
    "raw": "Raw",
    "choice": "Choice",
    "linear": "Linear",
    "clampedLinear": "ClampedLinear",
    "cubic": "Cubic",
    "exponential": "Exponential",
    "square": "Square",
    "gainDb": "GainDb",
}


def load_help(help_path, layout_path, fields):
    help = json.loads(help_path.read_text(encoding="utf-8"))
    descriptions = help.get("fields")
    surfaces = help.get("surfaces")
    if not isinstance(descriptions, list) or not isinstance(surfaces, list):
        raise SystemExit("help descriptions need fields and surfaces lists")

    schema_ids = {field["id"] for field in fields}
    matches_by_id = {schema_id: [] for schema_id in schema_ids}
    for index, description in enumerate(descriptions):
        pattern = description.get("match")
        if not isinstance(pattern, str) or not pattern:
            raise SystemExit(f"help field entry {index} has no match")
        for required in ("title", "summary", "detail"):
            if not isinstance(description.get(required), str) or not description[required].strip():
                raise SystemExit(f'help field "{pattern}" has no {required}')
        matching_ids = [
            schema_id for schema_id in schema_ids
            if fnmatch.fnmatchcase(schema_id, pattern)
        ]
        if not matching_ids:
            raise SystemExit(f'help match "{pattern}" does not match a schema field')
        for schema_id in matching_ids:
            matches_by_id[schema_id].append(description)

    selected = {}
    for schema_id, descriptions_for_id in matches_by_id.items():
        if not descriptions_for_id:
            raise SystemExit(f'control "{schema_id}" has no help description')
        exact = [
            description for description in descriptions_for_id
            if description["match"] == schema_id
        ]
        if exact:
            candidates = exact
        else:
            specificity = max(
                len(description["match"].replace("*", "").replace("?", ""))
                for description in descriptions_for_id
            )
            candidates = [
                description for description in descriptions_for_id
                if len(description["match"].replace("*", "").replace("?", ""))
                == specificity
            ]
        if len(candidates) != 1:
            raise SystemExit(f'control "{schema_id}" has ambiguous help descriptions')
        selected[schema_id] = candidates[0]

    layout = layout_path.read_text(encoding="utf-8")
    if not layout.strip():
        raise SystemExit("editor layout has no captured labels")
    for schema_id, description in selected.items():
        related = description.get("related", [])
        if not isinstance(related, list) or any(
            not isinstance(item, str) for item in related
        ):
            raise SystemExit(f'control "{schema_id}" has invalid related controls')
        for related_id in related:
            if related_id not in schema_ids:
                raise SystemExit(
                    f'control "{schema_id}" references unknown help ID "{related_id}"'
                )
        for effect in ("lowEffect", "highEffect"):
            if effect in description and not isinstance(description[effect], str):
                raise SystemExit(f'control "{schema_id}" has invalid {effect}')

    seen_surfaces = set()
    for index, surface in enumerate(surfaces):
        surface_id = surface.get("id")
        if not isinstance(surface_id, str) or not surface_id:
            raise SystemExit(f"help surface entry {index} has no ID")
        if surface_id in seen_surfaces:
            raise SystemExit(f'duplicate help ID "{surface_id}"')
        if surface_id in schema_ids:
            raise SystemExit(f'help ID "{surface_id}" is used by a schema field')
        seen_surfaces.add(surface_id)
        for required in ("title", "summary", "detail"):
            if not isinstance(surface.get(required), str) or not surface[required].strip():
                raise SystemExit(f'help surface "{surface_id}" has no {required}')
    known_surface_ids = set(seen_surfaces)
    for surface in surfaces:
        related = surface.get("related", [])
        if not isinstance(related, list) or any(
            item not in schema_ids and item not in known_surface_ids
            for item in related
        ):
            raise SystemExit(
                f'help surface "{surface["id"]}" has an unknown related ID'
            )

    return selected, surfaces


def enum_json(field):
    return field.get("enum") or []


def descriptor_range(field, schema_id, fallback):
    choices = enum_json(field)
    if field.get("range"):
        return (
            field["range"]["rawMin"],
            field["range"]["rawMax"],
            True,
            field.get("rangeTokens", {}).get("rawMin", ""),
            field.get("rangeTokens", {}).get("rawMax", ""),
        )
    if choices:
        values = [float(choice["raw"]) for choice in choices]
        return min(values), max(values), True, "", ""
    return fallback[0], fallback[1], fallback[2], "", ""


def display_initializer(field):
    transform = field.get("displayTransform")
    if not transform:
        return "DisplayTransform{}"
    formula = DISPLAY_ENUM.get(transform["formula"])
    if formula is None:
        raise SystemExit(
            f'unknown display formula {transform["formula"]!r} for "{field["id"]}"'
        )
    parameters = transform.get("parameters", {})
    scale = parameters.get("scale", parameters.get("curveExponent", 1.0))
    offset = parameters.get("offset", 0.0)
    base = parameters.get("base", 0.0)
    minimum = parameters.get("minimum", 0.0)
    maximum = parameters.get("maximum", 0.0)
    gain_multiplier = parameters.get("gainMultiplier", 1.0)
    return (
        "{DisplayFormula::"
        + formula
        + f", {scale}, {offset}, {base}, {minimum}, {maximum}, {gain_multiplier}"
        + "}"
    )


def dependency_initializer(field):
    return "{" + ", ".join(
        "{" + cpp_string(dependency["fieldId"])
        + ", " + cpp_string(dependency["raw"]) + "}"
        for dependency in field.get("dependencies", [])
    ) + "}"


def compile_controls(
        schema_path, matrix_path, output_path, help_path, layout_path):
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    sections = parse_matrix(matrix_path)
    matrix_fields = validate(schema, sections)
    help_fields, help_surfaces = load_help(
        help_path, layout_path, schema["fields"])
    section_by_id = {
        schema_id: section
        for section, rows in sections
        for schema_id, _ in rows
    }

    lines = [
        '#include "schema/ControlCatalog.h"',
        "",
        "namespace solstice::ui",
        "{",
        "namespace",
        "{",
        "const std::vector<ControlSpec> catalog =",
        "{",
    ]
    for field in schema["fields"]:
        schema_id = field["id"]
        section = section_by_id[schema_id]
        raw = matrix_fields[schema_id]
        value = float(raw)
        kind, minimum, maximum, range_known = classify(schema_id)
        minimum, maximum, range_known, minimum_text, maximum_text = descriptor_range(
            field, schema_id, (minimum, maximum, range_known)
        )
        range_known = (
            field["editability"] == "editable"
            and bool(field.get("range") or field.get("enum"))
        )
        choices = enum_json(field)
        if field["kind"] == "boolean":
            kind = "Toggle"
        elif field["kind"] == "enum":
            kind = "Stepper"
        if not minimum <= value <= maximum:
            raise SystemExit(
                f'fixture value {raw!r} for "{schema_id}" is outside '
                f"the rule range {minimum} to {maximum}"
            )
        if value < -1.0 or value > 1.0:
            if kind != "Stepper":
                raise SystemExit(
                    f'fixture value {raw!r} for "{schema_id}" outside -1 to 1 requires a Stepper rule'
                )
        prefix = section + " "
        label = schema_id[len(prefix) :] if schema_id.startswith(prefix) else schema_id
        editability = EDITABILITY.get(field["editability"])
        if editability is None:
            raise SystemExit(
                f'unknown schema editability {field["editability"]!r} for "{schema_id}"'
            )
        evidence = field.get("evidence", [])
        if editability == "Editable" and not evidence:
            raise SystemExit(
                f'editable descriptor "{schema_id}" has no confirming evidence'
            )
        if editability == "Editable" and not (
            field.get("range") or field.get("enum")
        ):
            raise SystemExit(
                f'editable descriptor "{schema_id}" has no range or enum'
            )
        host_evidence = field.get("hostEvidence", {})
        edit_proof = field.get("editProof")
        if editability == "Editable" and edit_proof == "studio-player-vst3" and not (
            host_evidence.get("studioPlayerVst3")
        ):
            raise SystemExit(
                f'editable descriptor "{schema_id}" lacks VST3 host evidence'
            )
        if editability == "Editable" and edit_proof not in (
            "studio-player-vst3",
            "equator2-save-back",
        ):
            raise SystemExit(
                f'editable descriptor "{schema_id}" lacks an edit proof'
            )
        choice_text = "{" + ", ".join(
            "{"
            + f"{cpp_string(choice['raw'])}, {cpp_string(choice['label'])}"
            + "}"
            for choice in choices
        ) + "}"
        evidence_text = "{" + ", ".join(cpp_string(path) for path in evidence) + "}"
        lines.append(
            "    {"
            f"{cpp_string(schema_id)}, {cpp_string(section)}, {cpp_string(label)}, "
            f"ControlKind::{kind}, ControlPlacement::{placement(schema_id)}, "
            f"Editability::{editability}, {minimum}, {maximum}, "
            f"{str(range_known).lower()}, {field.get('step') or 0.0}, "
            f"{cpp_string(minimum_text)}, {cpp_string(maximum_text)}, "
            f"{choice_text}, {cpp_string(field.get('unit', ''))}, "
            f"{display_initializer(field)}, {dependency_initializer(field)}, "
            f"{cpp_string(field.get('studioPlayerNote', ''))}, "
            f"{field.get('studioPlayerReadScale', 1.0)}, "
            f"{cpp_string(field.get('studioPlayerModulationDestination', ''))}, "
            f"{evidence_text}, "
            f"{value}, {cpp_string(raw)}"
            "},"
        )
    lines.extend([
        "};",
        "",
        "const std::vector<HelpSpec> help =",
        "{",
    ])
    for field in schema["fields"]:
        description = help_fields[field["id"]]
        related_ids = description.get("related", [])
        related_labels = [
            help_fields[related_id]["title"] for related_id in related_ids
        ]
        lines.append(
            "    {"
            f"{cpp_string(field['id'])}, {cpp_string(description['title'])}, "
            f"{cpp_string(description['summary'])}, {cpp_string(description['detail'])}, "
            f"{cpp_string(description.get('lowEffect', ''))}, "
            f"{cpp_string(description.get('highEffect', ''))}, "
            "{"
            + ", ".join(cpp_string(value) for value in related_ids)
            + "}, {"
            + ", ".join(cpp_string(value) for value in related_labels)
            + "}"
            "},"
        )
    for surface in help_surfaces:
        related_ids = surface.get("related", [])
        related_labels = [
            help_fields[related_id]["title"] if related_id in help_fields
            else next(
                item["title"] for item in help_surfaces
                if item["id"] == related_id
            )
            for related_id in related_ids
        ]
        lines.append(
            "    {"
            f"{cpp_string(surface['id'])}, {cpp_string(surface['title'])}, "
            f"{cpp_string(surface['summary'])}, {cpp_string(surface['detail'])}, "
            "\"\", \"\", {"
            + ", ".join(cpp_string(value) for value in related_ids)
            + "}, {"
            + ", ".join(cpp_string(value) for value in related_labels)
            + "}"
            "},"
        )
    lines.extend([
        "};",
        "} // namespace",
        "",
        "const std::vector<ControlSpec>& controlCatalog()",
        "{",
        "    return catalog;",
        "}",
        "",
        "const ControlSpec* findControl(std::string_view schemaId)",
        "{",
        "    for (const auto& spec : catalog)",
        "        if (spec.schemaId == schemaId)",
        "            return &spec;",
        "    return nullptr;",
        "}",
        "",
        "std::vector<const ControlSpec*> controlsInSection(std::string_view section)",
        "{",
        "    std::vector<const ControlSpec*> controls;",
        "    for (const auto& spec : catalog)",
        "        if (spec.section == section)",
        "            controls.push_back(&spec);",
        "    return controls;",
        "}",
        "",
        "const std::vector<HelpSpec>& helpCatalog()",
        "{",
        "    return help;",
        "}",
        "",
        "const HelpSpec* findHelp(std::string_view id)",
        "{",
        "    for (const auto& spec : help)",
        "        if (spec.id == id)",
        "            return &spec;",
        "    return nullptr;",
        "}",
        "",
        "} // namespace solstice::ui",
        "",
    ])

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--schema", type=Path, required=True)
    parser.add_argument("--matrix", type=Path, required=True)
    parser.add_argument("--descriptions", type=Path, required=True)
    parser.add_argument("--layout", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    arguments = parser.parse_args()
    compile_controls(
        arguments.schema,
        arguments.matrix,
        arguments.output,
        arguments.descriptions,
        arguments.layout,
    )


if __name__ == "__main__":
    main()
