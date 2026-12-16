"""Compare the original and repeat-adjusted Model Delay limits in one isolated run."""

import argparse
import hashlib
import json
import math
from pathlib import Path


FLOOR = 1 / 32768


def close_metrics(row):
    if (not row["sameInputConstruction"] or not row["inputReadbackMatches"]
            or row["targetLatencyFrames"] != row["dryInputLatencyFrames"]):
        raise ValueError("The inputs and latency must match.")
    first, second = row["audioFiles"]["runs"]
    if not first["solsticeTrimmedSha256"] or first["solsticeTrimmedSha256"] != second["solsticeTrimmedSha256"]:
        raise ValueError("The repeat adjustment requires identical native renders.")
    metrics = {metric["name"]: metric for metric in row["metrics"]}
    reference = 10 ** (metrics["outputRmsDb"]["equator2"] / 20)
    residual = row["residualRms"]
    peak = metrics["peakDb"]["difference"]
    side = metrics["sideRmsDb"]["difference"]
    # The runner adds the silence floor and both repeat gaps. The native gap is zero.
    gap = row["residualTolerance"] - FLOOR
    if not all(math.isfinite(n) and n >= 0 for n in (reference, residual, peak, side, gap)):
        raise ValueError("Invalid delay measurements.")
    limit = max(FLOOR, 0.0316 * reference)
    levels = peak <= 0.5 and side <= 0.5
    return {
        "case": row["case"], "residualRms": residual, "closeLimit": limit,
        "referenceRepeatRms": gap, "deterministicLowerBound": gap / 2,
        "adjustedLimit": gap + limit, "peakDb": peak, "sideRmsDb": side,
        "close": levels and residual <= limit,
        "adjustedClose": levels and residual <= gap + limit,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path, help="Folder with index.json and evidence.jsonl")
    run = parser.parse_args().run
    index = json.loads((run / "index.json").read_bytes())
    evidence = (run / "evidence.jsonl").read_bytes()
    if (index["campaign"] != "model-grain-delay-isolated" or index["schemaVersion"] != 2
            or hashlib.sha256(evidence).hexdigest() != index["evidenceSha256"].lower()):
        raise ValueError("Expected matching isolated delay evidence.")
    rows = [json.loads(line) for line in evidence.decode("utf-8-sig").splitlines() if line.strip()]
    model = [close_metrics(row) for row in rows if row["family"] == "Model Delay"]
    if not model or len(rows) != index["renderedCases"]:
        raise ValueError("Missing Model Delay results.")
    print(json.dumps({
        "modelCases": len(model),
        "close": sum(row["close"] for row in model),
        "adjustedClose": sum(row["adjustedClose"] for row in model),
        "exceptions": [row for row in model if not row["close"] or row["referenceRepeatRms"] > 0],
    }, indent=2))


if __name__ == "__main__":
    main()
