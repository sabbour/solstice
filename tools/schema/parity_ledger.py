#!/usr/bin/env python3
"""Generate the format 2.0.11 parity ledger."""

import argparse
import collections
import csv
import io
import json
from pathlib import Path

from compile_controls import classify, parse_matrix


REPO = Path(__file__).resolve().parents[2]
SCHEMA = REPO / "preset-schema/2.0.11.document.json"
MATRIX = REPO / "docs/specs/CONTROL_MATRIX.md"
HOST_PROOF = REPO / "test-data/equator2-2.0.11/evidence/host-vst3.json"
DIFFERENTIAL_PROOF = (
    REPO
    / "test-data/equator2-2.0.11/evidence"
    / "equator2-differential-pink-release-strike.json"
)
ROUTING_DIFFERENTIAL_PROOF = (
    REPO
    / "test-data/equator2-2.0.11/evidence"
    / "equator2-routing-differential-baseline.jsonl"
)
OUTPUT = (
    REPO
    / "test-data/equator2-2.0.11/evidence/parity-ledger.csv"
)
LEDGER_FIELDS = (
    "schema_path",
    "schema_id",
    "display_name",
    "section",
    "control_type",
    "editability",
    "host_proof_status",
    "host_proof_result",
    "host_evidence_file",
    "differential_proof_status",
    "differential_proof_result",
    "family",
    "required_contexts",
    "scalar_evidence_file",
    "next_action",
    "owner",
)
HOST_STATUSES = {"passed", "failed", "untested"}
DIFFERENTIAL_STATUSES = {
    "untested",
    "case-passed",
    "case-mismatch",
    "field-passed",
    "field-failed",
    "field-blocked",
}
DIFFERENTIAL_CONTEXT_FIELDS = {
    "Source 1 Type",
    *(f"Source {index} Enabled" for index in range(1, 7)),
    "Source 1 to Filter 1 Mixer Gain",
    "Source 1 to Filter 2 Mixer Gain",
    "Source 1 to FX 1 Mixer Gain",
    "Source 1 to FX 2 Mixer Gain",
    "Source 1 to Dry Mixer Gain",
    "Filter Routing Type",
    "Output to FX 1 Mixer Gain",
    "Output to FX 2 Mixer Gain",
    "Output to Dry Mixer Gain",
    "Amp Envelope Level",
    "Amp Envelope Release",
    "Preset Level",
}


def relative(path):
    return path.relative_to(REPO).as_posix()


def load_inputs(schema_path=SCHEMA, matrix_path=MATRIX,
                host_path=HOST_PROOF, differential_path=DIFFERENTIAL_PROOF,
                routing_path=ROUTING_DIFFERENTIAL_PROOF):
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    sections = parse_matrix(matrix_path)
    host = json.loads(host_path.read_text(encoding="utf-8"))
    differential = json.loads(differential_path.read_text(encoding="utf-8"))
    routing = []
    if routing_path.is_file():
        routing = [
            json.loads(line)
            for line in routing_path.read_text(encoding="utf-8").splitlines()
            if line.strip()
        ]
    return schema, sections, host, differential, routing


def index_matrix(sections):
    result = {}
    for section, rows in sections:
        for schema_id, _ in rows:
            if schema_id in result:
                raise ValueError(f'duplicate matrix field "{schema_id}"')
            result[schema_id] = section
    return result


def control_type(field):
    kind, _, _, _ = classify(field["id"])
    if field["kind"] == "boolean":
        return "Toggle"
    if field["kind"] == "enum":
        return "Stepper"
    return kind


