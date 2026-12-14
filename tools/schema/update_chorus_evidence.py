import argparse
import json
from pathlib import Path


START = "<!-- BEGIN GENERATED CHORUS EVIDENCE -->"
END = "<!-- END GENERATED CHORUS EVIDENCE -->"


def case_name(row):
    if row["field"] == "Effect 1 Type":
        return f"Type {row['value']}, defaults"
    return row["field"].removeprefix("Effect 1 Chorus ") + " " + row["value"]


def metric_name(name):
    if name == "onsetFrame":
        return "Onset"
    return name


def generated_section(rows):
    isolated_passes = sum(row["isolatedMetricFailures"] == 0 for row in rows)
    end_to_end_passes = sum(row["endToEndMetricFailures"] == 0 for row in rows)
    onset_passes = sum(row["endToEndOnsetFailures"] == 0 for row in rows)
    full_failures = sum(row["endToEndMetricFailures"] for row in rows)
    lines = [
        START,
        "The [scalar results](chorus-after.jsonl) contain all 13 frozen Chorus cases.",
        "Each row records the complete isolated and end-to-end symmetric metrics from the same generated run.",
        "",
        "| Case | Isolated failures | End-to-end onset | End-to-end metric failures | Worst end-to-end metric |",
        "| --- | ---: | --- | ---: | --- |",
    ]
    for row in rows:
        metrics = row["endToEndMetrics"]
        worst_name, worst = max(
            metrics.items(),
            key=lambda item: item[1]["difference"] / item[1]["tolerance"],
        )
        unit = "frames" if worst_name == "onsetFrame" else "dB"
        lines.append(
            "| {case} | {isolated} | {onset} | {end_to_end} | {metric}: "
            "{difference:.6f} / {tolerance:.6f} {unit} |".format(
                case=case_name(row),
                isolated=row["isolatedMetricFailures"],
                onset="pass" if row["endToEndOnsetFailures"] == 0 else "fail",
                end_to_end=row["endToEndMetricFailures"],
                metric=metric_name(worst_name),
                difference=worst["difference"],
                tolerance=worst["tolerance"],
                unit=unit,
            )
        )
    lines.extend(
        [
            "",
            f"The generated run passes {isolated_passes}/{len(rows)} isolated cases and "
            f"{end_to_end_passes}/{len(rows)} end-to-end cases. Onset passes "
            f"{onset_passes}/{len(rows)}.",
            f"The full end-to-end metric set contains {full_failures} baseline source misses.",
            "The stochastic window metrics use pooled render windows. The test does not treat those windows as independent repeats.",
            END,
        ]
    )
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("evidence", type=Path)
    parser.add_argument("readme", type=Path)
    args = parser.parse_args()

    rows = [
        json.loads(line)
        for line in args.evidence.read_text(encoding="utf-8").splitlines()
        if line
    ]
    if len(rows) != 13:
        raise SystemExit(f"Expected 13 Chorus evidence rows, found {len(rows)}.")
    if len({row["case"] for row in rows}) != len(rows):
        raise SystemExit("Chorus evidence contains duplicate case IDs.")
    if any(
        row.get("schema") != "solstice.chorus-symmetric-evidence"
        or row.get("schemaVersion") != 2
        for row in rows
    ):
        raise SystemExit("Chorus evidence has an unsupported schema.")

    readme = args.readme.read_text(encoding="utf-8")
    start = readme.find(START)
    end = readme.find(END)
    if start < 0 or end < 0 or end < start:
        raise SystemExit("The README has no complete generated Chorus evidence section.")
    end += len(END)
    updated = readme[:start] + generated_section(rows) + readme[end:]
    args.readme.write_text(updated, encoding="utf-8")


if __name__ == "__main__":
    main()
