#!/usr/bin/env python3
"""Run the real-host differential campaign and write its listening reports.

This is the one command for every campaign run. It builds the runner, records
the source and executable hashes, and validates the full result. The default
run has 42 cases. `--filter chorus` selects 13 frozen Chorus cases. `--filter
"Room Reverb"` selects 13 frozen Room cases. Each
run writes a new folder `<root>/<UTC time>Z-<Git revision>` with aligned WAV
pairs, `index.json`, `campaign.json`, and `report.html`. The WAV files stay on
the local computer. Do not commit or upload them.

By default, ffmpeg also writes a 320 kbps MP3 copy of each WAV file for the
players, and the tool writes the public-safe bundle `public/`. The bundle has
only the rows that use no asset file. These files also stay on the local
computer. A proof validation error keeps the local WAV report and writes no
MP3 or public bundle. Do not publish the files.
"""

import argparse
import datetime
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

import parity_report


REPO = Path(__file__).resolve().parents[2]
DEFAULT_EXE = REPO / "build/x64-release/tests/host/solstice_tests_host_differential.exe"
DEFAULT_ROOT = Path.home() / "Documents" / "SolsticeParityWavs"
CAMPAIGN_TEST = "--test-case=run the cross-family differential campaign"
MANIFEST_FILES = (
    REPO / "tests/host/DifferentialCampaign.cpp",
    REPO / "tests/host/DifferentialCampaign.h",
)
EXPECTED_CASE_IDS = (
    "source-wavetable-digital",
    "source-sampler-nylon-guitar",
    "source-noise-white",
    "pink-noise-dry-strike",
    "source-noise-crackle",
    "source-granular-textures",
    "filter-lp12",
    "filter-lp24",
    "filter-bp",
    "filter-notch",
    "filter-hp12",
    "filter-hp24",
    "filter-comb",
    "filter-sv-lp12",
    "filter-sv-bp12",
    "filter-sv-hp12",
    "filter-sv-lp24",
    "filter-sv-bp24",
    "filter-sv-hp24",
    "filter-saturation",
    "filter-wavefolder",
    "routing-direct-dry",
    "routing-filter-1-dry",
    "routing-filter-2-dry",
    "routing-fx1-parallel",
    "routing-fx2-parallel",
    "routing-fx1-to-fx2-mixed",
    "effect-bitcrusher",
    "effect-simple-distortion",
    "effect-equalizer",
    "effect-filter",
    "effect-utility-gain",
    "modulation-amp-envelope-output",
    "modulation-macro-1",
    "modulation-macro-2",
    "modulation-macro-3",
    "modulation-macro-4",
    "modulation-macro-5",
    "mpe-strike-amp-envelope",
    "mpe-glide-source-pitch",
    "global-preset-level",
    "global-master-level",
)
EXPECTED_CHORUS_CASE_IDS = (
    "Chorus/slot-1/Effect 1 Type/4",
    "Chorus/slot-1/Effect 1 Chorus Depth/0",
    "Chorus/slot-1/Effect 1 Chorus Depth/0.5",
    "Chorus/slot-1/Effect 1 Chorus Depth/1",
    "Chorus/slot-1/Effect 1 Chorus Speed/0",
    "Chorus/slot-1/Effect 1 Chorus Speed/0.5",
    "Chorus/slot-1/Effect 1 Chorus Speed/1",
    "Chorus/slot-1/Effect 1 Chorus Stereo Width/0",
    "Chorus/slot-1/Effect 1 Chorus Stereo Width/0.5",
    "Chorus/slot-1/Effect 1 Chorus Stereo Width/1",
    "Chorus/slot-1/Effect 1 Chorus Dry / Wet/0",
    "Chorus/slot-1/Effect 1 Chorus Dry / Wet/0.5",
    "Chorus/slot-1/Effect 1 Chorus Dry / Wet/1",
)
EXPECTED_ROOM_REVERB_CASE_IDS = (
    "Room Reverb/slot-1/Effect 1 Type/8",
    "Room Reverb/slot-1/Effect 1 Room Reverb Delay/0",
    "Room Reverb/slot-1/Effect 1 Room Reverb Delay/0.5",
    "Room Reverb/slot-1/Effect 1 Room Reverb Delay/1",
    "Room Reverb/slot-1/Effect 1 Room Reverb Size/0",
    "Room Reverb/slot-1/Effect 1 Room Reverb Size/0.5",
    "Room Reverb/slot-1/Effect 1 Room Reverb Size/1",
    "Room Reverb/slot-1/Effect 1 Room Reverb Damping/0",
    "Room Reverb/slot-1/Effect 1 Room Reverb Damping/0.5",
    "Room Reverb/slot-1/Effect 1 Room Reverb Damping/1",
    "Room Reverb/slot-1/Effect 1 Room Reverb Dry / Wet/0",
    "Room Reverb/slot-1/Effect 1 Room Reverb Dry / Wet/0.5",
    "Room Reverb/slot-1/Effect 1 Room Reverb Dry / Wet/1",
)
EXPECTED_ANCHORS = (
    ("anchor-wavetable-default", 0),
    ("anchor-wavetable-default", 10),
    ("anchor-wavetable-default", 20),
    ("anchor-wavetable-default", 30),
    ("anchor-wavetable-default", 40),
    ("anchor-wavetable-default", 42),
)
EXPECTED_STATUS_COUNTS = {
    "silence-pass": 1,
    "metric-pass": 13,
    "audible-pass": 28,
    "mismatch": 0,
    "blocked": 0,
}
EXPECTED_PAIR_COUNT = 136


