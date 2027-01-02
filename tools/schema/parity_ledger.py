#!/usr/bin/env python3
"""Generate the format 2.0.11 parity ledger."""

import argparse
import collections
import csv
import io
import json
from pathlib import Path

from compile_controls import classify
from control_groups import load_groups


REPO = Path(__file__).resolve().parents[2]
CAMPAIGN_MANIFEST_COMMIT = "f4edcbcb2e9746820daa246f0caae8ae354ae5e4"
SCHEMA = REPO / "preset-schema/2.0.11.document.json"
GROUPS = REPO / "preset-schema/2.0.11.control-groups.json"
HOST_PROOF = REPO / "test-data/equator2-2.0.11/evidence/host-vst3.json"
DIFFERENTIAL_PROOF = (
    REPO
    / "test-data/equator2-2.0.11/evidence"
    / "equator2-differential-pink-release-strike.json"
)
ROUTING_DIFFERENTIAL_PROOF = (
    REPO
    / "test-data/equator2-2.0.11/evidence"
    / "equator2-routing-differential-source-filters.jsonl"
)
SOURCE_DIFFERENTIAL_PROOF = (
    REPO
    / "test-data/equator2-2.0.11/evidence"
    / "equator2-source-differential.json"
)
MODULATION_DIFFERENTIAL_PROOF = (
    REPO
    / "test-data/equator2-2.0.11/evidence"
    / "equator2-differential-modulation.json"
)
EFFECT_DIFFERENTIAL_PROOFS = (
    REPO
    / "test-data/equator2-2.0.11/evidence/equator2-differential-effects"
    / "family-defaults.json",
    REPO
    / "test-data/equator2-2.0.11/evidence/equator2-differential-effects"
    / "mixed-routing-after.json",
    REPO
    / "test-data/equator2-2.0.11/evidence/equator2-differential-effects"
    / "equator2-effect-fixtures.jsonl",
    REPO
    / "test-data/equator2-2.0.11/evidence/equator2-differential-effects"
    / "utility-gain.jsonl",
)
OUTPUT = (
    REPO
    / "test-data/equator2-2.0.11/evidence/parity-ledger.csv"
)
SYMMETRIC_PROOF = OUTPUT.with_name("equator2-differential-symmetric-42.json")
SYMMETRIC_INPUT = OUTPUT.with_name("parity-ledger-symmetric-input.json")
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
    "differential_harness",
    "family",
    "required_contexts",
    "scalar_evidence_file",
    "historical_evidence_file",
    "next_action",
    "owner",
)
HOST_STATUSES = {"passed", "failed", "untested"}
CASE_STATUSES = {
    "silence-pass", "metric-pass", "audible-pass", "mismatch", "blocked"}
DIFFERENTIAL_STATUSES = {
    *CASE_STATUSES,
    "untested",
    "case-mismatch",
    "field-audible-pass",
    "field-metric-pass",
    "field-silence-pass",
    "field-mismatch",
    "field-blocked",
}
SILENCE_FLOOR = 1.0 / 32768.0
# The historical family sweeps used asymmetric pre-roll and MPE setup,
# 256-frame windows, and 1/32768 as a floor on every metric.
V1_HARNESS = "v1-asymmetric"
V2_HARNESS = "v2-symmetric"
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


def load_json_rows(path):
    if path.suffix == ".jsonl":
        return [
            json.loads(line)
            for line in path.read_text(encoding="utf-8").splitlines()
            if line.strip()
        ]
    data = json.loads(path.read_text(encoding="utf-8"))
    return data if isinstance(data, list) else [data]


