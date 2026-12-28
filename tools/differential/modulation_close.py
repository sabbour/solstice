#!/usr/bin/env python3
"""Check route response parity for modulation pairs."""

import json
import math
from pathlib import Path
import sys


LEVEL_DB_LIMIT = 4.0
ONSET_FRAME_LIMIT = 2048.0
MOVEMENT_DB_FLOOR = 0.05
PITCH_ROUTES = {
    "modulation-274-lfo-fine-active",
    "modulation-274-slide-lfo-level-active",
    "modulation-274-macro-lfo-level-active",
    "modulation-274-macro-lfo-frequency-active",
}
LEVEL_METRICS = ("outputRmsDb", "midRmsDb", "sideRmsDb", "peakDb")
NOISE_FIELDS = (
    "equator2RepeatNoise",
    "solsticeRepeatNoise",
)


def response(metric, active, control, engine):
    return active["metrics"][metric][engine] - control["metrics"][metric][engine]


def noise(metric, active, control):
    return sum(
        float(case["metrics"][metric].get(field, 0.0))
        for case in (active, control)
        for field in NOISE_FIELDS)


def check_pair(active, control):
    active_id = active["id"]
    failures = []
    if active["status"] == "blocked" or control["status"] == "blocked":
        raise ValueError(f"{active_id} is blocked.")
    if not active.get("runs", {}).get("exactSolsticeRepeats"):
        raise ValueError(f"{active_id} is not exact across native repeats.")
    if not control.get("runs", {}).get("exactSolsticeRepeats"):
        raise ValueError(
            f"{active['controlCaseId']} is not exact across native repeats.")

    level_errors = {}
    level_limits = {}
    reference_movement = 0.0
    solstice_movement = 0.0
    for metric in LEVEL_METRICS:
        reference = response(metric, active, control, "equator2")
        solstice = response(metric, active, control, "solstice")
        error = abs(reference - solstice)
        limit = LEVEL_DB_LIMIT + noise(metric, active, control)
        if not math.isfinite(reference) or not math.isfinite(solstice):
            failures.append(f"{active_id} has no finite {metric} response.")
        elif error > limit:
            failures.append(
                f"{active_id} {metric} response {error:.8g} exceeds "
                f"{limit:.8g} dB.")
        level_errors[metric] = error
        level_limits[metric] = limit
        if metric == "outputRmsDb":
            reference_movement = reference
            solstice_movement = solstice

    if max(abs(reference_movement), abs(solstice_movement)) < MOVEMENT_DB_FLOOR:
        failures.append(f"{active_id} has no audible control movement.")
    elif (
        active_id not in PITCH_ROUTES
        and reference_movement * solstice_movement < 0.0
    ):
        failures.append(f"{active_id} changes in the wrong direction.")

    onset_reference = response("onsetFrame", active, control, "equator2")
    onset_solstice = response("onsetFrame", active, control, "solstice")
    onset_error = abs(onset_reference - onset_solstice)
    onset_limit = ONSET_FRAME_LIMIT + noise("onsetFrame", active, control)
    if not math.isfinite(onset_reference) or not math.isfinite(onset_solstice):
        failures.append(f"{active_id} has no finite onsetFrame response.")
    elif onset_error > onset_limit:
        failures.append(
            f"{active_id} onset response {onset_error:.8g} exceeds "
            f"{onset_limit:.8g} frames.")

    return {
        "id": active_id,
        "responseErrorsDb": level_errors,
        "responseLimitsDb": level_limits,
        "referenceDirectionDb": reference_movement,
        "solsticeDirectionDb": solstice_movement,
        "onsetErrorFrames": onset_error,
        "onsetLimitFrames": onset_limit,
        "closePass": not failures,
    }, failures


def select_active_ids(cases):
    route_ids = sorted(
        case_id for case_id in cases
        if case_id.startswith("modulation-274-") and case_id.endswith("-active"))
    envelope_ids = sorted(
        case_id for case_id in cases
        if case_id.startswith(("modulation-629-amp-", "modulation-629-env2-"))
        and cases[case_id].get("controlCaseId"))
    if route_ids and envelope_ids:
        raise ValueError("The close campaign contains the #274 and #629 groups.")
    if route_ids:
        if len(route_ids) != 11:
            raise ValueError(
                "The #274 close campaign does not contain 11 active pairs.")
        return route_ids
    if len(envelope_ids) != 12:
        raise ValueError(
            "The #629 close campaign does not contain 12 envelope pairs.")
    return envelope_ids


def check(run_dir):
    campaign = json.loads((run_dir / "campaign.json").read_text(encoding="utf-8"))
    cases = {case["id"]: case for case in campaign["cases"]}
    active_ids = select_active_ids(cases)

    results = []
    failures = []
    close_passes = 0
    for active_id in active_ids:
        active = cases[active_id]
        control = cases[active["controlCaseId"]]
        result, pair_failures = check_pair(active, control)
        failures.extend(pair_failures)
        results.append(result)
        if result["closePass"]:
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