def git(*arguments):
    result = subprocess.run(["git", "-C", str(REPO), *arguments],
                            capture_output=True, text=True, check=False)
    return result.stdout.strip() if result.returncode == 0 else None


def run_id(now=None):
    """Return a folder name from the UTC time and the Git revision of this worktree."""
    now = now or datetime.datetime.now(datetime.timezone.utc)
    revision = git("rev-parse", "--short=12", "HEAD") or "no-git"
    if git("status", "--porcelain", "--untracked-files=no"):
        revision += "-dirty"
    return f"{now:%Y%m%d-%H%M%S}Z-{revision}"


def campaign_environment(base, root, identifier, case_filter):
    """Return the environment of one run. Without a filter, the run has all cases."""
    environment = dict(base)
    environment["SOLSTICE_DIFFERENTIAL_EXPORT_ROOT"] = str(root)
    environment["SOLSTICE_DIFFERENTIAL_RUN_ID"] = identifier
    environment.pop("SOLSTICE_DIFFERENTIAL_FILTER", None)
    if case_filter:
        environment["SOLSTICE_DIFFERENTIAL_FILTER"] = case_filter
    return environment


def file_hash(path):
    digest = hashlib.sha256()
    digest.update(Path(path).read_bytes())
    return digest.hexdigest().upper()


def manifest_hash():
    digest = hashlib.sha256()
    for path in MANIFEST_FILES:
        digest.update(path.relative_to(REPO).as_posix().encode())
        digest.update(b"\0")
        digest.update(path.read_bytes())
    return digest.hexdigest().upper()


def build_runner():
    command = [
        "powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
        "-File", str(REPO / "tools/dev.ps1"), "build", "-Preset", "x64-release",
    ]
    result = subprocess.run(command, cwd=REPO, check=False)
    if result.returncode != 0:
        raise RuntimeError("The differential runner build failed.")


def campaign_provenance(executable):
    revision = git("rev-parse", "HEAD")
    if not revision:
        raise ValueError("The campaign needs a Git source revision.")
    return {
        "sourceRevision": revision,
        "sourceDirty": bool(git("status", "--porcelain", "--untracked-files=no")),
        "manifestSha256": manifest_hash(),
        "runnerSha256": file_hash(executable),
        "build": "built-from-source",
    }