def load_inputs(schema_path=SCHEMA, groups_path=GROUPS,
                host_path=HOST_PROOF, differential_path=DIFFERENTIAL_PROOF):
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    sections = load_groups(schema, groups_path)
    host = json.loads(host_path.read_text(encoding="utf-8"))
    differential = json.loads(differential_path.read_text(encoding="utf-8"))
    return schema, sections, host, differential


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
    if "filter " in lowered and (
            section.startswith("Source ") or section.startswith("Filter ")):
        return "filters"
    if section.startswith("Source "):
        return "sources"
    if section.startswith("Filter "):
        return "filters"
    if section.startswith("Effect "):
        return "effects"
    if section in ("Amp Envelope", "Macros") or section.startswith((
            "Envelope ", "LFO ", "Math ", "Multi-mod ")):
        return "modulation"
    if section == "Routing":
        return "routing"
    if schema_id.startswith(("Pressure Mapping", "Strike Mapping",
                             "Pitch Bend Mapping")):
        return "mpe"
    if schema_id == "Slide Absolute To Relative Mode Enabled":
        return "mpe"
    if schema_id.startswith("Effect ") or schema_id == "Effects Bypass":
        return "effects"
    if schema_id in ("Flip Flop 1", "Modulation Legacy Mode"):
        return "modulation"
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
    checks = proof.get("checks") or {}
    if (proof.get("renderExcluded") is True
            and checks.get("readback") is True
            and checks.get("clamp") is True):
        status = "passed"
        result = "Readback and clamp passed. Render proof is excluded: " + (
            proof.get("renderExclusion") or "documented non-audible field.")
    elif proof.get("pass") is True:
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


def record_case(case_rows, source, field_id, raw, status, detail, path):
    case_rows[field_id].append({
        "report": source,
        "raw": str(raw),
        "status": status,
        "detail": detail,
        "evidenceFile": relative(path),
    })


def silent(row):
    """Return True when both engines stay at or below one quantization step."""
    peak = row.get("metrics", {}).get("peak", {})
    return (
        "equator2" in peak and "solstice" in peak
        and max(peak["equator2"], peak["solstice"]) <= SILENCE_FLOOR
    )


def campaign_evidence(field_ids):
    cases = collections.defaultdict(list)

    source_report = json.loads(
        SOURCE_DIFFERENTIAL_PROOF.read_text(encoding="utf-8"))
    for row in source_report.get("cases", []):
        parts = row["case"].split("/")
        if parts[1] in ("baseline", "asset"):
            field_ids_for_row = ("Source 1 Type",)
        else:
            exact = "Source 1 " + parts[1]
            if exact in field_ids:
                field_ids_for_row = (exact,)
            else:
                suffix = " " + parts[1]
                field_ids_for_row = tuple(sorted(
                    field_id for field_id in field_ids
                    if field_id.endswith(suffix)
                ))
                if not field_ids_for_row:
                    raise ValueError(
                        f'source evidence has unknown field "{exact}"')
        status = (
            "silence-pass" if row["status"] == "expected-silence"
            else "mismatch")
        for field_id in field_ids_for_row:
            record_case(
                cases, "sources", field_id, parts[-1],
                status, row.get("firstMismatch") or row["status"],
                SOURCE_DIFFERENTIAL_PROOF)

    routing_rows = load_json_rows(ROUTING_DIFFERENTIAL_PROOF)
    header = routing_rows[0]
    if len(routing_rows) - 1 != header["caseCount"]:
        raise ValueError("routing evidence caseCount does not match its rows")
    statuses = collections.Counter(row["status"] for row in routing_rows[1:])
    if dict(statuses) != header.get("statusCounts", {}):
        raise ValueError("routing evidence status counts do not match its rows")
    for row in routing_rows[1:]:
        field_id = row["field"]
        if field_id not in field_ids:
            raise ValueError(f'routing evidence has unknown field "{field_id}"')
        if row["status"] == "match-within-tolerance":
            status = "silence-pass" if silent(row) else "metric-pass"
        elif row["status"] == "blocked":
            status = "blocked"
        else:
            status = "mismatch"
        detail = (
            row.get("solsticeError")
            or row.get("equator2Error")
            or row.get("firstMismatch")
            or row["status"]
        )
        record_case(
            cases, "routing", field_id, row["raw"],
            status, detail, ROUTING_DIFFERENTIAL_PROOF)

    modulation_report = json.loads(
        MODULATION_DIFFERENTIAL_PROOF.read_text(encoding="utf-8"))
    modulation_fields = set()
    for row in modulation_report.get("cases", []):
        field_id = row.get("field")
        if not field_id:
            continue
        if field_id not in field_ids:
            raise ValueError(
                f'modulation evidence has unknown field "{field_id}"')
        modulation_fields.add(field_id)
        status = {
            "pass": "silence-pass" if row.get("silence") else "metric-pass",
            "fail": "mismatch",
            "blocked": "blocked",
        }.get(row["status"])
        if status is None:
            raise ValueError(
                f'unknown modulation case status "{row["status"]}"')
        detail = (
            row.get("firstMismatch")
            or row.get("nativeBlock")
            or row.get("referenceBlock")
            or row["status"]
        )
        record_case(
            cases, "modulation", field_id, row.get("value", ""),
            status, detail, MODULATION_DIFFERENTIAL_PROOF)
    if len(modulation_fields) != modulation_report["fields"]:
        raise ValueError(
            "modulation evidence field count does not match its rows")

    for path in EFFECT_DIFFERENTIAL_PROOFS:
        for row in load_json_rows(path):
            field_id = row.get("field")
            if field_id not in field_ids:
                continue
            if row["status"] in ("mismatch", "fail"):
                status = "mismatch"
            elif row["status"] in ("expected-silence", "match-silence"):
                status = "silence-pass"
            elif row["status"] in ("match-within-tolerance", "pass"):
                status = "silence-pass" if silent(row) else "metric-pass"
            elif row["status"] in ("blocked", "native-rejected", "not-rendered"):
                status = "blocked"
            else:
                raise ValueError(
                    f'unknown effect case status "{row["status"]}"')
            detail = row.get("firstMismatch") or row["status"]
            record_case(
                cases, "effects", field_id, row.get("value", ""),
                status, detail, path)
    return cases