def signal_family(schema_id, section):
    lowered = schema_id.lower()
    if section.startswith("Source "):
        for source_type in ("wavetable", "sampler", "noise", "granular"):
            if source_type in lowered:
                return f"source/{source_type}"
        if " filter " in lowered:
            return "source/filter"
        if "fm " in lowered or "ring mod" in lowered:
            return "source/modulation"
        return "source/common"
    if section.startswith("Filter "):
        return "filter"
    if section.startswith("Effect "):
        return "effect"
    if section == "Amp Envelope" or section.startswith((
            "Envelope ", "LFO ", "Math ", "Multi-mod ")):
        return "modulation"
    if section == "Macros":
        return "modulation/macros"
    if section == "Routing":
        return "routing"
    return "global"


def host_contexts(field, proof, proof_by_id):
    contexts = [
        f'{item["fieldId"]}={item["raw"]}'
        for item in field.get("dependencies", [])
    ]
    field_id = field["id"].lower()
    if field_id.startswith("source ") and "granular" in field_id:
        contexts.append("Resolved local sample asset")
    elif field_id.startswith("source ") and "sampler" in field_id:
        contexts.append("Resolved local sample asset")
    elif field_id.startswith("source ") and "wavetable" in field_id:
        contexts.append("Resolved local wavetable asset")
    source = proof.get("renderSource") if proof else None
    if proof and proof.get("context") is not None:
        contexts.extend(proof["context"])
    elif source and source in proof_by_id:
        contexts.extend(proof_by_id[source].get("context") or [])
    return list(dict.fromkeys(contexts))


def host_record(field, proof_by_id, host_path=HOST_PROOF):
    proof = proof_by_id.get(field["id"])
    if proof is None:
        return {
            "status": "untested",
            "result": "No field record exists in host-vst3.json.",
            "evidenceFile": "",
            "requiredContexts": host_contexts(field, {}, proof_by_id),
        }
    if proof.get("pass") is True:
        status = "passed"
        result = "Readback, clamp, and render passed."
    else:
        status = "failed"
        result = " ".join(proof.get("failures") or ["Host proof failed."])
    return {
        "status": status,
        "result": result,
        "evidenceFile": relative(host_path),
        "requiredContexts": host_contexts(field, proof, proof_by_id),
    }


def routing_record(field, rows, header, routing_path):
    matches = sum(row["status"] == "match-within-tolerance" for row in rows)
    mismatches = sum(row["status"] == "mismatch" for row in rows)
    blocked = sum(row["status"] == "blocked" for row in rows)
    if blocked:
        status = "field-blocked"
        outcome = next(row for row in rows if row["status"] == "blocked")
        error = outcome.get("solsticeError") or outcome.get("equator2Error")
        detail = f" First blocked case: {error or outcome.get('firstMismatch')}."
    elif mismatches:
        status = "field-failed"
        outcome = next(row for row in rows if row["status"] == "mismatch")
        metric_name = outcome.get("firstMismatch")
        metric = outcome.get("metrics", {}).get(metric_name, {})
        if "difference" in metric:
            detail = (
                f" First mismatch at raw {outcome['raw']}: {metric_name}, "
                f"difference {metric['difference']}, tolerance "
                f"{metric['tolerance']}."
            )
        else:
            detail = (
                f" First mismatch at raw {outcome['raw']}: "
                f"{metric_name}."
            )
    else:
        status = "field-passed"
        detail = " All cases match within tolerance."
    values = sorted(
        {row["raw"] for row in rows},
        key=lambda value: float(value)
    )
    return {
        "status": status,
        "result": (
            f"Routing matrix: {len(rows)} cases, {matches} matched, "
            f"{mismatches} differed, {blocked} blocked.{detail}"
        ),
        "requiredContexts": [
            f"Raw values {', '.join(values)}",
            f'Sample rate {header["sampleRate"]} Hz',
            f'Block size {header["blockSize"]} frames',
            "Fixed MIDI uses channel 2",
            "Two fresh renders per engine",
        ],
        "evidenceFile": relative(routing_path),
    }


