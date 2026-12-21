#!/usr/bin/env python3
"""Write an HTML report for one run of aligned Equator2 and Solstice WAV pairs.

`solstice_tests_host_differential` writes each campaign run to a new run folder.
The folder holds `index.json`, `campaign.json`, and one subfolder of WAV files
for each rendered case. This tool writes `report.html` in the run folder and an
`analysis.js` file in each case folder. The plots come from the float WAV files.

By default, ffmpeg also encodes a 320 kbps MP3 copy of each WAV file next to
the WAV file, and the players use the MP3 files. The tool then writes the
public-safe bundle `public/`. The bundle has only the rows that use no asset
file, such as a wavetable or a sample instrument, and has no WAV files. Its page
tells how many rows it leaves out and why. All pages use relative paths and open
from disk. The tool writes the bundle only after campaign provenance and row
identities pass validation. Otherwise, it keeps the local WAV report. All of
these files stay in the local run folder. Do not publish them.
"""

import argparse
import array
import hashlib
import cmath
import copy
import json
import math
import operator
import os
import re
import shutil
import struct
import subprocess
import sys
import urllib.parse
from collections import Counter
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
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
PUBLIC_FOLDER = "public"
NOISE_SOURCES = ("white-noise", "pink-noise", "crackle-noise")
ASSET_REASON = "The row uses local asset files, such as a wavetable or a sample instrument."
SOURCE_REASON = "The row uses a source other than generated noise."
UNLISTED_REASON = "The campaign file gives no asset list for the row."
WEB_AUDIO_BITRATE = "320k"
ENGINES = ("equator2", "solstice")
REFERENCE_IDENTITIES = {
    "Equator2.vst3 2.5.2": ("Equator2.vst3", "2.5.2"),
    "ROLI Studio Player.vst3 1.4.1": ("ROLI Studio Player.vst3", "1.4.1"),
}
SHA256_PATTERN = re.compile(r"^[0-9a-fA-F]{64}$")
REVISION_PATTERN = re.compile(r"^[0-9a-fA-F]{40}$")


def read_float_wav_payload(path):
    """Return (sample rate, channels, samples, raw data payload) of a WAV file."""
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
    return sample_rate, channels, values, samples


def read_float_wav(path):
    """Return (sample rate, channels, interleaved float samples) of a WAV file."""
    sample_rate, channels, values, _ = read_float_wav_payload(path)
    return sample_rate, channels, values


def wav_payload_hash(path):
    """Return the SHA-256 of the data payload of one float WAV file."""
    _, _, _, payload = read_float_wav_payload(path)
    return hashlib.sha256(payload).hexdigest().upper()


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
    path = (run_dir / recorded).resolve()
    if run_dir not in path.parents:
        raise ValueError(f"The index refers to a WAV file outside the run folder: {recorded}")
    if not path.is_file():
        raise FileNotFoundError(f"The WAV file is missing: {path}")
    return path


def mp3_path(recorded):
    """Return the path of the MP3 copy of a WAV file. It is in the same folder."""
    return Path(recorded).with_suffix(".mp3")


def public_exclusion(record):
    """Return the reason that the public bundle leaves out a campaign row, or None.

    Only a row with an empty asset list and a generated noise source goes into
    the bundle, so a row with an unknown source stays out.
    """
    assets = record.get("assets")
    if not isinstance(assets, list):
        return UNLISTED_REASON
    if assets:
        return ASSET_REASON
    if record.get("source") not in NOISE_SOURCES:
        return SOURCE_REASON
    return None


def require_sha256(value, label):
    if not isinstance(value, str) or SHA256_PATTERN.fullmatch(value) is None:
        raise ValueError(f"{label} is not a SHA-256 identity.")
    return value.upper()


def validate_campaign_provenance(provenance):
    """Validate campaign provenance and return its runner SHA-256."""
    if not isinstance(provenance, dict):
        raise ValueError("The campaign provenance is missing or invalid.")
    revision = provenance.get("sourceRevision")
    if not isinstance(revision, str) or REVISION_PATTERN.fullmatch(revision) is None:
        raise ValueError("The campaign provenance has no valid source revision.")
    if not isinstance(provenance.get("sourceDirty"), bool):
        raise ValueError("The campaign provenance has no valid dirty state.")
    require_sha256(provenance.get("manifestSha256"), "The campaign manifest hash")
    runner = require_sha256(provenance.get("runnerSha256"), "The campaign runner hash")
    if provenance.get("build") != "built-from-source":
        raise ValueError("The campaign provenance does not record a source build.")
    return runner