def campaign_record(field, case_rows):
    counts = collections.Counter(row["status"] for row in case_rows)
    unknown = set(counts) - CASE_STATUSES
    if unknown:
        raise ValueError(f"unknown case statuses: {sorted(unknown)!r}")
    if counts["blocked"]:
        status = "field-blocked"
        outcome = next(
            row for row in case_rows if row["status"] == "blocked")
        detail = f" First blocked case: {outcome['detail']}."
    elif counts["mismatch"]:
        status = "field-mismatch"
        outcome = next(
            row for row in case_rows if row["status"] == "mismatch")
        detail = (
            f" First mismatch at raw {outcome['raw']}: "
            f"{outcome['detail']}."
        )
    elif counts["audible-pass"]:
        status = "field-audible-pass"
        detail = " At least one case changes Equator2 output audibly."
    elif counts["metric-pass"]:
        status = "field-metric-pass"
        detail = " No case proves an audible change."
    else:
        # Silence on both engines cannot prove or fail a field.
        status = "field-silence-pass"
        detail = " Every case is silent on both engines."
    reports = collections.Counter(row["report"] for row in case_rows)
    files = list(dict.fromkeys(
        row["evidenceFile"] for row in case_rows))
    return {
        "status": status,
        "result": (
            f"Campaign: {len(case_rows)} cases, "
            + ", ".join(
                f"{counts[name]} {name}" for name in sorted(CASE_STATUSES))
            + f". Reports: {', '.join(sorted(reports))}.{detail}"
        ),
        "requiredContexts": [
            *(f"{name}: {count} cases" for name, count in sorted(reports.items())),
            "Sample rate 48000 Hz",
            "Block size 512 frames",
            "Fixed MIDI uses channel 2",
            "Two fresh renders per engine",
        ],
        "evidenceFile": "; ".join(files),
        "harness": V1_HARNESS,
    }


def differential_record(field, differential, campaign):
    case_rows = campaign.get(field["id"])
    if case_rows:
        return campaign_record(field, case_rows)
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
        "harness": V1_HARNESS,
    }


def symmetric_record(case_ids, evidence):
    cases = evidence["cases"]
    counts = collections.Counter(cases[case_id]["status"] for case_id in case_ids)
    status = next(status for status in (
        "blocked", "mismatch", "audible-pass", "metric-pass", "silence-pass"
    ) if counts[status])
    failures = [
        f'{case_id}: {failure["stage"]}: {failure["message"]}'
        for case_id in case_ids
        if cases[case_id]["status"] == status
        and (failure := cases[case_id]["firstFailure"])
    ]
    return {
        "status": status,
        "result": (
            f"Symmetric case coverage: {', '.join(case_ids)}. "
            + ", ".join(f"{counts[name]} {name}" for name in sorted(CASE_STATUSES))
            + (f". First {status}: {failures[0]}" if failures else ".")
        ),
        "requiredContexts": ["Symmetric 42-case campaign"],
        "evidenceFile": evidence["evidenceFile"],
        "harness": V2_HARNESS,
    }


