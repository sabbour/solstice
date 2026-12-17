#!/usr/bin/env python3
"""Check close residual and audible control evidence for the #274 route pairs."""

import json
import math
from pathlib import Path
import sys

import parity_report


def rms(samples):
    return math.sqrt(sum(value * value for value in samples) / len(samples))


def residual_limit(reference, reference_repeats):
    base = max(1.0 / 32768.0, 0.0316 * reference)
    return base + max(0.0, reference_repeats)


def render_pairs(root, entry):
    return [
        (
            parity_report.read_float_wav(root / run["equator2A"])[2],
            parity_report.read_float_wav(root / run["solsticeB"])[2],
        )
        for run in entry["runs"]
    ]


def check(run_dir):
    campaign = json.loads((run_dir / "campaign.json").read_text(encoding="utf-8"))
    index = json.loads((run_dir / "index.json").read_text(encoding="utf-8"))
    cases = {case["id"]: case for case in campaign["cases"]}
    entries = {
        entry["caseId"]: entry
        for entry in index["cases"]
        if entry["caseId"].startswith("modulation-274-")
    }
    active_ids = sorted(
        case_id for case_id in entries if case_id.endswith("-active"))
    if len(active_ids) != 11:
        raise ValueError("The #274 close campaign does not contain 11 active pairs.")
    results = []
    failures = []
    close_passes = 0
    for active_id in active_ids:
        failure_count = len(failures)
        active = cases[active_id]
        control_id = active["controlCaseId"]
        control = cases[control_id]
        if active["status"] == "blocked" or control["status"] == "blocked":
            raise ValueError(f"{active_id} is blocked.")
        if not active.get("runs", {}).get("exactSolsticeRepeats"):
            raise ValueError(f"{active_id} is not exact across native repeats.")

        pairs = render_pairs(run_dir, entries[active_id])
        control_pairs = render_pairs(run_dir, entries[control_id])
        reference_deltas = [
            [active - control for active, control in zip(
                active_pair[0], control_pair[0])]
            for active_pair, control_pair in zip(pairs, control_pairs)]
        solstice_deltas = [
            [active - control for active, control in zip(
                active_pair[1], control_pair[1])]
            for active_pair, control_pair in zip(pairs, control_pairs)]
        reference_runs = reference_deltas
        repeat_gap = 0.0
        if len(reference_runs) > 1:
            repeat_gap = max(
                rms([a - b for a, b in zip(reference_runs[first], reference_runs[other])])
                for first in range(len(reference_runs))
                for other in range(first))
        residuals = []
        reference_levels = []
        for reference, solstice in zip(reference_deltas, solstice_deltas):
            reference_levels.append(rms(reference))
            residuals.append(rms([a - b for a, b in zip(reference, solstice)]))
        limit = residual_limit(max(reference_levels), repeat_gap)
        if max(residuals) > limit:
            failures.append(
                f"{active_id} residual {max(residuals):.8g} exceeds {limit:.8g}.")
        def peak_delta(left, right):
            peak_left = max(abs(value) for value in left)
            peak_right = max(abs(value) for value in right)
            return abs(20.0 * math.log10(
                max(peak_left, 1.0e-12) / max(peak_right, 1.0e-12)))

        if max(
                peak_delta(reference, solstice)
                for reference, solstice in zip(
                    reference_deltas, solstice_deltas)) > 0.5:
            failures.append(f"{active_id} exceeds the peak close limit.")
        reference_side = [
            sum(reference[index] - reference[index + 1]
                for index in range(0, len(reference), 2))
            for reference in reference_deltas]
        solstice_side = [
            sum(solstice[index] - solstice[index + 1]
                for index in range(0, len(solstice), 2))
            for solstice in solstice_deltas]
        if any(
                abs(20.0 * math.log10(
                    max(abs(reference), 1.0e-12)
                    / max(abs(solstice), 1.0e-12))) > 0.5
                for reference, solstice in zip(
                    reference_side, solstice_side)):
            failures.append(f"{active_id} exceeds the side close limit.")

        reference_direction = (
            sum(rms(pair[0]) for pair in pairs) / len(pairs)
            - sum(rms(pair[0]) for pair in control_pairs) / len(control_pairs))
        solstice_direction = (
            sum(rms(pair[1]) for pair in pairs) / len(pairs)
            - sum(rms(pair[1]) for pair in control_pairs) / len(control_pairs))
        if reference_direction == 0.0 or solstice_direction == 0.0:
            failures.append(f"{active_id} has no audible control movement.")
        elif (reference_direction > 0) != (solstice_direction > 0):
            failures.append(f"{active_id} changes in the wrong direction.")
        results.append({
            "id": active_id,
            "residualRms": max(residuals),
            "residualLimit": limit,
            "referenceDirectionDb": reference_direction,
            "solsticeDirectionDb": solstice_direction,
            "closePass": len(failures) == failure_count,
        })
        if len(failures) == failure_count:
            close_passes += 1
    output = {
        "caseCount": len(results),
        "closePassCount": close_passes,
        "failures": failures,
        "cases": results,
    }
    print(json.dumps(output, indent=2))
    if failures:
        raise SystemExit(1)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: modulation_close.py RUN_DIRECTORY")
    check(Path(sys.argv[1]).resolve())