def validate_engine_identities(row_id, reference_engine, reference, runner, expected_runner,
                               reference_hashes):
    """Validate one row's exact reference identity and source-built runner hash."""
    expected = (
        REFERENCE_IDENTITIES.get(reference_engine)
        if isinstance(reference_engine, str) else None)
    if expected is None:
        raise ValueError(f"{row_id} has no allowed reference engine identity.")
    if not isinstance(reference, dict):
        raise ValueError(f"{row_id} has no reference engine details.")
    if (reference.get("plugin"), reference.get("version")) != expected:
        raise ValueError(f"{row_id} reference details do not match its identity.")
    reference_hash = require_sha256(
        reference.get("vst3Sha256"), f"{row_id} reference VST3 hash")
    previous_hash = reference_hashes.setdefault(reference_engine, reference_hash)
    if previous_hash != reference_hash:
        raise ValueError(f"{row_id} changes the reference VST3 identity within the campaign.")
    actual_runner = require_sha256(runner, f"{row_id} runner hash")
    if actual_runner != expected_runner:
        raise ValueError(f"{row_id} runner hash does not match campaign provenance.")


def find_ffmpeg(path=None):
    """Return the ffmpeg executable. Raise FileNotFoundError if it is not available."""
    found = shutil.which(str(path or "ffmpeg"))
    if found:
        return found
    problem = f"{path} is not an executable file" if path else "ffmpeg is not on PATH"
    raise FileNotFoundError(
        f"{problem}. Install ffmpeg or pass --ffmpeg PATH. The players and the public bundle "
        "use MP3 copies of the WAV files. Use --no-web-audio to write only the local report.")


def mp3_encoder(ffmpeg):
    """Return a function that encodes one WAV file to a 320 kbps MP3 file with ffmpeg."""
    def encode(source, target):
        result = subprocess.run(
            [ffmpeg, "-nostdin", "-v", "error", "-y", "-i", str(source),
             "-codec:a", "libmp3lame", "-b:a", WEB_AUDIO_BITRATE, str(target)],
            capture_output=True, text=True, check=False)
        if result.returncode != 0:
            raise RuntimeError(f"ffmpeg cannot encode {source}: {result.stderr.strip()}")
    return encode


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


def validate_index_runs(entry, record):
    items = entry.get("runs") or []
    numbers = [int(item["run"]) for item in items]
    expected_numbers = list(range(1, len(items) + 1))
    if numbers != expected_numbers:
        raise ValueError(
            f"{entry['caseId']} WAV run numbers are not exactly 1..N.")
    if entry.get("pairCount") != len(items):
        raise ValueError(f"{entry['caseId']} WAV pairCount does not match its runs.")
    campaign_runs = record.get("runs") or {}
    expected_pairs = (
        min(len(campaign_runs.get(engine) or []) for engine in ENGINES)
        if campaign_runs else 0
    )
    if len(items) != expected_pairs:
        raise ValueError(
            f"{entry['caseId']} has {len(items)} WAV pairs, expected {expected_pairs}.")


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


def new_case(entry, record, listening_only=False):
    metrics = entry.get("metrics") or {}
    failure = entry.get("firstFailure") or None
    status = entry["status"]
    kind = entry.get("kind", "case")
    engines = record.get("engines")
    if not isinstance(engines, dict):
        engines = {}
    reference = engines.get("equator2")
    if not isinstance(reference, dict):
        reference = {}
    solstice = engines.get("solstice")
    if not isinstance(solstice, dict):
        solstice = {}
    return {
        "id": entry["caseId"],
        "kind": kind,
        "position": entry.get("position"),
        "family": entry.get("family"),
        "status": "listening-only" if listening_only else status,
        "outcome": "listening-only" if listening_only else (
            "pass" if status in PASS_STATUSES else status),
        "firstFailure": failure,
        "firstFailedMetric": first_failed_metric(failure, metrics),
        "metrics": metric_rows(metrics),
        "source": record.get("source"),
        "referenceEngine": record.get("referenceEngine"),
        "reference": reference,
        "runnerSha256": solstice.get("runnerSha256"),
        "stochastic": record.get("stochastic"),
        "independentStochasticRepeats": record.get("independentStochasticRepeats"),
        "statisticalBasis": (record.get("runs") or {}).get("statisticalBasis"),
        "fieldIds": record.get("fieldIds") or [],
        "controlCaseId": record.get("controlCaseId"),
        "audibleChange": record.get("audibleChange"),
        "presetSha256": (record.get("preset") or {}).get("sha256"),
        "exactSolsticeRepeats": (record.get("runs") or {}).get("exactSolsticeRepeats"),
        "audio": record.get("audio") or {},
        "publicExclusion": public_exclusion(record),
        "analysis": None,
        "runs": [],
    }