def validate_campaign(campaign, filtered=False):
    cases = campaign.get("cases")
    anchors = campaign.get("anchors")
    if not isinstance(cases, list) or not isinstance(anchors, list):
        raise ValueError("The campaign has no case and anchor arrays.")
    expected_runner = parity_report.validate_campaign_provenance(
        campaign.get("provenance"))
    reference_hashes = {}

    def validate_identities(row):
        engines = row.get("engines")
        if not isinstance(engines, dict):
            engines = {}
        reference = engines.get("equator2")
        solstice = engines.get("solstice")
        runner = solstice.get("runnerSha256") if isinstance(solstice, dict) else None
        parity_report.validate_engine_identities(
            row.get("id"), row.get("referenceEngine"), reference, runner,
            expected_runner, reference_hashes)

    ids = [case.get("id") for case in cases]
    if len(ids) != len(set(ids)) or not all(ids):
        raise ValueError("The campaign has a missing or duplicate case ID.")
    chorus = ids == list(EXPECTED_CHORUS_CASE_IDS)
    room_reverb = ids == list(EXPECTED_ROOM_REVERB_CASE_IDS)
    allowed = (set(EXPECTED_CASE_IDS) | set(EXPECTED_CHORUS_CASE_IDS)
               | set(EXPECTED_ROOM_REVERB_CASE_IDS))
    if any(case_id not in allowed for case_id in ids):
        raise ValueError("The campaign has an unknown case ID.")
    if chorus and not filtered:
        raise ValueError("The Chorus matrix is a filtered family run.")
    if any(case_id in EXPECTED_CHORUS_CASE_IDS for case_id in ids) and not chorus:
        raise ValueError("The Chorus campaign does not contain the exact 13 frozen cases.")
    if room_reverb and not filtered:
        raise ValueError("The Room Reverb matrix is a filtered family run.")
    if any(case_id in EXPECTED_ROOM_REVERB_CASE_IDS for case_id in ids) and not room_reverb:
        raise ValueError("The Room Reverb campaign does not contain the exact 13 frozen cases.")
    expected_reference = {
        case_id: (
            "ROLI Studio Player.vst3 1.4.1"
            if case_id == "global-master-level"
            else "Equator2.vst3 2.5.2"
        )
        for case_id in ids
    }
    for case in cases:
        validate_identities(case)
        if case.get("referenceEngine") != expected_reference[case["id"]]:
            raise ValueError(
                f"{case['id']} does not record its exact reference engine identity.")
    master_cases = [case for case in cases if case.get("id") == "global-master-level"]
    if master_cases and (
            master_cases[0].get("status") != "metric-pass"
            or master_cases[0].get("controlCaseId")):
        raise ValueError("global-master-level needs a Studio Player control to be audible.")
    for anchor in anchors:
        validate_identities(anchor)
        if anchor.get("referenceEngine") != "Equator2.vst3 2.5.2":
            raise ValueError("The campaign anchors do not record the Equator2 identity.")
    anchor_values = [(anchor.get("id"), anchor.get("position")) for anchor in anchors]
    if any(not anchor.get("measured") for anchor in anchors):
        raise ValueError("The campaign has an unmeasured anchor.")
    if filtered:
        if chorus and campaign.get("caseCount") != len(EXPECTED_CHORUS_CASE_IDS):
            raise ValueError("The Chorus campaign caseCount is not 13.")
        if room_reverb:
            proof = campaign.get("roomReverbProof")
            if not isinstance(proof, dict):
                raise ValueError("The Room Reverb campaign has no strict proof.")
            expected = {
                "caseCount": 13,
                "parityCaseCount": 12,
                "parityPassCount": 12,
                "sourceIdentityPassCount": 12,
                "selfControlCount": 1,
                "selfControlPassCount": 1,
                "exactSolsticeRepeatCount": 13,
            }
            for key, value in expected.items():
                if proof.get(key) != value:
                    raise ValueError(f"The Room Reverb strict proof {key} is not {value}.")
            if float(proof.get("maxIsolatedResidualRms", 1.0)) >= 1.0 / 32768.0:
                raise ValueError("The Room Reverb isolated residual is not below 1/32768.")
            if float(proof.get("residualBound", 0.0)) != 1.0 / 32768.0:
                raise ValueError("The Room Reverb residual bound is not 1/32768.")
            statuses = campaign.get("statusCounts") or {}
            if statuses.get("mismatch") != 0 or statuses.get("blocked") != 0:
                raise ValueError("The Room Reverb campaign has mismatched or blocked cases.")
        return
    if ids != list(EXPECTED_CASE_IDS):
        raise ValueError("The full campaign case IDs do not match the exact 42-case manifest.")
    if anchor_values != list(EXPECTED_ANCHORS):
        raise ValueError("The full campaign anchors do not match the exact positions.")
    if campaign.get("caseCount") != len(EXPECTED_CASE_IDS):
        raise ValueError("The full campaign caseCount is not 42.")
    if campaign.get("statusCounts") != EXPECTED_STATUS_COUNTS:
        raise ValueError("The full campaign status counts changed from 28 audible, 13 metric, and 1 silence.")