def action_and_owner(field, host, differential):
    if differential.get("harness") == V2_HARNESS:
        return {
            "blocked": ("Remove the case blocker, then run the field sweep.", "synthesis"),
            "mismatch": ("Correct the case mismatch, then run the field sweep.", "synthesis"),
            "audible-pass": ("Run the field sweep in an isolated context.", "evidence"),
            "metric-pass": ("Run the field sweep with an audible control.", "evidence"),
            "silence-pass": ("Run the field sweep with an audible signal path.", "evidence"),
        }[differential["status"]]
    if differential["status"] == "field-blocked":
        return (
            "Remove the compile or host blocker, then rerun the field cases "
            "with the symmetric harness.",
            "synthesis",
        )
    if differential.get("harness") == V1_HARNESS:
        return (
            "Rerun the field cases with the symmetric harness. "
            "The v1 pass and fail result is not valid.",
            "evidence",
        )
    if differential["status"] == "field-mismatch":
        return "Correct the first mismatch, then rerun field cases.", "synthesis"
    if differential["status"] == "field-audible-pass":
        return "Keep the field case set in the regression matrix.", "synthesis"
    if differential["status"] in ("field-metric-pass", "field-silence-pass"):
        return "Add a case that changes Equator2 output audibly.", "evidence"
    if host["status"] == "failed":
        return "Resolve the failed host proof before differential proof.", "evidence"
    if host["status"] == "untested":
        return "Add a host proof context for this field.", "evidence"
    if field["editability"] == "read-only":
        return "Add a field-isolated differential render. Keep bytes read-only.", "synthesis"
    return "Add a field-isolated differential render.", "synthesis"


def generate_ledger(schema_path=SCHEMA, groups_path=GROUPS,
                    host_path=HOST_PROOF,
                    differential_path=DIFFERENTIAL_PROOF, symmetric=None):
    schema, sections, host, differential = load_inputs(
        schema_path, groups_path, host_path, differential_path)
    fields = schema.get("fields")
    if not isinstance(fields, list):
        raise ValueError("schema fields must be a list")
    if schema.get("paramCount") != len(fields):
        raise ValueError("schema paramCount does not match fields")
    field_ids = {field["id"] for field in fields}
    if symmetric is None:
        symmetric = read_symmetric_input(field_ids)
    campaign = campaign_evidence(field_ids)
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
        historical = differential_record(
            field, differential, campaign)
        historical_file = historical["evidenceFile"] or (
            relative(differential_path) if historical.get("harness") == V1_HARNESS else ""
        )
        case_ids = symmetric["fields"].get(schema_id)
        differential_status = (
            symmetric_record(case_ids, symmetric) if case_ids else historical
        )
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
            "differential_harness": differential_status.get("harness", ""),
            "family": signal_family(schema_id, section),
            "required_contexts": "; ".join(dict.fromkeys(
                host_status["requiredContexts"]
                + differential_status["requiredContexts"]
            )),
            "scalar_evidence_file": symmetric["evidenceFile"] if case_ids else historical_file,
            "historical_evidence_file": historical_file if case_ids else "",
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
        expected_harness = (
            V2_HARNESS if differential_status in CASE_STATUSES
            else "" if differential_status == "untested" else V1_HARNESS
        )
        if row.get("differential_harness") != expected_harness:
            raise ValueError(
                f'differential harness does not match status for "{schema_id}"')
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


def family_summary(rows):
    totals = collections.defaultdict(collections.Counter)
    for row in rows:
        totals[row["family"]][row["differential_proof_status"]] += 1
    return {
        "campaignManifestCommit": CAMPAIGN_MANIFEST_COMMIT,
        "fields": len(rows),
        "uniqueFields": len({row["schema_id"] for row in rows}),
        "families": {
            family: {
                "fields": sum(statuses.values()),
                **{
                    status: statuses[status]
                    for status in sorted(DIFFERENTIAL_STATUSES)
                },
            }
            for family, statuses in sorted(totals.items())
        },
    }