def status_counts(cases):
    counts = {status: 0 for status in STATUSES}
    for case in cases:
        counts[case["status"]] = counts.get(case["status"], 0) + 1
    return counts


def public_summary(cases):
    reasons = Counter(case["publicExclusion"] for case in cases if case["publicExclusion"])
    excluded = sum(reasons.values())
    return {
        "included": len(cases) - excluded,
        "excluded": excluded,
        "reasons": [{"reason": reason, "count": count} for reason, count in reasons.items()],
    }


def validate_public_report(report):
    """Validate all evidence needed before writing a public bundle."""
    expected_runner = validate_campaign_provenance(report.get("provenance"))
    reference_hashes = {}
    for case in report.get("cases") or []:
        if case.get("publicExclusion") is not None:
            continue
        validate_engine_identities(
            case.get("id"), case.get("referenceEngine"), case.get("reference"),
            case.get("runnerSha256"), expected_runner, reference_hashes)


def set_web_audio_links(report, run_dir):
    for case in report["cases"]:
        for run in case["runs"]:
            for engine in ENGINES:
                path = run_dir / mp3_path(run[engine]["file"])
                run[engine]["mp3"] = href(path, run_dir)


def build_report(run_dir, workers=None, web_audio=False):
    """Join index.json and campaign.json, and write the analysis file of each case.

    With `web_audio`, the players use the MP3 copies next to the WAV files, and
    the data tells which rows the public bundle has. `encode_mp3s` writes the
    MP3 files.
    """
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
    listening_only = campaign.get("mode") == "musical"
    if listening_only:
        web_audio = False
    anchors = campaign.get("anchors") or []
    meta = (index["sampleRate"], index["channels"], index["frames"])

    cases, jobs = [], []
    for entry in index.get("cases", []):
        record = campaign_record(entry, records, anchors)
        validate_index_runs(entry, record)
        case = new_case(entry, record, listening_only)
        runs = record.get("runs") or {}
        pairs = []
        for item in sorted(entry.get("runs") or [], key=lambda value: int(value["run"])):
            run = int(item["run"])
            recorded = {"equator2": item["equator2A"], "solstice": item["solsticeB"]}
            audio = {engine: resolve_audio(recorded[engine], run_dir) for engine in ENGINES}
            files = {"run": run, "folder": href(audio["equator2"].parent, run_dir) + "/"}
            for engine in ENGINES:
                payload_hash = item.get(f"{engine}TrimmedSha256")
                actual_hash = wav_payload_hash(audio[engine])
                if payload_hash != actual_hash:
                    raise ValueError(
                        f"{audio[engine]} payload SHA-256 does not match the index.")
                files[engine] = dict(run_record(runs, engine, run), file=recorded[engine],
                                     trimmedAudioSha256=payload_hash,
                                     href=href(audio[engine], run_dir),
                                     mp3=None)
            case["runs"].append(files)
            pairs.append((run, str(audio["equator2"]), str(audio["solstice"])))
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

    links = {"index": href(index_path, run_dir), "campaign": href(campaign_path, run_dir)}
    links.update({name: href(path, run_dir) for name, path in SOURCE_LINKS.items()})
    result = {
        "format": INDEX_FORMAT,
        "edition": "local",
        "mode": campaign.get("mode") or "parity",
        "runId": index.get("runId"),
        "sampleRate": index["sampleRate"],
        "channels": index["channels"],
        "frames": index["frames"],
        "campaignCaseCount": campaign.get("caseCount"),
        "provenance": campaign.get("provenance") or {},
        "counts": status_counts(cases),
        "expectedPairs": index.get("expectedPairs"),
        "completedPairs": index.get("completedPairs"),
        "minimumPairs": index.get("minimumPairs"),
        "public": None,
        "links": links,
        "cases": cases,
    }
    if web_audio:
        try:
            validate_public_report(result)
        except ValueError:
            return result
        set_web_audio_links(result, run_dir)
        result["public"] = public_summary(cases)
    return result