def differential_record(field, differential, routing, routing_path):
    routing_rows = routing.get(field["id"])
    if routing_rows:
        header = routing_rows["header"]
        return routing_record(field, routing_rows["cases"], header, routing_path)
    if field["id"] not in DIFFERENTIAL_CONTEXT_FIELDS:
        return {
            "status": "untested",
            "result": "No field-isolated differential proof exists.",
            "requiredContexts": [],
            "evidenceFile": "",
        }
    if differential.get("status") != "mismatch":
        raise ValueError(
            f'unsupported differential result {differential.get("status")!r}'
        )
    metric_name = differential.get("firstMismatch")
    metric = differential.get("metrics", {}).get(metric_name, {})
    return {
        "status": "case-mismatch",
        "result": (
            f'Case {differential["case"]} mismatches {metric_name}: '
            f'difference {metric["difference"]}, tolerance {metric["tolerance"]}.'
        ),
        "requiredContexts": [
            f'Case {differential["case"]}',
            f'Sample rate {differential["sampleRate"]} Hz',
            f'Block size {differential["blockSize"]} frames',
            "Source 1 is Pink Noise on Dry",
            "Fixed MIDI uses channel 2",
        ],
        "evidenceFile": "",
    }


def action_and_owner(field, host, differential):
    if differential["status"] == "field-blocked":
        return "Remove the compile or host blocker, then rerun field cases.", "synthesis"
    if differential["status"] == "field-failed":
        return "Correct the first mismatch, then rerun field cases.", "synthesis"
    if differential["status"] == "field-passed":
        return "Keep the field case set in the regression matrix.", "synthesis"
    if differential["status"].endswith("-mismatch"):
        return (
            "Correct the measured mismatch. Add an isolated field render.",
            "synthesis",
        )
    if host["status"] == "failed":
        return "Resolve the failed host proof before differential proof.", "evidence"
    if host["status"] == "untested":
        return "Add a host proof context for this field.", "evidence"
    if field["editability"] == "read-only":
        return "Add a field-isolated differential render. Keep bytes read-only.", "synthesis"
    return "Add a field-isolated differential render.", "synthesis"


def generate_ledger(schema_path=SCHEMA, matrix_path=MATRIX,
                    host_path=HOST_PROOF,
                    differential_path=DIFFERENTIAL_PROOF,
                    routing_path=ROUTING_DIFFERENTIAL_PROOF):
    schema, sections, host, differential, routing_rows = load_inputs(
        schema_path, matrix_path, host_path, differential_path, routing_path)
    fields = schema.get("fields")
    if not isinstance(fields, list):
        raise ValueError("schema fields must be a list")
    if schema.get("paramCount") != len(fields):
        raise ValueError("schema paramCount does not match fields")
    field_ids = {field["id"] for field in fields}
    routing_by_field = collections.defaultdict(list)
    routing_header = None
    if routing_rows:
        routing_header = routing_rows[0]
        if "caseCount" not in routing_header:
            raise ValueError("routing evidence has no summary header")
        for row in routing_rows[1:]:
            field_id = row.get("field")
            if field_id not in field_ids:
                raise ValueError(f'routing evidence has unknown field "{field_id}"')
            routing_by_field[field_id].append(row)
        if len(routing_rows) - 1 != routing_header["caseCount"]:
            raise ValueError("routing evidence caseCount does not match its rows")
        statuses = collections.Counter(row["status"] for row in routing_rows[1:])
        expected_statuses = routing_header.get("statusCounts", {})
        if dict(statuses) != expected_statuses:
            raise ValueError("routing evidence status counts do not match its rows")
        routing_by_field = {
            field_id: {"header": routing_header, "cases": rows}
            for field_id, rows in routing_by_field.items()
        }
    unknown_context_fields = DIFFERENTIAL_CONTEXT_FIELDS - field_ids
    if unknown_context_fields:
        raise ValueError(
            f"differential context has unknown fields: "
            f"{sorted(unknown_context_fields)!r}"
        )
    section_by_id = index_matrix(sections)
    proof_by_id = {}
    for proof in host.get("fields", []):
        field_id = proof.get("field")
        if field_id not in field_ids:
            raise ValueError(f'host proof has unknown field "{field_id}"')
        if field_id in proof_by_id:
            raise ValueError(f'duplicate host proof field "{field_id}"')
        proof_by_id[field_id] = proof

    rows = []
    for index, field in enumerate(fields):
        schema_id = field["id"]
        section = section_by_id.get(schema_id)
        if section is None:
            raise ValueError(f'matrix is missing schema field "{schema_id}"')
        host_status = host_record(field, proof_by_id, host_path)
        differential_status = differential_record(
            field, differential, routing_by_field, routing_path)
        next_action, owner = action_and_owner(
            field, host_status, differential_status)
        label = schema_id
        prefix = f"{section} "
        if label.startswith(prefix):
            label = label[len(prefix):]
        rows.append({
            "schema_path": f"/fields/{index}",
            "schema_id": schema_id,
            "display_name": label,
            "section": section,
            "control_type": control_type(field),
            "editability": field["editability"],
            "host_proof_status": host_status["status"],
            "host_proof_result": host_status["result"],
            "host_evidence_file": host_status["evidenceFile"],
            "differential_proof_status": differential_status["status"],
            "differential_proof_result": differential_status["result"],
            "family": signal_family(schema_id, section),
            "required_contexts": "; ".join(dict.fromkeys(
                host_status["requiredContexts"]
                + differential_status["requiredContexts"]
            )),
            "scalar_evidence_file": (
                differential_status.get("evidenceFile")
                or (
                    relative(differential_path)
                    if differential_status["status"] != "untested"
                    else ""
                )
            ),
            "next_action": next_action,
            "owner": owner,
        })
    validate_ledger(rows, schema, section_by_id)
    return rows


