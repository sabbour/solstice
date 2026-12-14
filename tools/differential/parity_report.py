#!/usr/bin/env python3
"""Write a local HTML report for one run of aligned Equator2 and Solstice WAV pairs.

`solstice_tests_host_differential` writes each campaign run to a new run folder.
The folder holds `index.json`, `campaign.json`, and one subfolder of WAV files
for each rendered case. This tool writes `report.html` in the run folder and an
`analysis.js` file in each case folder. The page refers to all files by relative
paths, so it opens from disk without a network service.
"""

import argparse
import array
import cmath
import json
import math
import operator
import os
import struct
import sys
import urllib.parse
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path


REPO = Path(__file__).resolve().parents[2]
TEMPLATE = Path(__file__).with_name("parity_report.html")
DATA_MARKER = "__REPORT_DATA__"
INDEX_FORMAT = "aligned-float32-wav-pairs-v2"
CAMPAIGN_SCHEMA = "solstice.differential-campaign"
ANALYSIS_FILE = "analysis.js"
ANALYSIS_CALLBACK = "parityAnalysis"
PASS_STATUSES = ("silence-pass", "metric-pass", "audible-pass")
STATUSES = PASS_STATUSES + ("mismatch", "blocked", "anchor")
SOURCE_LINKS = {
    "design": REPO / "docs/design/differential-parity.md",
    "manifest": REPO / "tests/host/DifferentialCampaign.cpp",
    "harness": REPO / "tests/host/DifferentialProof.cpp",
}
WAVEFORM_COLUMNS = 600
SPECTRUM_WINDOW = 4096
SPECTRUM_MAX_WINDOWS = 12
LEVEL_FLOOR_DB = -140.0
WAVE_FORMAT_IEEE_FLOAT = 3


def read_float_wav(path):
    """Return (sample rate, channels, interleaved float samples) of a WAV file."""
    data = Path(path).read_bytes()
    if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"{path} is not a RIFF WAVE file.")
    fmt = None
    samples = None
    offset = 12
    while offset + 8 <= len(data):
        chunk_id = data[offset:offset + 4]
        (size,) = struct.unpack_from("<I", data, offset + 4)
        body = data[offset + 8:offset + 8 + size]
        if chunk_id == b"fmt " and len(body) >= 16:
            fmt = struct.unpack_from("<HHIIHH", body)
        elif chunk_id == b"data":
            samples = body
        offset += 8 + size + (size & 1)
    if fmt is None or samples is None:
        raise ValueError(f"{path} has no fmt or data chunk.")
    encoding, channels, sample_rate, _, _, bits = fmt
    if encoding != WAVE_FORMAT_IEEE_FLOAT or bits != 32:
        raise ValueError(f"{path} is not 32-bit float audio.")
    values = array.array("f")
    values.frombytes(samples[: len(samples) - len(samples) % 4])
    if sys.byteorder != "little":
        values.byteswap()
    return sample_rate, channels, values


def waveform(samples, channels, columns):
    """Return the minimum and maximum sample of each column over all channels."""
    frames = len(samples) // channels
    columns = max(1, min(columns, frames))
    minimum, maximum = [], []
    for column in range(columns):
        begin = column * frames // columns * channels
        end = (column + 1) * frames // columns * channels
        part = samples[begin:end]
        minimum.append(round(min(part), 5))
        maximum.append(round(max(part), 5))
    return {"min": minimum, "max": maximum}


def level_db(mean_square):
    if mean_square <= 0.0:
        return LEVEL_FLOOR_DB
    return max(LEVEL_FLOOR_DB, 10.0 * math.log10(mean_square))


def rms_db(samples):
    if not samples:
        return LEVEL_FLOOR_DB
    return level_db(sum(map(operator.mul, samples, samples)) / len(samples))


def peak_db(samples):
    if not samples:
        return LEVEL_FLOOR_DB
    peak = max(max(samples), -min(samples))
    return level_db(peak * peak)


_TWIDDLES = {}