def render_html(report):
    # Escape "<" so that a string in the data cannot close the script element.
    data = json.dumps(report, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
    data = data.replace("<", "\\u003c")
    template = TEMPLATE.read_text(encoding="utf-8")
    if template.count(DATA_MARKER) != 1:
        raise ValueError(f"{TEMPLATE} must contain {DATA_MARKER} one time.")
    return template.replace(DATA_MARKER, data)


def public_data(report):
    """Return the data of the public bundle: rows without asset files and no WAV links."""
    validate_public_report(report)
    public = copy.deepcopy(report)
    public["edition"] = "public"
    public["links"] = {}
    public["cases"] = [case for case in public["cases"] if case["publicExclusion"] is None]
    public["counts"] = status_counts(public["cases"])
    for case in public["cases"]:
        for run in case["runs"]:
            run["folder"] = None
            for engine in ENGINES:
                run[engine]["href"] = None
                run[engine]["file"] = mp3_path(run[engine]["file"]).as_posix()
    return public


def encode_mp3s(run_dir, report, encoder, workers=None):
    """Write the MP3 copy of each WAV file of the report next to the WAV file.

    `encoder(source, target)` writes the MP3 copy of one WAV file.
    """
    run_dir = Path(run_dir).resolve()
    jobs = [(run_dir / run[engine]["file"], run_dir / mp3_path(run[engine]["file"]))
            for case in report["cases"] for run in case["runs"] for engine in ENGINES]
    with ThreadPoolExecutor(max_workers=workers or os.cpu_count()) as pool:
        list(pool.map(lambda job: encoder(*job), jobs))


def remove_public(run_dir):
    public_dir = Path(run_dir).resolve() / PUBLIC_FOLDER
    if public_dir.exists():
        shutil.rmtree(public_dir)


def write_public(run_dir, report):
    """Write the public bundle of a run again and return the path of its index.html.

    The bundle has index.html and the analysis and MP3 files of the rows that use
    no asset file. Call `encode_mp3s` first.
    """
    run_dir = Path(run_dir).resolve()
    public_dir = run_dir / PUBLIC_FOLDER
    remove_public(run_dir)
    public = public_data(report)
    public_dir.mkdir()
    for case in public["cases"]:
        links = [case["analysis"]] + [run[engine]["mp3"]
                                      for run in case["runs"] for engine in ENGINES]
        for link in filter(None, links):
            relative = Path(urllib.parse.unquote(link))
            (public_dir / relative).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(run_dir / relative, public_dir / relative)
    output = public_dir / "index.html"
    output.write_text(render_html(public), encoding="utf-8", newline="\n")
    return output


def write_report(run_dir, workers=None, encoder=None):
    """Write report.html in the run folder. Return its path, the bundle path, and the data.

    With `encoder`, valid evidence also gets MP3 copies and a public bundle.
    Without it, or with invalid evidence, the players use the WAV files.
    """
    run_dir = Path(run_dir)
    if run_dir.name == "index.json":
        run_dir = run_dir.parent
    remove_public(run_dir)
    campaign = load_json(Path(run_dir) / "campaign.json")
    listening_only = campaign.get("mode") == "musical"
    if listening_only:
        encoder = None
    report = build_report(run_dir, workers, web_audio=encoder is not None)
    public = None
    if encoder and report["public"] is not None:
        encode_mp3s(run_dir, report, encoder, workers)
        public = write_public(run_dir, report)
    output = run_dir.resolve() / "report.html"
    output.write_text(render_html(report), encoding="utf-8", newline="\n")
    return output, public, report


def summary(report):
    pairs = sum(len(case["runs"]) for case in report["cases"])
    without = sum(1 for case in report["cases"] if not case["runs"])
    text = f"Rows: {len(report['cases'])}. WAV pairs: {pairs}. Rows without WAV: {without}."
    if report["public"]:
        text += (f" Public bundle rows: {report['public']['included']}."
                 f" Rows left out: {report['public']['excluded']}.")
    return text


def add_web_audio_arguments(parser):
    parser.add_argument("--ffmpeg", help="ffmpeg executable (default: ffmpeg on PATH)")
    parser.add_argument("--no-web-audio", action="store_true",
                        help="do not write MP3 copies or the public bundle; the players use WAV")


def web_audio_encoder(arguments, parser):
    """Return the MP3 encoder of the arguments, or None with --no-web-audio."""
    if arguments.no_web_audio:
        return None
    try:
        return mp3_encoder(find_ffmpeg(arguments.ffmpeg))
    except FileNotFoundError as error:
        parser.error(str(error))


def print_outputs(output, public, report):
    print(f"Report: {output}")
    if public:
        print(f"Public bundle: {public}")
    print(summary(report))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("run", help="run folder that contains index.json and campaign.json")
    parser.add_argument("--workers", type=int, default=None,
                        help="number of analysis and encoder processes (default: one for each CPU)")
    add_web_audio_arguments(parser)
    arguments = parser.parse_args(argv)
    run_dir = Path(arguments.run)
    if run_dir.name == "index.json":
        run_dir = run_dir.parent
    campaign = load_json(run_dir / "campaign.json")
    encoder = (
        None if campaign.get("mode") == "musical"
        else web_audio_encoder(arguments, parser))
    print_outputs(*write_report(arguments.run, arguments.workers, encoder))
    return 0


if __name__ == "__main__":
    sys.exit(main())