def validate_ledger(rows, schema, section_by_id=None):
    fields = schema.get("fields", [])
    expected = [field["id"] for field in fields]
    seen = set()
    for row in rows:
        schema_id = row.get("schema_id")
        if schema_id in seen:
            raise ValueError(f'duplicate ledger field "{schema_id}"')
        seen.add(schema_id)
        host_status = row.get("host_proof_status")
        if host_status not in HOST_STATUSES:
            raise ValueError(
                f'unknown host proof status {host_status!r} for "{schema_id}"')
        differential_status = row.get("differential_proof_status")
        if differential_status not in DIFFERENTIAL_STATUSES:
            raise ValueError(
                "unknown differential proof status "
                f'{differential_status!r} for "{schema_id}"')
    missing = set(expected) - seen
    extra = seen - set(expected)
    if missing:
        raise ValueError(f"ledger is missing fields: {sorted(missing)!r}")
    if extra:
        raise ValueError(f"ledger has unknown fields: {sorted(extra)!r}")
    if len(rows) != len(fields):
        raise ValueError(
            f"ledger has {len(rows)} rows but schema has {len(fields)} fields"
        )
    for index, (row, field_id) in enumerate(zip(rows, expected)):
        if row["schema_path"] != f"/fields/{index}":
            raise ValueError(f'incorrect schema path for "{field_id}"')
        if section_by_id is not None and row["section"] != section_by_id[field_id]:
            raise ValueError(f'incorrect section for "{field_id}"')


def rendered(rows):
    output = io.StringIO(newline="")
    writer = csv.DictWriter(
        output, fieldnames=LEDGER_FIELDS, lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return output.getvalue()


def main():
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write", action="store_true")
    mode.add_argument("--check", action="store_true")
    arguments = parser.parse_args()
    expected = rendered(generate_ledger())
    if arguments.write:
        OUTPUT.write_text(expected, encoding="utf-8", newline="\n")
        return
    if not OUTPUT.is_file():
        raise SystemExit(f"ledger is missing: {relative(OUTPUT)}")
    actual = OUTPUT.read_text(encoding="utf-8")
    if actual != expected:
        raise SystemExit("parity ledger is stale")


if __name__ == "__main__":
    main()