def validate_index(index, campaign, filtered=False):
    if index.get("campaign") != "campaign.json":
        raise ValueError("The WAV index does not name campaign.json.")
    entries = index.get("cases")
    if not isinstance(entries, list):
        raise ValueError("The WAV index has no case array.")
    expected = [case["id"] for case in campaign["cases"]]
    expected += [
        f"anchor-wavetable-default-{number}" for number in range(1, len(campaign["anchors"]) + 1)
    ]
    actual = [entry.get("caseId") for entry in entries]
    if actual != expected:
        raise ValueError("The WAV index rows do not match the campaign cases and anchors.")
    campaign_rows = {case["id"]: case for case in campaign["cases"]}
    anchor_rows = {
        f"anchor-wavetable-default-{number}": anchor
        for number, anchor in enumerate(campaign["anchors"], 1)
    }
    for entry in entries:
        runs = entry.get("runs")
        if not isinstance(runs, list):
            raise ValueError(f"{entry.get('caseId')} has no WAV run array.")
        numbers = [int(item.get("run", 0)) for item in runs]
        if numbers != list(range(1, len(runs) + 1)):
            raise ValueError(f"{entry.get('caseId')} WAV runs are not exactly 1..N.")
        if entry.get("pairCount") != len(runs):
            raise ValueError(f"{entry.get('caseId')} pairCount does not match its runs.")
        evidence = campaign_rows.get(entry["caseId"]) or anchor_rows[entry["caseId"]]
        evidence_runs = evidence.get("runs") or {}
        expected_pairs = min(
            len(evidence_runs.get(engine) or []) for engine in parity_report.ENGINES
        )
        if len(runs) != expected_pairs:
            raise ValueError(
                f"{entry['caseId']} has {len(runs)} WAV pairs, expected {expected_pairs}.")
    completed = sum(len(entry.get("runs") or []) for entry in entries)
    index["completedPairs"] = completed
    if filtered:
        expected_pairs = sum(
            int(case.get("audio", {}).get("repeatsPerEngine") or 0)
            for case in campaign["cases"])
        expected_pairs += sum(
            len((anchor.get("runs") or {}).get("equator2") or [])
            for anchor in campaign["anchors"])
        index["expectedPairs"] = expected_pairs
        index["minimumPairs"] = expected_pairs
    else:
        index["expectedPairs"] = EXPECTED_PAIR_COUNT
        index["minimumPairs"] = EXPECTED_PAIR_COUNT
        if completed != EXPECTED_PAIR_COUNT:
            raise ValueError(
                f"The full campaign completed {completed} WAV pairs, expected {EXPECTED_PAIR_COUNT}."
            )


def bind_campaign(run_dir, executable, filtered=False):
    campaign_path = run_dir / "campaign.json"
    index_path = run_dir / "index.json"
    campaign = json.loads(campaign_path.read_text(encoding="utf-8"))
    index = json.loads(index_path.read_text(encoding="utf-8"))
    provenance = campaign_provenance(executable)
    campaign["provenance"] = provenance
    index["completedPairs"] = sum(
        len(entry.get("runs") or []) for entry in index.get("cases", []))
    validate_campaign(campaign, filtered)
    validate_index(index, campaign, filtered)
    campaign_path.write_text(json.dumps(campaign, separators=(",", ":")) + "\n",
                             encoding="utf-8")
    index_path.write_text(json.dumps(index, separators=(",", ":")) + "\n", encoding="utf-8")
    copy = os.environ.get("SOLSTICE_DIFFERENTIAL_OUTPUT")
    if copy:
        Path(copy).resolve().write_text(
            json.dumps(campaign, separators=(",", ":")) + "\n", encoding="utf-8")
    return campaign, index


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--filter", help="case ID or family part (default: all cases)")
    parser.add_argument("--root", type=Path,
                        default=Path(os.environ.get("SOLSTICE_DIFFERENTIAL_EXPORT_ROOT")
                                     or DEFAULT_ROOT),
                        help=f"local output root (default: {DEFAULT_ROOT})")
    parser.add_argument("--workers", type=int, default=None,
                        help="number of report analysis and encoder processes")
    parity_report.add_web_audio_arguments(parser)
    arguments = parser.parse_args(argv)
    encoder = parity_report.web_audio_encoder(arguments, parser)

    root = arguments.root.resolve()
    identifier = run_id()
    run_dir = root / identifier
    if run_dir.exists():
        parser.error(f"{run_dir} already exists. Each run needs a new folder.")
    try:
        build_runner()
        executable = DEFAULT_EXE.resolve()
        if not executable.is_file():
            raise FileNotFoundError(f"The built differential runner is missing: {executable}")
    except (FileNotFoundError, RuntimeError, ValueError) as error:
        parser.error(str(error))
    print(f"Run folder: {run_dir}", flush=True)
    environment = campaign_environment(os.environ, root, identifier, arguments.filter)
    code = subprocess.run([str(executable), CAMPAIGN_TEST], env=environment,
                          check=False).returncode
    if not (run_dir / "index.json").is_file():
        print(f"The campaign stopped before it wrote {run_dir / 'index.json'}.", file=sys.stderr)
        return code or 1
    proof_error = None
    try:
        bind_campaign(run_dir, executable, filtered=bool(arguments.filter))
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"The campaign proof is incomplete: {error}", file=sys.stderr)
        proof_error = error
    report_encoder = encoder if code == 0 and proof_error is None else None
    parity_report.print_outputs(*parity_report.write_report(
        run_dir, arguments.workers, report_encoder))
    return code or (1 if proof_error else 0)


if __name__ == "__main__":
    sys.exit(main())