def symmetric_ledger_input(report, field_ids, evidence_file):
    """Link symmetric case evidence by exact schema ID, without proving fields."""
    if (report.get("schema") != "solstice.differential-campaign"
            or report.get("schemaVersion") != 2):
        raise ValueError("expected a version 2 differential campaign report")
    cases = report["cases"]
    if not cases or len(cases) != report["caseCount"]:
        raise ValueError("symmetric evidence caseCount does not match its rows")
    counts = collections.Counter(case["status"] for case in cases)
    if set(counts) - CASE_STATUSES or report["statusCounts"] != {
        status: counts[status] for status in CASE_STATUSES
    }:
        raise ValueError("symmetric evidence status counts do not match its rows")

    evidence = {}
    fields = collections.defaultdict(list)
    non_schema = collections.defaultdict(list)
    for case in cases:
        case_id = case["id"]
        if not case_id or case_id in evidence:
            raise ValueError(f"missing or duplicate symmetric case ID: {case_id!r}")
        ids = case["fieldIds"]
        if not ids or len(ids) != len(set(ids)) or not all(ids):
            raise ValueError(f"missing or duplicate field ID in {case_id!r}")
        failure = case["firstFailure"]
        if case["status"] in {"mismatch", "blocked"}:
            if not failure or not failure.get("stage") or not failure.get("message"):
                raise ValueError(f"missing first failure in {case_id!r}")
        elif failure is not None:
            raise ValueError(f"unexpected first failure in {case_id!r}")
        evidence[case_id] = {
            "family": case["family"],
            "status": case["status"],
            "firstFailure": failure,
        }
        for field_id in ids:
            (fields if field_id in field_ids else non_schema)[field_id].append(case_id)

    return {
        "schema": "solstice.parity-ledger-input",
        "schemaVersion": 1,
        "differentialHarness": V2_HARNESS,
        "coverage": "case-only",
        "fieldProofRequirements": {
            "mutation": "One actual field mutation in an active reference context.",
            "audibleControl": "An audible Equator2 control that changes for the mutation.",
        },
        "evidenceFile": evidence_file,
        "caseCount": len(cases),
        "caseStatusCounts": dict(sorted(report["statusCounts"].items())),
        "fieldTotals": {
            "schemaFields": len(field_ids),
            "linkedFields": len(fields),
            "unlinkedFields": len(field_ids) - len(fields),
            "fieldsProvenByThisInput": 0,
            "fieldsWithCaseOutcome": {
                status: sum(any(evidence[case]["status"] == status for case in links)
                            for links in fields.values())
                for status in sorted(CASE_STATUSES)
            },
        },
        "fields": dict(sorted(fields.items())),
        "nonSchemaFieldIds": dict(sorted(non_schema.items())),
        "cases": evidence,
    }


def read_symmetric_input(field_ids, path=SYMMETRIC_PROOF):
    report = json.loads(path.read_text(encoding="utf-8"))
    return symmetric_ledger_input(report, field_ids, relative(path))


def main():
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write", action="store_true")
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--summary", action="store_true")
    mode.add_argument("--symmetric-input", type=Path, metavar="REPORT")
    arguments = parser.parse_args()
    schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
    field_ids = {field["id"] for field in schema["fields"]}
    path = arguments.symmetric_input.resolve() if arguments.symmetric_input else SYMMETRIC_PROOF
    symmetric = read_symmetric_input(field_ids, path)
    symmetric_text = json.dumps(symmetric, indent=2) + "\n"
    if arguments.symmetric_input is not None:
        print(symmetric_text, end="")
        return
    rows = generate_ledger(symmetric=symmetric)
    expected = rendered(rows)
    if arguments.summary:
        print(json.dumps(family_summary(rows), indent=2))
        return
    if arguments.write:
        OUTPUT.write_text(expected, encoding="utf-8", newline="\n")
        SYMMETRIC_INPUT.write_text(symmetric_text, encoding="utf-8", newline="\n")
        return
    if not OUTPUT.is_file():
        raise SystemExit(f"ledger is missing: {relative(OUTPUT)}")
    actual = OUTPUT.read_text(encoding="utf-8")
    if actual != expected:
        raise SystemExit("parity ledger is stale")
    if SYMMETRIC_INPUT.read_text(encoding="utf-8") != symmetric_text:
        raise SystemExit("symmetric ledger input is stale")


if __name__ == "__main__":
    main()
