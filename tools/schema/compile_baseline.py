#!/usr/bin/env python3
import argparse
import hashlib
import json
import re
from pathlib import Path


PARAMETER = re.compile(rb'  <PARAM id="([^"]*)" value="([^"]*)"/>\r\n')
ROOT = re.compile(
    rb'<EQUATOR_PRESET version="([^"]*)" uuid="([^"]*)" tags="([^"]*)"\r\n'
    rb'                description="([^"]*)">\r\n'
)


def cpp_string(value):
    return json.dumps(value.decode("utf-8"), ensure_ascii=True)


def compile_baseline(schema_path, fixture_path, output_path, manifest_path):
    schema_bytes = schema_path.read_bytes()
    fixture = fixture_path.read_bytes()
    schema = json.loads(schema_bytes)

    evidence = schema["sourceEvidence"]
    fixture_hash = hashlib.sha256(fixture).hexdigest()
    if fixture_hash != evidence["sha256"]:
        raise SystemExit(
            f"fixture SHA-256 mismatch: expected {evidence['sha256']}, got {fixture_hash}"
        )
    if len(fixture) != evidence["bytes"]:
        raise SystemExit(
            f"fixture size mismatch: expected {evidence['bytes']}, got {len(fixture)}"
        )
    if b"\n" in fixture.replace(b"\r\n", b""):
        raise SystemExit("fixture contains a line feed that is not part of CRLF")

    declaration = b'<?xml version="1.0" encoding="UTF-8"?>'
    prefix = declaration + b"\r\n\r\n"
    if not fixture.startswith(prefix):
        raise SystemExit("fixture does not use the documented XML declaration and blank line")
    root_match = ROOT.match(fixture, len(prefix))
    if not root_match:
        raise SystemExit("fixture root layout does not match the 2.0.11 observation")
    version, fixture_uuid, tags, description = root_match.groups()
    close = b"</EQUATOR_PRESET>\r\n"
    if not fixture.endswith(close):
        raise SystemExit("fixture root close or final newline does not match the observation")
    body = fixture[root_match.end() : -len(close)]

    parameters = [(match.group(1), match.group(2)) for match in PARAMETER.finditer(body)]
    fields = [(entry["id"].encode(), entry["rawDefault"].encode()) for entry in schema["fields"]]
    if parameters != fields:
        raise SystemExit("schema fields do not match fixture PARAM id/default order")
    if len(parameters) != schema["paramCount"]:
        raise SystemExit("schema paramCount does not match the fixture")
    for section in schema["structuralSections"]:
        name = section.encode()
        if not re.search(rb"(?m)^  <" + re.escape(name) + rb"(?:\s|/?>)", body):
            raise SystemExit(f"fixture is missing structural section {section}")

    parts = []
    cursor = 0
    for index, match in enumerate(PARAMETER.finditer(body)):
        if match.start() > cursor:
            parts.append(("opaque", 0, body[cursor : match.start()]))
        parts.append(("parameter", index, b""))
        cursor = match.end()
    if cursor < len(body):
        parts.append(("opaque", 0, body[cursor:]))

    layout = {
        "declaration": declaration,
        "newline": b"\r\n",
        "blankLinesAfterDeclaration": 1,
        "elementIndent": b"  ",
        "rootContinuationIndent": b"                ",
    }
    emitted = declaration + b"\r\n\r\n"
    emitted += b'<EQUATOR_PRESET version="' + version + b'" uuid="' + fixture_uuid
    emitted += b'" tags="' + tags + b'"\r\n                description="' + description + b'">\r\n'
    for kind, index, opaque in parts:
        if kind == "parameter":
            parameter_id, default = parameters[index]
            emitted += b'  <PARAM id="' + parameter_id + b'" value="' + default + b'"/>\r\n'
        else:
            emitted += opaque
    emitted += close
    if emitted != fixture:
        raise SystemExit("compiled baseline does not reconstruct the fixture exactly")

    lines = [
        '#include "Preset.h"',
        "",
        "namespace solstice::preset",
        "{",
        "",
        "const Baseline& baseline()",
        "{",
        "    static const Baseline value{",
        f"        {cpp_string(version)},",
        f"        {cpp_string(tags)},",
        f"        {cpp_string(description)},",
        "        {",
        f"            {cpp_string(layout['declaration'])},",
        f"            {cpp_string(layout['newline'])},",
        f"            {layout['blankLinesAfterDeclaration']},",
        f"            {cpp_string(layout['elementIndent'])},",
        f"            {cpp_string(layout['rootContinuationIndent'])},",
        "        },",
        "        {",
    ]
    for parameter_id, default in parameters:
        lines.append(f"            {{{cpp_string(parameter_id)}, {cpp_string(default)}}},")
    lines.extend(["        },", "        {"])
    for kind, index, opaque in parts:
        if kind == "parameter":
            lines.append(f"            {{BaselinePartKind::Parameter, {index}, {{}}}},")
        else:
            lines.append(
                f"            {{BaselinePartKind::Opaque, 0, {cpp_string(opaque)}}},"
            )
    lines.extend([
        "        },",
        "    };",
        "    return value;",
        "}",
        "",
        "} // namespace solstice::preset",
        "",
    ])

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    manifest = {
        "fixtureSha256": fixture_hash,
        "schemaSha256": hashlib.sha256(schema_bytes).hexdigest(),
        "emittedBaselineSha256": hashlib.sha256(emitted).hexdigest(),
        "version": version.decode(),
    }
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--schema", type=Path, required=True)
    parser.add_argument("--fixture", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    arguments = parser.parse_args()
    compile_baseline(
        arguments.schema, arguments.fixture, arguments.output, arguments.manifest
    )


if __name__ == "__main__":
    main()