def fft(values):
    """Return the discrete Fourier transform of a list with a power-of-two length."""
    count = len(values)
    if count == 1:
        return list(values)
    even = fft(values[0::2])
    odd = fft(values[1::2])
    twiddles = _TWIDDLES.get(count)
    if twiddles is None:
        twiddles = [cmath.exp(-2j * math.pi * k / count) for k in range(count // 2)]
        _TWIDDLES[count] = twiddles
    turned = [twiddle * value for twiddle, value in zip(twiddles, odd)]
    return ([left + right for left, right in zip(even, turned)]
            + [left - right for left, right in zip(even, turned)])


def third_octave_centers(sample_rate):
    centers = []
    for index in range(-15, 14):
        center = 1000.0 * 2.0 ** (index / 3.0)
        if center * 2.0 ** (1.0 / 6.0) < sample_rate / 2.0:
            centers.append(center)
    return centers


def spectrum(samples, channels, sample_rate):
    """Return mid-signal third-octave levels in dBFS over evenly spaced Hann windows."""
    size = SPECTRUM_WINDOW
    frames = len(samples) // channels
    centers = third_octave_centers(sample_rate)
    frequencies = [round(center, 1) for center in centers]
    available = frames // size
    if available == 0 or channels != 2:
        return {"frequencies": frequencies, "levels": []}
    count = min(SPECTRUM_MAX_WINDOWS, available)
    starts = [index * available // count * size for index in range(count)]
    hann = [0.5 - 0.5 * math.cos(2.0 * math.pi * n / size) for n in range(size)]
    window_power = sum(value * value for value in hann)
    bins = [0.0] * (size // 2)
    for start in starts:
        left = samples[start * 2:(start + size) * 2:2]
        right = samples[start * 2 + 1:(start + size) * 2:2]
        mid = [(l + r) * 0.5 * w for l, r, w in zip(left, right, hann)]
        transformed = fft(mid)
        for index in range(1, size // 2):
            value = transformed[index]
            bins[index] += value.real * value.real + value.imag * value.imag
    # One-sided Parseval scaling makes the sum of all bands equal the mean square.
    scale = 2.0 / (size * window_power * count)
    resolution = sample_rate / size
    levels = []
    for center in centers:
        first = max(1, math.ceil(center * 2.0 ** (-1.0 / 6.0) / resolution))
        last = min(size // 2 - 1, math.floor(center * 2.0 ** (1.0 / 6.0) / resolution))
        if last < first:
            levels.append(None)
        else:
            levels.append(round(level_db(sum(bins[first:last + 1]) * scale), 2))
    return {"frequencies": frequencies, "levels": levels}


def href(target, base):
    """Return a link from directory `base` to `target`. It is relative on one drive."""
    try:
        relative = os.path.relpath(target, base)
    except ValueError:
        return Path(target).resolve().as_uri()
    return urllib.parse.quote(Path(relative).as_posix())


def resolve_audio(recorded, run_dir):
    path = run_dir / recorded
    if not path.is_file():
        raise FileNotFoundError(f"The WAV file is missing: {path}")
    return path


def first_failed_metric(failure, metrics):
    if failure and failure.get("stage") == "metric" and failure.get("message") in metrics:
        return failure["message"]
    for name, metric in metrics.items():
        if isinstance(metric, dict) and metric.get("matches") is False:
            return name
    return None


def metric_rows(metrics):
    return [
        {
            "name": name,
            "kind": metric.get("kind"),
            "equator2": metric.get("equator2"),
            "solstice": metric.get("solstice"),
            "difference": metric.get("difference"),
            "tolerance": metric.get("tolerance"),
            "matches": metric.get("matches"),
        }
        for name, metric in metrics.items()
        if isinstance(metric, dict)
    ]


def run_record(runs, engine, run):
    records = runs.get(engine) or []
    if not 0 < run <= len(records):
        return {}
    record = records[run - 1]
    return {
        "renderSha256": record.get("audioSha256"),
        "latencyFrames": record.get("latencyFrames"),
        "peak": record.get("peak"),
    }


def analyze_pair(equator2_path, solstice_path, meta):
    sample_rate, channels, frames = meta
    pair = []
    for path in (equator2_path, solstice_path):
        rate, count, samples = read_float_wav(path)
        if rate != sample_rate or count != channels:
            raise ValueError(f"{path} does not use the sample rate and channels of the index.")
        if len(samples) != frames * channels:
            raise ValueError(f"{path} does not have {frames} frames.")
        pair.append(samples)
    equator2, solstice = pair
    residual = array.array("f", map(operator.sub, equator2, solstice))
    a_spectrum = spectrum(equator2, channels, sample_rate)
    b_spectrum = spectrum(solstice, channels, sample_rate)
    return {
        "waveform": {
            "a": waveform(equator2, channels, WAVEFORM_COLUMNS),
            "b": waveform(solstice, channels, WAVEFORM_COLUMNS),
            "residual": waveform(residual, channels, WAVEFORM_COLUMNS),
        },
        "levels": {
            "aRmsDb": round(rms_db(equator2), 3),
            "bRmsDb": round(rms_db(solstice), 3),
            "aPeakDb": round(peak_db(equator2), 3),
            "bPeakDb": round(peak_db(solstice), 3),
            "residualRmsDb": round(rms_db(residual), 3),
        },
        "spectrum": {
            "frequencies": a_spectrum["frequencies"],
            "a": a_spectrum["levels"],
            "b": b_spectrum["levels"],
        },
    }


def write_analysis(job):
    """Write the plot data of one case as a script that the report loads on demand."""
    case_id, output, pairs, meta = job
    runs = [dict(run=run, **analyze_pair(equator2, solstice, meta))
            for run, equator2, solstice in pairs]
    payload = json.dumps(runs, separators=(",", ":"), allow_nan=False)
    Path(output).write_text(
        f"window.{ANALYSIS_CALLBACK}({json.dumps(case_id)},{payload});\n",
        encoding="ascii", newline="\n")
    return output


def load_json(path):
    return json.loads(Path(path).read_text(encoding="utf-8"))


def campaign_record(entry, cases, anchors):
    if entry.get("kind", "case") == "anchor":
        number = entry["caseId"].rsplit("-", 1)[-1]
        if not number.isdigit() or not 0 < int(number) <= len(anchors):
            raise ValueError(f"The campaign file has no anchor run {entry['caseId']}.")
        return anchors[int(number) - 1]
    record = cases.get(entry["caseId"])
    if record is None:
        raise ValueError(f"The campaign file has no case {entry['caseId']}.")
    if record.get("status") != entry.get("status"):
        raise ValueError(
            f"The campaign file and the index give different outcomes for {entry['caseId']}."
        )
    return record


def new_case(entry, record):
    metrics = entry.get("metrics") or {}
    failure = entry.get("firstFailure") or None
    status = entry["status"]
    kind = entry.get("kind", "case")
    return {
        "id": entry["caseId"],
        "kind": kind,
        "position": entry.get("position"),
        "family": entry.get("family"),
        "status": status,
        "outcome": "pass" if status in PASS_STATUSES else status,
        "firstFailure": failure,
        "firstFailedMetric": first_failed_metric(failure, metrics),
        "metrics": metric_rows(metrics),
        "source": record.get("source"),
        "stochastic": record.get("stochastic"),
        "fieldIds": record.get("fieldIds") or [],
        "controlCaseId": record.get("controlCaseId"),
        "audibleChange": record.get("audibleChange"),
        "presetSha256": (record.get("preset") or {}).get("sha256"),
        "exactSolsticeRepeats": (record.get("runs") or {}).get("exactSolsticeRepeats"),
        "audio": record.get("audio") or {},
        "analysis": None,
        "runs": [],
    }


def build_report(run_dir, workers=None):
    """Join index.json and campaign.json, and write the analysis file of each case."""
    run_dir = Path(run_dir).resolve()
    index_path = run_dir / "index.json"
    index = load_json(index_path)
    if index.get("format") != INDEX_FORMAT:
        raise ValueError(f"{index_path} does not use format {INDEX_FORMAT}.")
    campaign_path = run_dir / index.get("campaign", "campaign.json")
    campaign = load_json(campaign_path)
    if campaign.get("schema") != CAMPAIGN_SCHEMA:
        raise ValueError(f"{campaign_path} is not a {CAMPAIGN_SCHEMA} file.")
    records = {case["id"]: case for case in campaign.get("cases", [])}
    anchors = campaign.get("anchors") or []
    meta = (index["sampleRate"], index["channels"], index["frames"])

    cases, jobs = [], []
    for entry in index.get("cases", []):
        record = campaign_record(entry, records, anchors)
        case = new_case(entry, record)
        runs = record.get("runs") or {}
        pairs = []
        for item in sorted(entry.get("runs") or [], key=lambda value: int(value["run"])):
            run = int(item["run"])
            equator2 = resolve_audio(item["equator2A"], run_dir)
            solstice = resolve_audio(item["solsticeB"], run_dir)
            case["runs"].append({
                "run": run,
                "equator2": dict(run_record(runs, "equator2", run),
                                 href=href(equator2, run_dir), file=item["equator2A"]),
                "solstice": dict(run_record(runs, "solstice", run),
                                 href=href(solstice, run_dir), file=item["solsticeB"]),
                "folder": href(equator2.parent, run_dir) + "/",
            })
            pairs.append((run, str(equator2), str(solstice)))
        if pairs:
            output = Path(pairs[0][1]).parent / ANALYSIS_FILE
            case["analysis"] = href(output, run_dir)
            jobs.append((case["id"], str(output), pairs, meta))
        cases.append(case)

    if workers == 1 or len(jobs) < 2:
        for job in jobs:
            write_analysis(job)
    else:
        with ProcessPoolExecutor(max_workers=workers) as pool:
            list(pool.map(write_analysis, jobs))

    counts = {status: 0 for status in STATUSES}
    for case in cases:
        counts[case["status"]] = counts.get(case["status"], 0) + 1
    links = {"index": href(index_path, run_dir), "campaign": href(campaign_path, run_dir)}
    links.update({name: href(path, run_dir) for name, path in SOURCE_LINKS.items()})
    return {
        "format": INDEX_FORMAT,
        "runId": index.get("runId"),
        "sampleRate": index["sampleRate"],
        "channels": index["channels"],
        "frames": index["frames"],
        "campaignCaseCount": campaign.get("caseCount"),
        "counts": counts,
        "links": links,
        "cases": cases,
    }


def render_html(report):
    # Escape "<" so that a string in the data cannot close the script element.
    data = json.dumps(report, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
    data = data.replace("<", "\\u003c")
    template = TEMPLATE.read_text(encoding="utf-8")
    if template.count(DATA_MARKER) != 1:
        raise ValueError(f"{TEMPLATE} must contain {DATA_MARKER} one time.")
    return template.replace(DATA_MARKER, data)


def write_report(run_dir, workers=None):
    """Write report.html in the run folder and return its path and data."""
    run_dir = Path(run_dir)
    if run_dir.name == "index.json":
        run_dir = run_dir.parent
    report = build_report(run_dir, workers)
    output = run_dir.resolve() / "report.html"
    output.write_text(render_html(report), encoding="utf-8", newline="\n")
    return output, report


def summary(report):
    pairs = sum(len(case["runs"]) for case in report["cases"])
    without = sum(1 for case in report["cases"] if not case["runs"])
    return f"Rows: {len(report['cases'])}. WAV pairs: {pairs}. Rows without WAV: {without}."


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("run", help="run folder that contains index.json and campaign.json")
    parser.add_argument("--workers", type=int, default=None,
                        help="number of analysis processes (default: one for each CPU)")
    arguments = parser.parse_args(argv)
    output, report = write_report(arguments.run, arguments.workers)
    print(f"Report: {output}")
    print(summary(report))
    return 0


if __name__ == "__main__":
    sys.exit(main())
