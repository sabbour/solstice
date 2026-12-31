#!/usr/bin/env python3
"""Run the real-host differential campaign and write its listening reports.

This is the one command for every campaign run. It builds the runner, records
the source and executable hashes, and validates the full result. The default
run has 42 cases. `--filter chorus` selects 13 frozen Chorus cases. `--filter
"Room Reverb"` selects 13 frozen Room cases. `--filter "Utility Gain"` selects
18 frozen Utility Gain cases. `--filter source-matrix` selects all 150 source
cases across six slots. When a reference load stalls, a source run continues
in a fresh worker until three workers in a row complete no new case.
`--resume <run ID> --filter source-matrix` continues a stopped source run
folder with the same build. Each run writes a new folder
`<root>/<UTC time>Z-<Git revision>` with aligned WAV
pairs, `index.json`, `campaign.json`, and `report.html`. The WAV files stay on
the local computer. Do not commit or upload them.

`--filter flanger` runs the 24 end-to-end cases and eight audible controls.
`--isolated` runs the matching 24-case transfer proof with three repeats.
`--filter musical` runs four asset-free listening recipes. It always uses local
WAV players and never writes MP3 files or a public bundle.

By default, ffmpeg also writes a 320 kbps MP3 copy of each WAV file for the
players, and the tool writes the public-safe bundle `public/`. The bundle has
only the rows that use no asset file. These files also stay on the local
computer. A proof validation error keeps the local WAV report and writes no
MP3 or public bundle. Do not publish the files.
"""

import argparse
import collections
import copy
import datetime
import hashlib
import json
import math
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

import parity_report


REPO = Path(__file__).resolve().parents[2]
DEFAULT_EXE = REPO / "build/x64-release/tests/host/solstice_tests_host_differential.exe"
DEFAULT_ROOT = Path.home() / "Documents" / "SolsticeParityWavs"
CAMPAIGN_TEST = "--test-case=run the cross-family differential campaign"
REFERENCE_RENDER_TIMEOUT_EXIT_CODE = 70
MANIFEST_FILES = (
    REPO / "tests/host/DifferentialCampaign.cpp",
    REPO / "tests/host/DifferentialCampaign.h",
    REPO / "tests/host/EffectDifferentialCases.h",
    REPO / "tests/host/SourceDifferentialCases.h",
)
SOURCE_FIXTURE_PATH = REPO / "test-data/equator2-2.0.11/evidence/equator2-source-differential.json"
SOURCE_SLOTS_PATH = SOURCE_FIXTURE_PATH.with_name("equator2-source-slots.json")
EFFECT_FIXTURE_PATH = (
    REPO / "test-data/equator2-2.0.11/evidence"
    / "equator2-differential-effects/equator2-effect-fixtures.jsonl")
ROOM_PAIRED_FIXTURE_PATH = (
    REPO / "test-data/equator2-2.0.11/evidence"
    / "equator2-differential-effects/room-reverb-paired-fixtures.json")
FOUNDATION_REFERENCE_PATH = (
    REPO / "test-data/equator2-2.0.11/evidence"
    / "equator2-differential-symmetric-42.json")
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
EXPECTED_FILTER_CASE_IDS = EXPECTED_CASE_IDS[6:21]
EXPECTED_ROUTING_CASE_IDS = EXPECTED_CASE_IDS[21:27]
EXPECTED_FILTER_ANCHORS = (
    ("anchor-wavetable-default", 0),
    ("anchor-wavetable-default", 10),
    ("anchor-wavetable-default", 15),
)
EXPECTED_ROUTING_ANCHORS = (
    ("anchor-wavetable-default", 0),
    ("anchor-wavetable-default", 6),
)
EXPECTED_FILTER_STATUS_COUNTS = {
    "silence-pass": 0,
    "metric-pass": 15,
    "audible-pass": 0,
    "mismatch": 0,
    "blocked": 0,
}
EXPECTED_ROUTING_STATUS_COUNTS = {
    "silence-pass": 1,
    "metric-pass": 5,
    "audible-pass": 0,
    "mismatch": 0,
    "blocked": 0,
}
EXPECTED_FILTER_PAIR_COUNT = 51
EXPECTED_ROUTING_PAIR_COUNT = 22
EXPECTED_ATTACK_SLOPE_CASE_IDS = (
    "modulation-amp-envelope-output",
    "modulation-amp-envelope-attack-slope",
)
MUSICAL_CASE_IDS = (
    "musical-sine-pluck",
    "musical-sine-bass",
    "musical-sine-room-reverb-chord",
    "musical-sine-pad",
)
EXPECTED_MODULATION_274_CASE_IDS = tuple(
    f"modulation-274-{name}-{state}"
    for name in (
        "macro-amp-attack",
        "press-math-level",
        "slide-lfo-level",
        "lfo-fine",
        "macro-lfo-level",
        "macro-amp-release",
        "press-amp-attack",
        "macro-envelope-sustain",
        "macro-lfo-frequency",
        "macro-source-level",
        "macro-multi-level",
    )
    for state in ("control", "active")
)
EXPECTED_MODULATION_398_WIDTH_CASE_IDS = (
    "modulation-398-slot-chorus-width-control",
    "modulation-398-slot-chorus-width-active",
)
EXPECTED_MODULATION_398_FM_CASE_IDS = (
    "modulation-398-group-fm-zero-control",
    "modulation-398-group-fm-zero-active",
)
EXPECTED_MODULATION_398_MATH_QUANTISE_CASE_IDS = (
    "modulation-398-group-math-quantise-control",
    "modulation-398-group-math-quantise-active",
)
EXPECTED_MODULATION_398_ROUTE_CASE_IDS = tuple(
    f"modulation-398-{name}-{state}"
    for name in (
        "group-filter2-dry-gain",
        "route-envelope2-attack",
        "route-envelope3-release",
        "route-envelope5-level",
        "route-amp-pluck-level",
        "route-filter2-cutoff",
        "route-slot-filter-cutoff",
        "route-slot-utility-pan",
        "route-slot-equalizer-gain",
        "route-noise-width",
        "route-ring-dry",
        "route-amp-wavetable-position",
    )
    for state in ("control", "active")
)
EXPECTED_MODULATION_398_LFO_FADE_CASE_IDS = (
    "modulation-398-lfo-fade-control",
    "modulation-398-lfo-fade-static",
    "modulation-398-lfo-fade-active",
    "modulation-398-lfo-fade-weight-control",
)
EXPECTED_MODULATION_583_ATTACK_CASE_IDS = (
    "modulation-583-attack-fixed",
    "modulation-583-attack-macro",
    "modulation-583-attack-fixed-fx1-base",
    "modulation-583-attack-zero",
)
EXPECTED_MODULATION_629_ENVELOPE_CASE_IDS = ("modulation-629-amp-default",) + tuple(
    f"modulation-629-{envelope}-{name}"
    for envelope in ("amp", "env2")
    for name in (
        "ads-r", "adr", "adadr", "ads-pr", "pluck-level-0", "pluck-width-0.5")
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
EXPECTED_MODEL_DISTORTION_CASE_IDS = (
    "Model Dist/slot-1/Effect 1 Type/12",
    "Model Dist/slot-1/Effect 1 Model Distortion Drive/0",
    "Model Dist/slot-1/Effect 1 Model Distortion Drive/0.5",
    "Model Dist/slot-1/Effect 1 Model Distortion Drive/1",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/0",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/1",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/2",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/3",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/4",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/5",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/6",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/7",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/8",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/9",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/10",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/11",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/12",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/13",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/14",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/15",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/16",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/17",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/18",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/19",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/20",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/21",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/22",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/23",
    "Model Dist/slot-1/Effect 1 Model Distortion Kind/24",
    "Model Dist/slot-1/Effect 1 Model Distortion Low Cut/0",
    "Model Dist/slot-1/Effect 1 Model Distortion Low Cut/0.5",
    "Model Dist/slot-1/Effect 1 Model Distortion Low Cut/1",
    "Model Dist/slot-1/Effect 1 Model Distortion High Cut/0",
    "Model Dist/slot-1/Effect 1 Model Distortion High Cut/0.5",
    "Model Dist/slot-1/Effect 1 Model Distortion High Cut/1",
    "Model Dist/slot-1/Effect 1 Model Distortion Input Gain/0",
    "Model Dist/slot-1/Effect 1 Model Distortion Input Gain/0.5",
    "Model Dist/slot-1/Effect 1 Model Distortion Input Gain/1",
    "Model Dist/slot-1/Effect 1 Model Distortion Output Gain/0",
    "Model Dist/slot-1/Effect 1 Model Distortion Output Gain/0.5",
    "Model Dist/slot-1/Effect 1 Model Distortion Output Gain/1",
    "Model Dist/slot-1/Effect 1 Model Distortion Dry / Wet/0",
    "Model Dist/slot-1/Effect 1 Model Distortion Dry / Wet/0.5",
    "Model Dist/slot-1/Effect 1 Model Distortion Dry / Wet/1",
)
EXPECTED_UTILITY_GAIN_CASE_IDS = (
    "Utility Gain/slot-1/Effect 1 Type/16",
    "Utility Gain/slot-1/Effect 1 Utility Gain/0",
    "Utility Gain/slot-1/Effect 1 Utility Gain/0.5",
    "Utility Gain/slot-1/Effect 1 Utility Gain/1",
    "Utility Gain/slot-1/Effect 1 Utility Pan/-1",
    "Utility Gain/slot-1/Effect 1 Utility Pan/0",
    "Utility Gain/slot-1/Effect 1 Utility Pan/1",
    "Utility Gain/slot-1/Effect 1 Utility Width/0",
    "Utility Gain/slot-1/Effect 1 Utility Width/0.5",
    "Utility Gain/slot-1/Effect 1 Utility Width/1",
    "Utility Gain/slot-1/Effect 1 Utility Phase Shift L/0",
    "Utility Gain/slot-1/Effect 1 Utility Phase Shift L/1",
    "Utility Gain/slot-1/Effect 1 Utility Phase Shift R/0",
    "Utility Gain/slot-1/Effect 1 Utility Phase Shift R/1",
    "Utility Gain/slot-1/Effect 1 Utility Output Config/0",
    "Utility Gain/slot-1/Effect 1 Utility Output Config/1",
    "Utility Gain/slot-1/Effect 1 Utility Output Config/2",
    "Utility Gain/slot-1/Effect 1 Utility Output Config/3",
)
EXPECTED_UTILITY_GAIN_GROUPS = {
    "gain": EXPECTED_UTILITY_GAIN_CASE_IDS[:4],
    "pan": EXPECTED_UTILITY_GAIN_CASE_IDS[4:7],
    "width": EXPECTED_UTILITY_GAIN_CASE_IDS[7:10],
    "phase": EXPECTED_UTILITY_GAIN_CASE_IDS[10:14],
    "output": EXPECTED_UTILITY_GAIN_CASE_IDS[14:],
}
EXPECTED_UTILITY_CONTROLS = {
    EXPECTED_UTILITY_GAIN_CASE_IDS[1]: EXPECTED_UTILITY_GAIN_CASE_IDS[2],
    EXPECTED_UTILITY_GAIN_CASE_IDS[3]: EXPECTED_UTILITY_GAIN_CASE_IDS[2],
    EXPECTED_UTILITY_GAIN_CASE_IDS[4]: EXPECTED_UTILITY_GAIN_CASE_IDS[5],
    EXPECTED_UTILITY_GAIN_CASE_IDS[6]: EXPECTED_UTILITY_GAIN_CASE_IDS[5],
    EXPECTED_UTILITY_GAIN_CASE_IDS[7]: EXPECTED_UTILITY_GAIN_CASE_IDS[8],
    EXPECTED_UTILITY_GAIN_CASE_IDS[9]: EXPECTED_UTILITY_GAIN_CASE_IDS[8],
    EXPECTED_UTILITY_GAIN_CASE_IDS[11]: EXPECTED_UTILITY_GAIN_CASE_IDS[10],
    EXPECTED_UTILITY_GAIN_CASE_IDS[13]: EXPECTED_UTILITY_GAIN_CASE_IDS[12],
    EXPECTED_UTILITY_GAIN_CASE_IDS[15]: EXPECTED_UTILITY_GAIN_CASE_IDS[14],
    EXPECTED_UTILITY_GAIN_CASE_IDS[16]: EXPECTED_UTILITY_GAIN_CASE_IDS[14],
    EXPECTED_UTILITY_GAIN_CASE_IDS[17]: EXPECTED_UTILITY_GAIN_CASE_IDS[14],
}
EXPECTED_FLANGER_CASE_IDS = (
    "Flanger/slot-1/Effect 1 Type/13",
    "Flanger/slot-1/Effect 1 Flanger Rate/0",
    "Flanger/slot-1/Effect 1 Flanger Rate/0.5",
    "Flanger/slot-1/Effect 1 Flanger Rate/1",
    "Flanger/slot-1/Effect 1 Flanger Depth/0",
    "Flanger/slot-1/Effect 1 Flanger Depth/0.5",
    "Flanger/slot-1/Effect 1 Flanger Depth/1",
    "Flanger/slot-1/Effect 1 Flanger Position/0",
    "Flanger/slot-1/Effect 1 Flanger Position/0.5",
    "Flanger/slot-1/Effect 1 Flanger Position/1",
    "Flanger/slot-1/Effect 1 Flanger Feedback/0",
    "Flanger/slot-1/Effect 1 Flanger Feedback/0.5",
    "Flanger/slot-1/Effect 1 Flanger Feedback/1",
    "Flanger/slot-1/Effect 1 Flanger Stereo Width/0",
    "Flanger/slot-1/Effect 1 Flanger Stereo Width/0.5",
    "Flanger/slot-1/Effect 1 Flanger Stereo Width/1",
    "Flanger/slot-1/Effect 1 Flanger Phase/0",
    "Flanger/slot-1/Effect 1 Flanger Phase/0.5",
    "Flanger/slot-1/Effect 1 Flanger Phase/1",
    "Flanger/slot-1/Effect 1 Flanger Mode/0",
    "Flanger/slot-1/Effect 1 Flanger Mode/1",
    "Flanger/slot-1/Effect 1 Flanger Dry / Wet/0",
    "Flanger/slot-1/Effect 1 Flanger Dry / Wet/0.5",
    "Flanger/slot-1/Effect 1 Flanger Dry / Wet/1",
)
EXPECTED_FLANGER_CONTROLS = {
    "Flanger/slot-1/Effect 1 Flanger Rate/1":
        "Flanger/slot-1/Effect 1 Flanger Rate/0",
    "Flanger/slot-1/Effect 1 Flanger Depth/1":
        "Flanger/slot-1/Effect 1 Flanger Depth/0",
    "Flanger/slot-1/Effect 1 Flanger Position/1":
        "Flanger/slot-1/Effect 1 Flanger Position/0",
    "Flanger/slot-1/Effect 1 Flanger Feedback/1":
        "Flanger/slot-1/Effect 1 Flanger Feedback/0",
    "Flanger/slot-1/Effect 1 Flanger Stereo Width/1":
        "Flanger/slot-1/Effect 1 Flanger Stereo Width/0",
    "Flanger/slot-1/Effect 1 Flanger Phase/0.5":
        "Flanger/slot-1/Effect 1 Flanger Phase/0",
    "Flanger/slot-1/Effect 1 Flanger Mode/1":
        "Flanger/slot-1/Effect 1 Flanger Mode/0",
    "Flanger/slot-1/Effect 1 Flanger Dry / Wet/1":
        "Flanger/slot-1/Effect 1 Flanger Dry / Wet/0",
}
EXPECTED_PHASER_CASE_IDS = (
    "Phaser/slot-1/Effect 1 Type/14",
    "Phaser/slot-1/Effect 1 Phaser Pitch/0",
    "Phaser/slot-1/Effect 1 Phaser Pitch/0.5",
    "Phaser/slot-1/Effect 1 Phaser Pitch/1",
    "Phaser/slot-1/Effect 1 Phaser Resonance/0",
    "Phaser/slot-1/Effect 1 Phaser Resonance/0.5",
    "Phaser/slot-1/Effect 1 Phaser Resonance/1",
    "Phaser/slot-1/Effect 1 Phaser Depth/0",
    "Phaser/slot-1/Effect 1 Phaser Depth/0.5",
    "Phaser/slot-1/Effect 1 Phaser Depth/1",
    "Phaser/slot-1/Effect 1 Phaser Rate/0",
    "Phaser/slot-1/Effect 1 Phaser Rate/0.5",
    "Phaser/slot-1/Effect 1 Phaser Rate/1",
    "Phaser/slot-1/Effect 1 Phaser Phase Offset/0",
    "Phaser/slot-1/Effect 1 Phaser Phase Offset/0.5",
    "Phaser/slot-1/Effect 1 Phaser Phase Offset/1",
    "Phaser/slot-1/Effect 1 Phaser Dry / Wet/0",
    "Phaser/slot-1/Effect 1 Phaser Dry / Wet/0.5",
    "Phaser/slot-1/Effect 1 Phaser Dry / Wet/1",
    "Phaser/slot-1/Effect 1 Phaser Sync/0",
    "Phaser/slot-1/Effect 1 Phaser Sync/1",
    "Phaser/slot-1/Effect 1 Phaser Feedback/0",
    "Phaser/slot-1/Effect 1 Phaser Feedback/1",
    "Phaser/slot-1/Effect 1 Phaser Stages/0",
    "Phaser/slot-1/Effect 1 Phaser Stages/1",
    "Phaser/slot-1/Effect 1 Phaser Stages/2",
    "Phaser/slot-1/Effect 1 Phaser Stages/3",
)
PHASER_CONTROLS = {
    "Phaser/slot-1/Effect 1 Phaser Pitch/1":
        "Phaser/slot-1/Effect 1 Phaser Pitch/0",
    "Phaser/slot-1/Effect 1 Phaser Resonance/1":
        "Phaser/slot-1/Effect 1 Phaser Resonance/0",
    "Phaser/slot-1/Effect 1 Phaser Depth/1":
        "Phaser/slot-1/Effect 1 Phaser Depth/0",
    "Phaser/slot-1/Effect 1 Phaser Rate/1":
        "Phaser/slot-1/Effect 1 Phaser Rate/0",
    "Phaser/slot-1/Effect 1 Phaser Phase Offset/0.5":
        "Phaser/slot-1/Effect 1 Phaser Phase Offset/0",
    "Phaser/slot-1/Effect 1 Phaser Dry / Wet/1":
        "Phaser/slot-1/Effect 1 Phaser Dry / Wet/0",
    "Phaser/slot-1/Effect 1 Phaser Sync/0":
        "Phaser/slot-1/Effect 1 Phaser Sync/1",
    "Phaser/slot-1/Effect 1 Phaser Feedback/1":
        "Phaser/slot-1/Effect 1 Phaser Feedback/0",
    "Phaser/slot-1/Effect 1 Phaser Stages/3":
        "Phaser/slot-1/Effect 1 Phaser Stages/0",
}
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
ROOM_REVERB_SELF_CONTROL_ID = (
    "Room Reverb/slot-1/Effect 1 Room Reverb Dry / Wet/0"
)
ROOM_REVERB_CASE_PAIR_COUNT = 39
ROOM_REVERB_ANCHOR_PAIR_COUNT = 6
ROOM_REVERB_PAIR_COUNT = 45
ROOM_REVERB_WAV_COUNT = 90
ROOM_REVERB_DIRECT_METRIC_NAMES = {
    "onsetFrame", "loudLevelDb", "softLevelDb", "sideToMidDb",
    "tail1LevelDb", "tail1DecayDb", "tail2LevelDb", "tail2DecayDb",
    *{f"windowBand{number:02d}Db" for number in range(11)},
}
ROOM_REVERB_METRIC_NAMES = {
    "outputRmsDb", "peakDb", "midRmsDb", "sideRmsDb", "gestureDb",
    "onsetFrame", "loudLevelDb", "softLevelDb", "sideToMidDb",
    "tail1LevelDb", "tail1DecayDb", "tail2LevelDb", "tail2DecayDb",
    *{f"band{number:02d}Db" for number in range(11)},
    *{f"envelope{number:02d}Db" for number in range(24)},
    *{f"windowBand{number:02d}Db" for number in range(11)},
}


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


def foundation_reference():
    return json.loads(FOUNDATION_REFERENCE_PATH.read_text(encoding="utf-8"))


def foundation_status_counts(cases):
    counts = {name: 0 for name in EXPECTED_STATUS_COUNTS}
    for case in cases:
        status = case.get("status")
        if status not in counts:
            raise ValueError(f"{case.get('id')} has an unknown status.")
        counts[status] += 1
    return counts


def normalized_readback(case):
    readback = copy.deepcopy(case.get("readback") or {})
    performance = readback.get("performance")
    if isinstance(performance, dict):
        performance.pop("masterParameterId", None)
        performance.pop("masterParameterName", None)
    return readback


def validate_live_master_reads(master):
    run_records = ((master.get("runs") or {}).get("equator2") or [])
    expected_repeats = master.get("audio", {}).get("repeatsPerEngine")
    if expected_repeats != 3 or len(run_records) != expected_repeats:
        raise ValueError(
            "global-master-level has no complete Studio Player repeat evidence.")
    expected_live = {
        "macro1": 0.0, "macro2": 0.0, "macro3": 0.0,
        "macro4": 0.0, "macro5": 0.0, "master": 0.5,
        "masterAvailable": True,
        "masterParameterId": 1335647034,
        "masterParameterName": "Volume",
    }
    for number, run in enumerate(run_records, 1):
        live = (run.get("performance") or {}) if isinstance(run, dict) else {}
        if live != expected_live:
            raise ValueError(
                f"global-master-level repeat {number} has no exact "
                "Studio Player Volume readback.")


def routing_filter_family(ids):
    if ids == list(EXPECTED_FILTER_CASE_IDS):
        return (
            "Filters", EXPECTED_FILTER_CASE_IDS, EXPECTED_FILTER_ANCHORS,
            EXPECTED_FILTER_STATUS_COUNTS, EXPECTED_FILTER_PAIR_COUNT)
    if ids == list(EXPECTED_ROUTING_CASE_IDS):
        return (
            "Routing", EXPECTED_ROUTING_CASE_IDS, EXPECTED_ROUTING_ANCHORS,
            EXPECTED_ROUTING_STATUS_COUNTS, EXPECTED_ROUTING_PAIR_COUNT)
    return None


def validate_routing_filter_campaign(campaign, family):
    label, expected_ids, expected_anchors, expected_counts, _ = family
    cases = campaign.get("cases") or []
    reference = foundation_reference()
    expected_by_id = {
        case.get("id"): case for case in reference.get("cases") or []}
    if [case.get("id") for case in cases] != list(expected_ids):
        raise ValueError(f"The {label} campaign changed the exact frozen case IDs.")
    if campaign.get("caseCount") != len(expected_ids):
        raise ValueError(f"The {label} campaign caseCount changed.")
    anchors = [
        (anchor.get("id"), anchor.get("position"))
        for anchor in campaign.get("anchors") or []
    ]
    if anchors != list(expected_anchors):
        raise ValueError(f"The {label} campaign anchor positions changed.")
    if (campaign.get("provenance") or {}).get("sourceDirty") is not False:
        raise ValueError(f"The full {label} campaign needs a clean source tree.")
    recomputed = foundation_status_counts(cases)
    if campaign.get("statusCounts") != recomputed:
        raise ValueError(
            f"The {label} campaign statusCounts do not match its case rows.")
    if recomputed != expected_counts:
        raise ValueError(
            f"The {label} campaign changed from its frozen pass counts.")
    identity_keys = (
        "family", "controlCaseId", "fieldIds", "source",
        "stochastic", "stochasticSource", "preset", "assets", "midi", "audio",
        "requested",
    )
    for case in cases:
        expected_case = expected_by_id.get(case.get("id"))
        if expected_case is None:
            raise ValueError(
                f"{case.get('id')} is missing from the frozen Foundation reference.")
        for key in identity_keys:
            if case.get(key) != expected_case.get(key):
                raise ValueError(
                    f"{case['id']} changed {key} from the frozen Foundation reference.")
        expected_status = expected_case.get("status")
        if label == "Filters" and expected_status == "audible-pass":
            expected_status = "metric-pass"
        if case.get("status") != expected_status:
            raise ValueError(
                f"{case['id']} changed status from the frozen Foundation reference.")
        if (case.get("referenceEngine") != expected_case.get("referenceEngine")
                or (case.get("engines") or {}).get("equator2")
                != (expected_case.get("engines") or {}).get("equator2")):
            raise ValueError(
                f"{case['id']} changed its reference engine identity or binary hash.")
        if normalized_readback(case) != normalized_readback(expected_case):
            raise ValueError(
                f"{case['id']} changed its requested state or live readback.")
        close = case.get("routingFilterClose") or {}
        if close.get("pass") is not True:
            raise ValueError(f"{case['id']} has no accepted close proof.")
        strict_status = close.get("strictStatus")
        close_metrics = close.get("metrics") or []
        if strict_status == "mismatch":
            limits = {
                "onsetFrame": 2048.0,
                "sideToMidDb": 3.0,
                "softLevelDb": 1.5,
            }
            if not 1 <= len(close_metrics) <= 2 or any(
                    not isinstance(metric, dict)
                    or metric.get("name") not in limits
                    or not isinstance(metric.get("difference"), (int, float))
                    or not math.isfinite(metric["difference"])
                    or metric["difference"] > limits[metric["name"]]
                    for metric in close_metrics):
                raise ValueError(
                    f"{case['id']} is outside the close-only routing/filter limits.")
        elif strict_status not in {"metric-pass", "silence-pass"} or close_metrics:
            raise ValueError(f"{case['id']} has contradictory close proof.")


def validate_foundation_reference(campaign):
    reference = foundation_reference()
    cases = campaign.get("cases") or []
    expected = reference.get("cases") or []
    if len(cases) != len(expected):
        raise ValueError("The Foundation case count differs from the frozen reference.")
    expected_by_id = {case.get("id"): case for case in expected}
    if len(expected_by_id) != len(expected):
        raise ValueError("The frozen Foundation reference has duplicate case IDs.")
    identity_keys = (
        "family", "status", "controlCaseId", "fieldIds", "source",
        "stochastic", "stochasticSource", "preset", "assets", "midi", "audio",
        "requested",
    )
    for case in cases:
        expected_case = expected_by_id.get(case.get("id"))
        if expected_case is None:
            raise ValueError(f"{case.get('id')} is missing from the frozen reference.")
        for key in identity_keys:
            if case.get(key) != expected_case.get(key):
                raise ValueError(
                    f"{case['id']} changed {key} from the frozen Foundation reference.")
        if (case.get("referenceEngine") != expected_case.get("referenceEngine")
                or (case.get("engines") or {}).get("equator2")
                != (expected_case.get("engines") or {}).get("equator2")):
            raise ValueError(
                f"{case['id']} changed its reference engine identity or binary hash.")
        if normalized_readback(case) != normalized_readback(expected_case):
            raise ValueError(
                f"{case['id']} changed its requested state or live readback.")
    master = next(
        case for case in cases if case.get("id") == "global-master-level")
    performance = ((master.get("readback") or {}).get("performance") or {})
    if (performance.get("masterAvailable") is not True
            or performance.get("master") != 0.5
            or not math.isfinite(performance.get("master", math.nan))):
        raise ValueError(
            "global-master-level has no finite Studio Player Volume readback at 0.5.")
    identity = (performance.get("masterParameterId"),
                performance.get("masterParameterName"))
    fresh = campaign.get("provenance") != reference.get("provenance")
    if (fresh and identity != (1335647034, "Volume")
            or not fresh and any(value is not None for value in identity)
            and identity != (1335647034, "Volume")):
        raise ValueError(
            "global-master-level records the wrong Studio Player Volume identity.")
    if fresh:
        validate_live_master_reads(master)


def validate_source_controls(cases):
    controls = {}
    audible = set()
    silence = set()
    by_id = {case["id"]: case for case in cases}
    for case in cases:
        case_id = case["id"]
        if "/baseline" in case_id or "/no-send/" in case_id:
            continue
        field = case_id.rsplit("/", 1)[0]
        if case["status"] == "silence-pass" or case.get("expectedSilence") is True:
            silence.add(field)
            if (case.get("audibleChange") or {}).get("metric"):
                raise ValueError(f"{case_id} uses silence as audible field evidence.")
            if case["status"] != "silence-pass":
                raise ValueError(f"{case_id} has unexpected signal for expected silence.")
            continue
        change = case.get("audibleChange") or {}
        linked = by_id.get(case.get("controlCaseId"), {})
        if (change.get("metric") == "audibleSignal"
                or change.get("metric") and (linked.get("status") == "silence-pass"
                                              or linked.get("expectedSilence") is True)):
            raise ValueError(f"{case_id} uses a silent source control as audible field evidence.")
        if (change.get("controlCaseId") and change["controlCaseId"] != case.get("controlCaseId")):
            raise ValueError(f"{case_id} has contradictory audible source control evidence.")
        control = controls.setdefault(field, case)
        if control is case:
            continue
        if case.get("controlCaseId") != control["id"]:
            raise ValueError(f"{case_id} has the wrong source control.")
        if case["status"] != "audible-pass":
            continue
        metric = change.get("metric")
        if not isinstance(metric, str) or not metric:
            raise ValueError(f"{case_id} has no audible source control metric.")
        target = case["metrics"].get(metric, {})
        base = control["metrics"].get(metric, {})
        if (not target or not base
                or not (target["solstice"] - base["solstice"])
                * (target["equator2"] - base["equator2"]) > 0):
            raise ValueError(f"{case_id} has no matching native control direction.")
        audible.add(field)
    # A field with one audible value has no pair for audible field proof.
    eligible = {field for field in controls
                if field not in silence or sum(
                    row["id"].rsplit("/", 1)[0] == field
                    and row["status"] != "silence-pass"
                    for row in cases) > 1}
    missing = sorted(eligible - audible)
    if missing:
        raise ValueError(f"The source matrix has no audible control for {', '.join(missing)}.")


def validate_source_matrix(campaign):
    frozen = json.loads(SOURCE_FIXTURE_PATH.read_text(encoding="utf-8"))
    rows = frozen["cases"]
    expected = {"source-matrix/" + row["case"]: row["presetSha256"] for row in rows}
    expected.update(json.loads(SOURCE_SLOTS_PATH.read_text(encoding="utf-8")))
    assets = {"source-matrix/" + row["case"]: row["assets"] for row in rows}
    silent = {"source-matrix/" + row["case"] for row in rows if row["status"] == "expected-silence"}
    silent.update(f"source-matrix/wavetable/no-send/slot-{slot}" for slot in range(1, 7))
    if len(silent) != 10:
        raise ValueError("The source matrix needs exactly ten expected-silence checks.")
    cases = campaign["cases"]
    if len(expected) != 150 or [row["id"] for row in cases] != list(expected):
        raise ValueError("The source matrix needs all 150 frozen cases in order.")
    if campaign.get("caseCount") != len(cases) or campaign.get("statusCounts") != foundation_status_counts(cases):
        raise ValueError("The source matrix counts differ from the recorded cases.")
    if campaign["provenance"].get("sourceDirty") is not False:
        raise ValueError("The source matrix needs a clean source tree.")
    if [(row["id"], row["position"]) for row in campaign["anchors"]] != [
            ("anchor-wavetable-default", i) for i in range(0, 151, 10)]:
        raise ValueError("The source matrix has a missing or misplaced load-history anchor.")
    for anchor in campaign["anchors"]:
        _same_run_hashes(anchor, "solstice", 2)
        _same_run_hashes(anchor, "equator2", 2, require_equal=False)
    foundation = foundation_reference()["cases"]
    protocol = foundation[0]["audio"]
    expected_midi = [item for item in foundation[0]["midi"] if item["frame"] < protocol["preRollFrames"]]
    expected_midi += [{"frame": item["frame"] + protocol["preRollFrames"], "bytes": item["bytes"]}
                      for item in frozen["midi"]]
    metric_names = {row["stochastic"]: set(row["metrics"]) for row in foundation[:6]}
    for case in cases:
        case_id = case["id"]
        group = case_id.split("/")[1]
        stochastic = group in ("noise", "granular")
        repeats = 3 if stochastic else 2
        if case["preset"]["sha256"] != expected[case_id]:
            raise ValueError(f"{case_id} differs from the frozen source preset.")
        if (case["engines"]["equator2"]["vst3Sha256"] != frozen["equator2Vst3Sha256"]
                or case["midi"] != expected_midi
                or case["audio"] != dict(protocol, repeatsPerEngine=repeats)):
            raise ValueError(f"{case_id} differs from the frozen source reference, MIDI or audio protocol.")
        expected_assets = assets.get(case_id, assets[f"source-matrix/{group}/baseline"])
        if [asset["id"] for asset in case["assets"]] != expected_assets:
            raise ValueError(f"{case_id} differs from the frozen source asset list.")
        for asset in case["assets"]:
            inputs = frozen["assets"].get(asset["id"])
            if (not inputs or not asset["available"]
                    or sorted(i["sha256"] for i in asset["inputs"]) != sorted(inputs.values())):
                raise ValueError(f"{case_id} has a missing or changed source asset.")
        if case["status"] not in ("metric-pass", "audible-pass", "silence-pass"):
            raise ValueError(f"{case_id} did not pass: {case['status']}.")
        if case.get("expectedSilence") is not (case_id in silent):
            raise ValueError(f"{case_id} has the wrong expected-silence role.")
        if (case_id in silent) != (case["status"] == "silence-pass"):
            raise ValueError(f"{case_id} has unexpected signal or silence.")
        close = case.get("sourceClose") or {}
        if (close
                and (close.get("pass") is not True
                     or close.get("strictStatus") not in {
                         "metric-pass", "silence-pass", "audible-pass", "mismatch"})):
            raise ValueError(f"{case_id} has invalid source close proof.")
        if close.get("strictStatus") == "mismatch":
            limits = {"onsetFrame": 2048.0, "Db": 4.0}
            for metric in close.get("metrics") or []:
                name = metric.get("name", "")
                limit = limits.get(name, limits["Db"] if name.endswith("Db") else math.inf)
                if (not isinstance(metric.get("difference"), (int, float))
                        or not math.isfinite(metric["difference"])
                        or metric["difference"] > limit):
                    raise ValueError(f"{case_id} is outside the close-only source limits.")
        if case["status"] != "silence-pass" and (
                set(case["metrics"]) != metric_names[stochastic]
                or not (all(metric["matches"] for metric in case["metrics"].values())
                        or close.get("pass") is True)):
            raise ValueError(f"{case_id} has missing or mismatched source measurements.")
        if case["runs"].get("exactSolsticeRepeats") is not True:
            raise ValueError(f"{case_id} has missing or different repeats.")
        _same_run_hashes(case, "solstice", repeats)
        _same_run_hashes(case, "equator2", repeats, require_equal=False)
        for engine in parity_report.ENGINES:
            for run in case["runs"][engine]:
                peak = _finite_number(run, "peak", case_id)
                if peak < 0 or (peak <= 1 / 32768) != (case_id in silent):
                    role = "silent" if case_id in silent else "audible"
                    raise ValueError(f"{case_id} has a {engine} peak that is not {role}.")
        if case_id in silent and (case.get("audibleChange") or {}).get("metric"):
            raise ValueError(f"{case_id} uses silence as audible field evidence.")
    validate_source_controls(cases)


def valid_sha256(value):
    return isinstance(value, str) and len(value) == 64 and all(
        character in "0123456789abcdefABCDEF" for character in value)


def validate_musical_runs(rows, label):
    for row in rows:
        case_id = row.get("id")
        runs = row.get("runs") or {}
        for engine in parity_report.ENGINES:
            records = runs.get(engine)
            if not isinstance(records, list) or len(records) != 2:
                raise ValueError(f"{label} {case_id} needs two {engine} renders.")
            for run in records:
                peak = run.get("peak")
                latency = run.get("latencyFrames")
                if (not valid_sha256(run.get("audioSha256"))
                        or not isinstance(peak, (int, float))
                        or not math.isfinite(peak) or peak <= 0
                        or type(latency) is not int or not 0 <= latency <= 4096):
                    raise ValueError(
                        f"{label} {case_id} has no finite audible {engine} render.")
        if runs.get("exactSolsticeRepeats") is not True:
            raise ValueError(f"{label} {case_id} native repeats are not exact.")


def musical_builtin_sine_assets(row):
    preset = row.get("preset") or {}
    if preset.get("wavetableId") != "sine":
        return False
    assets = row.get("assets")
    if assets == []:
        return True
    return assets == [{
        "kind": "wavetable",
        "id": "sine",
        "inputs": [],
        "available": False,
    }]


def validate_musical_campaign(campaign):
    cases = campaign.get("cases") or []
    if [case.get("id") for case in cases] != list(MUSICAL_CASE_IDS):
        raise ValueError("The musical campaign case IDs changed.")
    if campaign.get("caseCount") != 4:
        raise ValueError("The musical campaign caseCount is not 4.")
    anchors = campaign.get("anchors") or []
    if ([(anchor.get("id"), anchor.get("position")) for anchor in anchors]
            != [("anchor-wavetable-default", 0), ("anchor-wavetable-default", 4)]):
        raise ValueError("The musical readiness anchor schedule changed.")
    if any(anchor.get("measured") is not True
           or not musical_builtin_sine_assets(anchor)
           for anchor in anchors):
        raise ValueError("The musical campaign needs measured asset-free readiness anchors.")
    for case in cases:
        if (case.get("source") != "wavetable"
                or not musical_builtin_sine_assets(case)
                or case.get("listeningOnly") is not True
                or case.get("status") == "blocked"):
            raise ValueError(f"{case.get('id')} is not a complete asset-free listening row.")
    validate_musical_runs(cases, "Musical row")
    validate_musical_runs(anchors, "Readiness anchor")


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
    musical = ids == list(MUSICAL_CASE_IDS)
    if any(case_id in MUSICAL_CASE_IDS for case_id in ids) and not musical:
        raise ValueError("The musical campaign needs the exact four frozen case IDs.")
    if campaign.get("mode") == "musical" and not musical:
        raise ValueError("The musical campaign mode needs the exact four frozen case IDs.")
    room_reverb = ids == list(EXPECTED_ROOM_REVERB_CASE_IDS)
    model_distortion = ids == list(EXPECTED_MODEL_DISTORTION_CASE_IDS)
    phaser = ids == list(EXPECTED_PHASER_CASE_IDS)
    attack_slope = ids == list(EXPECTED_ATTACK_SLOPE_CASE_IDS)
    modulation_274 = ids == list(EXPECTED_MODULATION_274_CASE_IDS)
    if "modulation-amp-envelope-attack-slope" in ids:
        if ("modulation-amp-envelope-output" not in ids
                or ids.index("modulation-amp-envelope-output")
                > ids.index("modulation-amp-envelope-attack-slope")):
            raise ValueError(
                "The Attack Slope campaign does not keep its Amp Envelope control first.")
    utility_expected_ids = None
    if ids == list(EXPECTED_UTILITY_GAIN_CASE_IDS):
        utility_expected_ids = EXPECTED_UTILITY_GAIN_CASE_IDS
    else:
        for group in EXPECTED_UTILITY_GAIN_GROUPS.values():
            if ids == list(group):
                utility_expected_ids = group
                break
    allowed = (set(EXPECTED_CASE_IDS) | set(EXPECTED_ATTACK_SLOPE_CASE_IDS)
    | set(EXPECTED_MODULATION_274_CASE_IDS)
    | set(EXPECTED_MODULATION_398_WIDTH_CASE_IDS)
    | set(EXPECTED_MODULATION_398_FM_CASE_IDS)
    | set(EXPECTED_MODULATION_398_MATH_QUANTISE_CASE_IDS)
    | set(EXPECTED_MODULATION_398_LFO_FADE_CASE_IDS)
    | set(EXPECTED_MODULATION_583_ATTACK_CASE_IDS)
    | set(EXPECTED_MODULATION_398_ROUTE_CASE_IDS)
    | set(EXPECTED_MODULATION_629_ENVELOPE_CASE_IDS)
               | set(EXPECTED_CHORUS_CASE_IDS)
               | set(EXPECTED_ROOM_REVERB_CASE_IDS)
               | set(EXPECTED_MODEL_DISTORTION_CASE_IDS)
               | set(EXPECTED_UTILITY_GAIN_CASE_IDS)
               | set(EXPECTED_FLANGER_CASE_IDS)
               | set(EXPECTED_PHASER_CASE_IDS))
    if musical:
        allowed.update(MUSICAL_CASE_IDS)
        if campaign.get("mode") != "musical":
            raise ValueError("The musical campaign mode is missing.")
        if not filtered:
            raise ValueError("The musical campaign needs the exact opt-in filter.")
    flanger = ids == list(EXPECTED_FLANGER_CASE_IDS)
    if any(case_id.startswith("source-matrix/") for case_id in ids):
        if not filtered:
            raise ValueError("The source matrix needs a filtered run.")
        validate_source_matrix(campaign)
        allowed.update(ids)
    if any(case_id not in allowed for case_id in ids):
        raise ValueError("The campaign has an unknown case ID.")
    for pair, name, expected_hash in (
        (EXPECTED_MODULATION_398_WIDTH_CASE_IDS, "Chorus Width",
         "C6EB9B3BE90F91C1AE6B245FD44C75695FC19282424EBADC502CE2562A9A6ADE"),
        (EXPECTED_MODULATION_398_FM_CASE_IDS, "Macro FM",
         "03B261DE60FB94CAC05FD38C92DBEEB550DD6DDA023DB39CCB823D0C3E6ACD19"),
        (EXPECTED_MODULATION_398_MATH_QUANTISE_CASE_IDS, "Math Quantise",
         "B426F29C3BD3A0F957AD3CE44575150A2A9DC45C7DB10DB178CB37355D52681A"),
    ):
        if not any(case_id in pair for case_id in ids):
            continue
        if ids != list(pair):
            raise ValueError(f"The #398 {name} campaign needs its control and active cases.")
        if not filtered or campaign.get("caseCount") != 2:
            raise ValueError(f"The #398 {name} campaign needs two filtered cases.")
        if any(case.get("preset", {}).get("sha256") != expected_hash for case in cases):
            raise ValueError(f"The #398 {name} preset hash changed.")
        if cases[0].get("controlCaseId") or cases[1].get("controlCaseId") != ids[0]:
            raise ValueError(f"The #398 {name} control changed.")
    if any(case_id in EXPECTED_MODULATION_398_LFO_FADE_CASE_IDS for case_id in ids):
        if ids != list(EXPECTED_MODULATION_398_LFO_FADE_CASE_IDS):
            raise ValueError(
                "The #398 LFO Fade campaign needs control, static, and active cases.")
        if not filtered or campaign.get("caseCount") != 4:
            raise ValueError("The #398 LFO Fade campaign needs four filtered cases.")
        if any(case.get("controlCaseId") != ids[0] for case in cases[1:]):
            raise ValueError("The #398 LFO Fade reference control changed.")
        if cases[0].get("controlCaseId"):
            raise ValueError("The #398 LFO Fade reference control changed.")
        if any(case.get("assets") for case in cases):
            raise ValueError("The #398 LFO Fade campaign must not use assets.")
        probe_anchors = [
            (anchor.get("id"), anchor.get("position")) for anchor in anchors]
        if probe_anchors != [
                ("anchor-wavetable-default", 0),
                ("anchor-wavetable-default", 4)]:
            raise ValueError("The #398 LFO Fade campaign needs its two audible anchors.")
        destinations = [
            case.get("requested", {}).get("routes", []) for case in cases]
        if any(
                route.get("source") == "Macro:0"
                and route.get("destination") == "LFO 1:2"
                for route in destinations[0] + destinations[1]):
            raise ValueError("The #398 LFO Fade controls must not route into Fade.")
        if not any(
                route.get("source") == "Macro:0"
                and route.get("destination") == "LFO 1:2"
                for route in destinations[2] + destinations[3]):
            raise ValueError("The #398 LFO Fade active case must route into Fade.")
    if chorus and not filtered:
        raise ValueError("The Chorus matrix is a filtered family run.")
    if any(case_id in EXPECTED_CHORUS_CASE_IDS for case_id in ids) and not chorus:
        raise ValueError("The Chorus campaign does not contain the exact 13 frozen cases.")
    if room_reverb and not filtered:
        raise ValueError("The Room Reverb matrix is a filtered family run.")
    if any(case_id in EXPECTED_ROOM_REVERB_CASE_IDS for case_id in ids) and not room_reverb:
        raise ValueError("The Room Reverb campaign does not contain the exact 13 frozen cases.")
    if model_distortion and not filtered:
        raise ValueError("The Model Distortion matrix is a filtered family run.")
    if (any(case_id in EXPECTED_MODEL_DISTORTION_CASE_IDS for case_id in ids)
            and not model_distortion):
        raise ValueError(
            "The Model Distortion campaign does not contain the exact 44 frozen cases.")
    if utility_expected_ids and not filtered:
        raise ValueError("The Utility Gain matrix is a filtered family run.")
    if (any(case_id in EXPECTED_UTILITY_GAIN_CASE_IDS for case_id in ids)
            and utility_expected_ids is None):
        raise ValueError(
            "The Utility Gain campaign does not contain an exact frozen case group.")
    if flanger and not filtered:
        raise ValueError("The Flanger matrix is a filtered family run.")
    if any(case_id in EXPECTED_FLANGER_CASE_IDS for case_id in ids) and not flanger:
        raise ValueError("The Flanger campaign does not contain the exact 24 frozen cases.")
    if phaser and not filtered:
        raise ValueError("The Phaser matrix is a filtered family run.")
    if any(case_id in EXPECTED_PHASER_CASE_IDS for case_id in ids) and not phaser:
        raise ValueError("The Phaser campaign does not contain the exact 27 frozen cases.")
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
    if master_cases and master_cases[0].get("status") != "metric-pass":
        raise ValueError("global-master-level needs a Studio Player metric pass.")
    if master_cases and master_cases[0].get("controlCaseId"):
        raise ValueError("global-master-level must not use an Equator2 control.")
    for anchor in anchors:
        validate_identities(anchor)
        if anchor.get("referenceEngine") != "Equator2.vst3 2.5.2":
            raise ValueError("The campaign anchors do not record the Equator2 identity.")
    anchor_values = [(anchor.get("id"), anchor.get("position")) for anchor in anchors]
    if any(not anchor.get("measured") for anchor in anchors):
        raise ValueError("The campaign has an unmeasured anchor.")
    if filtered:
        if musical:
            validate_musical_campaign(campaign)
        if master_cases:
            validate_live_master_reads(master_cases[0])
        if chorus and campaign.get("caseCount") != len(EXPECTED_CHORUS_CASE_IDS):
            raise ValueError("The Chorus campaign caseCount is not 13.")
        if attack_slope and campaign.get("caseCount") != 2:
            raise ValueError("The Attack Slope campaign caseCount is not 2.")
        if room_reverb:
            validate_room_reverb_campaign(campaign)
        if model_distortion:
            validate_model_distortion_campaign(campaign)
        if utility_expected_ids:
            validate_utility_gain_campaign(campaign, utility_expected_ids)
        if flanger:
            validate_flanger_campaign(campaign)
        if phaser:
            validate_phaser_campaign(campaign)
        if modulation_274 and campaign.get("caseCount") != 22:
            raise ValueError("The #274 close campaign caseCount is not 22.")
        if family := routing_filter_family(ids):
            validate_routing_filter_campaign(campaign, family)
        return
    provenance = campaign.get("provenance")
    if provenance.get("sourceDirty") is not False:
        raise ValueError("The full Foundation campaign needs a clean source tree.")
    if ids != list(EXPECTED_CASE_IDS):
        raise ValueError("The full campaign case IDs do not match the exact 42-case manifest.")
    if anchor_values != list(EXPECTED_ANCHORS):
        raise ValueError("The full campaign anchors do not match the exact positions.")
    if campaign.get("caseCount") != len(EXPECTED_CASE_IDS):
        raise ValueError("The full campaign caseCount is not 42.")
    recomputed = foundation_status_counts(cases)
    if campaign.get("statusCounts") != recomputed:
        raise ValueError("The full campaign statusCounts do not match its case rows.")
    if recomputed != EXPECTED_STATUS_COUNTS:
        raise ValueError("The full campaign status counts changed from 28 audible, 13 metric, and 1 silence.")
    validate_foundation_reference(campaign)


def validate_index(index, campaign, filtered=False):
    if index.get("campaign") != "campaign.json":
        raise ValueError("The WAV index does not name campaign.json.")
    entries = index.get("cases")
    if not isinstance(entries, list):
        raise ValueError("The WAV index has no case array.")
    expected = [case["id"] for case in campaign["cases"]]
    musical = campaign.get("mode") == "musical"
    if not musical:
        expected += [
            f"anchor-wavetable-default-{number}"
            for number in range(1, len(campaign["anchors"]) + 1)
        ]
    actual = [entry.get("caseId") for entry in entries]
    if actual != expected:
        raise ValueError("The WAV index rows do not match the campaign cases and anchors.")
    campaign_rows = {case["id"]: case for case in campaign["cases"]}
    anchor_rows = {
        f"anchor-wavetable-default-{number}": anchor
        for number, anchor in enumerate(campaign["anchors"], 1)
    }
    room_reverb = [case.get("id") for case in campaign["cases"]] == list(
        EXPECTED_ROOM_REVERB_CASE_IDS)
    model_distortion = [case.get("id") for case in campaign["cases"]] == list(
        EXPECTED_MODEL_DISTORTION_CASE_IDS)
    flanger = [case.get("id") for case in campaign["cases"]] == list(
        EXPECTED_FLANGER_CASE_IDS)
    phaser = [case.get("id") for case in campaign["cases"]] == list(
        EXPECTED_PHASER_CASE_IDS)
    routing_filter = routing_filter_family(
        [case.get("id") for case in campaign["cases"]])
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
        if room_reverb and entry["caseId"] in campaign_rows:
            for run_number, run in enumerate(runs):
                equator2_hash = (
                    evidence_runs.get("equator2") or [])[run_number].get("audioSha256")
                solstice_hash = (
                    evidence_runs.get("solstice") or [])[run_number].get("audioSha256")
                if (run.get("equator2TrimmedSha256") != equator2_hash
                        or run.get("solsticeTrimmedSha256") != solstice_hash):
                    raise ValueError(
                        f"{entry['caseId']} WAV hashes differ from its render hashes.")
        if phaser and entry["caseId"] in campaign_rows:
            if entry.get("pairCount") != 3:
                raise ValueError(
                    f"{entry['caseId']} needs exactly three Phaser A/B pairs.")
    completed = sum(len(entry.get("runs") or []) for entry in entries)
    index["completedPairs"] = completed
    index["wavFileCount"] = completed * 2
    if filtered:
        expected_pairs = sum(
            int(case.get("audio", {}).get("repeatsPerEngine") or 0)
            for case in campaign["cases"])
        if not musical:
            expected_pairs += sum(
                len((anchor.get("runs") or {}).get("equator2") or [])
                for anchor in campaign["anchors"])
        index["expectedPairs"] = expected_pairs
        index["minimumPairs"] = expected_pairs
        if musical:
            if completed != 8 or expected_pairs != 8 or index["wavFileCount"] != 16:
                raise ValueError(
                    "The musical campaign needs four rows and 8 A/B WAV pairs.")
            if any(
                    entry.get("kind") != "case"
                    or entry.get("pairCount") != 2
                    or len(entry.get("runs") or []) != 2
                    for entry in entries):
                raise ValueError(
                    "Each musical row needs exactly two aligned WAV pairs.")
        if routing_filter:
            label, _, anchors, _, pair_count = routing_filter
            if completed != pair_count or expected_pairs != pair_count:
                raise ValueError(
                    f"The {label} campaign needs {pair_count} A/B pairs.")
            if index["wavFileCount"] != pair_count * 2:
                raise ValueError(
                    f"The {label} campaign needs {pair_count * 2} WAV files.")
            anchor_entries = [
                entry for entry in entries if entry.get("kind") == "anchor"]
            expected_anchor_entries = [
                (f"anchor-wavetable-default-{number}", position)
                for number, (_, position) in enumerate(anchors, 1)
            ]
            if [(entry.get("caseId"), entry.get("position"))
                    for entry in anchor_entries] != expected_anchor_entries:
                raise ValueError(
                    f"The {label} campaign anchor schedule is incomplete.")
            if any(
                    entry.get("pairCount") != 2 or len(entry.get("runs") or []) != 2
                    for entry in anchor_entries):
                raise ValueError(
                    f"Each {label} anchor needs exactly two pairs.")
        if room_reverb:
            for entry in entries:
                if entry.get("caseId") in EXPECTED_ROOM_REVERB_CASE_IDS:
                    case = campaign_rows[entry["caseId"]]
                    if entry.get("metrics") != case.get("metrics"):
                        raise ValueError(
                            f"{entry['caseId']} index metrics differ from campaign metrics.")
            room_case_ids = set(EXPECTED_ROOM_REVERB_CASE_IDS)
            case_pairs = sum(
                len(entry.get("runs") or []) for entry in entries
                if entry.get("caseId") in room_case_ids)
            room_case_count = len(campaign["cases"])
            if room_case_count != 13 or case_pairs != ROOM_REVERB_CASE_PAIR_COUNT:
                raise ValueError(
                    "The Room Reverb filtered campaign needs 39 case pairs.")
            anchor_pairs = completed - case_pairs
            if anchor_pairs != ROOM_REVERB_ANCHOR_PAIR_COUNT:
                raise ValueError(
                    "The Room Reverb filtered campaign needs 6 anchor pairs.")
            if expected_pairs != ROOM_REVERB_PAIR_COUNT:
                raise ValueError(
                    "The Room Reverb filtered campaign expects 45 A/B pairs.")
            if completed != expected_pairs:
                raise ValueError(
                    "The Room Reverb completedPairs must equal expectedPairs (45 pairs, 90 WAV files).")
            if index["wavFileCount"] != ROOM_REVERB_WAV_COUNT:
                raise ValueError(
                    "The Room Reverb filtered campaign needs 90 WAV files.")
            wav_paths = set()
            for entry in entries:
                for run in entry.get("runs") or []:
                    for key in ("equator2A", "solsticeB"):
                        path = run.get(key)
                        if not isinstance(path, str) or not path.endswith(".wav"):
                            raise ValueError(
                                f"{entry.get('caseId')} has no {key} WAV path.")
                        if path in wav_paths:
                            raise ValueError(
                                f"The Room Reverb WAV path is reused: {path}.")
                        wav_paths.add(path)
            if len(wav_paths) != ROOM_REVERB_WAV_COUNT:
                raise ValueError(
                    "The Room Reverb index does not name 90 unique WAV files.")
            index["wavFileCount"] = len(wav_paths)
            anchors = [
                entry for entry in entries
                if entry.get("kind") == "anchor"
                and entry.get("caseId", "").startswith("anchor-wavetable-default-")
            ]
            expected_anchors = (
                ("anchor-wavetable-default-1", 0),
                ("anchor-wavetable-default-2", 10),
                ("anchor-wavetable-default-3", 13),
            )
            if [(entry.get("caseId"), entry.get("position"))
                    for entry in anchors] != list(expected_anchors):
                raise ValueError(
                    "The Room Reverb index anchor schedule is incomplete.")
            if any(
                    entry.get("pairCount") != 2 or len(entry.get("runs") or []) != 2
                    for entry in anchors):
                raise ValueError(
                    "Each Room Reverb anchor needs exactly two pairs.")
        if model_distortion:
            case_pairs = sum(
                len(entry.get("runs") or []) for entry in entries
                if entry.get("caseId") in EXPECTED_MODEL_DISTORTION_CASE_IDS)
            anchor_pairs = completed - case_pairs
            if case_pairs != 132 or anchor_pairs != 18 or completed != 150:
                raise ValueError(
                    "The Model Distortion campaign needs 132 case and 18 anchor pairs.")
            if index["wavFileCount"] != 300:
                raise ValueError("The Model Distortion campaign needs 300 WAV files.")
        if flanger:
            flanger_ids = set(EXPECTED_FLANGER_CASE_IDS)
            case_entries = [
                entry for entry in entries if entry.get("caseId") in flanger_ids]
            if len(case_entries) != 24 or any(
                    entry.get("pairCount") != 3 or len(entry.get("runs") or []) != 3
                    for entry in case_entries):
                raise ValueError(
                    "The Flanger campaign needs 24 cases with three pairs each.")
            anchors = [
                entry for entry in entries if entry.get("kind") == "anchor"]
            expected_anchors = (
                ("anchor-wavetable-default-1", 0),
                ("anchor-wavetable-default-2", 10),
                ("anchor-wavetable-default-3", 20),
                ("anchor-wavetable-default-4", 24),
            )
            if [(entry.get("caseId"), entry.get("position"))
                    for entry in anchors] != list(expected_anchors):
                raise ValueError("The Flanger index anchor schedule is incomplete.")
            if any(
                    entry.get("pairCount") != 2 or len(entry.get("runs") or []) != 2
                    for entry in anchors):
                raise ValueError("Each Flanger anchor needs exactly two pairs.")
            if expected_pairs != 80 or completed != 80 or index["wavFileCount"] != 160:
                raise ValueError(
                    "The Flanger campaign needs 80 A/B pairs and 160 WAV files.")
        if phaser:
            phaser_ids = set(EXPECTED_PHASER_CASE_IDS)
            case_entries = [
                entry for entry in entries if entry.get("caseId") in phaser_ids]
            if len(case_entries) != 27 or any(
                    entry.get("pairCount") != 3 or len(entry.get("runs") or []) != 3
                    for entry in case_entries):
                raise ValueError(
                    "The Phaser campaign needs 27 cases with three pairs each.")
            anchors = [
                entry for entry in entries if entry.get("kind") == "anchor"]
            expected_anchors = (
                ("anchor-wavetable-default-1", 0),
                ("anchor-wavetable-default-2", 10),
                ("anchor-wavetable-default-3", 20),
                ("anchor-wavetable-default-4", 27),
            )
            if [(entry.get("caseId"), entry.get("position"))
                    for entry in anchors] != list(expected_anchors):
                raise ValueError("The Phaser index anchor schedule is incomplete.")
            if any(
                    entry.get("pairCount") != 2 or len(entry.get("runs") or []) != 2
                    for entry in anchors):
                raise ValueError("Each Phaser anchor needs exactly two pairs.")
            if expected_pairs != 89 or completed != 89 or index["wavFileCount"] != 178:
                raise ValueError(
                    "The Phaser campaign needs 89 A/B pairs and 178 WAV files.")
    else:
        index["expectedPairs"] = EXPECTED_PAIR_COUNT
        index["minimumPairs"] = EXPECTED_PAIR_COUNT
        if completed != EXPECTED_PAIR_COUNT:
            raise ValueError(
                f"The full campaign completed {completed} WAV pairs, expected {EXPECTED_PAIR_COUNT}."
            )


def _same_run_hashes(case, key, expected_count, require_equal=True):
    runs = case.get("runs") or {}
    values = runs.get(key)
    if not isinstance(values, list) or len(values) != expected_count:
        raise ValueError(f"{case.get('id')} has no complete {key} repeat evidence.")
    hashes = [run.get("audioSha256") if isinstance(run, dict) else None for run in values]
    if any(
            not isinstance(run, dict) or run.get("ok") is not True
            for run in values):
        raise ValueError(f"{case.get('id')} has failed {key} repeat evidence.")
    if any(
            not isinstance(value, str)
            or parity_report.SHA256_PATTERN.fullmatch(value) is None
            for value in hashes):
        raise ValueError(f"{case.get('id')} has an invalid {key} SHA-256 identity.")
    if require_equal and len(set(hashes)) != 1:
        raise ValueError(f"{case.get('id')} does not have exact {key} repeats.")
    return hashes[0]


def _finite_number(metric, key, case_id):
    value = metric.get(key)
    if not isinstance(value, (int, float)) or not math.isfinite(value):
        raise ValueError(f"{case_id} has no finite {key} metric value.")
    return float(value)


def _validate_isolated_metric(case_id, metric):
    if not isinstance(metric, dict):
        raise ValueError(f"{case_id} has an invalid isolated metric.")
    kind = metric.get("kind")
    if kind not in {"paired", "statistic"}:
        raise ValueError(f"{case_id} has an invalid isolated metric kind.")
    equator2 = _finite_number(metric, "equator2", case_id)
    solstice = _finite_number(metric, "solstice", case_id)
    equator2_noise_name = (
        "equator2StandardError" if kind == "statistic"
        else "equator2RepeatNoise")
    solstice_noise_name = (
        "solsticeStandardError" if kind == "statistic"
        else "solsticeRepeatNoise")
    equator2_noise = _finite_number(metric, equator2_noise_name, case_id)
    solstice_noise = _finite_number(metric, solstice_noise_name, case_id)
    equator2_history = _finite_number(metric, "equator2LoadHistory", case_id)
    solstice_history = _finite_number(metric, "solsticeLoadHistory", case_id)
    minimum_tolerance = _finite_number(metric, "minimumTolerance", case_id)
    difference = _finite_number(metric, "difference", case_id)
    tolerance = _finite_number(metric, "tolerance", case_id)
    if min(equator2_noise, solstice_noise, equator2_history,
           solstice_history, minimum_tolerance, difference, tolerance) < 0.0:
        raise ValueError(f"{case_id} has a negative isolated metric value.")
    samples = metric.get("equator2Samples"), metric.get("solsticeSamples")
    if any(not isinstance(value, int) or isinstance(value, bool) or value < 1
           for value in samples):
        raise ValueError(f"{case_id} has invalid isolated metric sample counts.")
    name = metric.get("name")
    expected_samples = 1 if name and name.startswith("tail") else (
        6 if name == "sideToMidDb" or
        (name and name.startswith("windowBand")) else 3)
    if samples != (expected_samples, expected_samples):
        raise ValueError(f"{case_id} has unexpected {name} sample counts.")
    expected_difference = abs(equator2 - solstice)
    if kind == "statistic":
        noise = 3.0 * math.sqrt(
            equator2_noise * equator2_noise
            + solstice_noise * solstice_noise)
    else:
        noise = equator2_noise + solstice_noise
    expected_tolerance = (
        noise + equator2_history + solstice_history + minimum_tolerance)
    expected_match = expected_difference <= expected_tolerance
    if not math.isclose(
            difference, expected_difference, rel_tol=1.0e-12, abs_tol=1.0e-12):
        raise ValueError(f"{case_id} has a contradictory isolated metric difference.")
    if not math.isclose(
            tolerance, expected_tolerance, rel_tol=1.0e-12, abs_tol=1.0e-12):
        raise ValueError(f"{case_id} has a contradictory isolated metric tolerance.")
    if metric.get("matches") is not expected_match:
        raise ValueError(f"{case_id} has a contradictory isolated metric result.")
    return expected_match


def _compare_direct_isolated_metric(case_id, direct, isolated):
    raw = {
        "kind", "equator2", "solstice", "minimumTolerance",
        "equator2Samples", "solsticeSamples", "difference", "matches"
    }
    if direct.get("kind") == "statistic":
        raw.update({"equator2StandardError", "solsticeStandardError"})
    else:
        raw.update({"equator2RepeatNoise", "solsticeRepeatNoise"})
    if any(direct.get(key) != isolated.get(key) for key in raw):
        raise ValueError(
            f"{case_id} direct and isolated metric measurements disagree.")


def flanger_fixture_hashes():
    hashes = {}
    with EFFECT_FIXTURE_PATH.open(encoding="utf-8") as source:
        for line in source:
            row = json.loads(line)
            case_id = row.get("case")
            if case_id in EXPECTED_FLANGER_CASE_IDS:
                hashes[case_id] = row.get("presetSha256")
    if set(hashes) != set(EXPECTED_FLANGER_CASE_IDS):
        raise ValueError("The frozen Flanger preset hashes are incomplete.")
    return hashes


def phaser_fixture_identities():
    result = {}
    with EFFECT_FIXTURE_PATH.open(encoding="utf-8") as source:
        for line in source:
            row = json.loads(line)
            case_id = row.get("case")
            if case_id in EXPECTED_PHASER_CASE_IDS:
                result[case_id] = (
                    row.get("presetUuid"), row.get("presetSha256"))
    if set(result) != set(EXPECTED_PHASER_CASE_IDS):
        raise ValueError("The frozen Phaser preset identities are incomplete.")
    return result


def validate_phaser_campaign(campaign):
    cases = campaign.get("cases")
    if not isinstance(cases, list) or len(cases) != 27:
        raise ValueError("The Phaser campaign does not contain the exact 27 cases.")
    if campaign.get("caseCount") != 27:
        raise ValueError("The Phaser campaign caseCount is not 27.")
    if [case.get("id") for case in cases] != list(EXPECTED_PHASER_CASE_IDS):
        raise ValueError("The Phaser campaign case IDs changed.")
    provenance = campaign.get("provenance") or {}
    if provenance.get("sourceDirty") is not False:
        raise ValueError("The Phaser proof must use a clean source tree.")
    anchors = campaign.get("anchors")
    expected_anchors = (
        ("anchor-wavetable-default", 0),
        ("anchor-wavetable-default", 10),
        ("anchor-wavetable-default", 20),
        ("anchor-wavetable-default", 27),
    )
    if (not isinstance(anchors, list)
            or [(anchor.get("id"), anchor.get("position"))
                for anchor in anchors] != list(expected_anchors)):
        raise ValueError("The Phaser anchor schedule is incomplete.")
    for anchor in anchors:
        if anchor.get("measured") is not True:
            raise ValueError("A Phaser anchor was not measured.")
        _same_run_hashes(anchor, "equator2", 2, require_equal=False)
        _same_run_hashes(anchor, "solstice", 2)

    identities = phaser_fixture_identities()
    audible_count = 0
    for case in cases:
        case_id = case.get("id")
        preset = case.get("preset") or {}
        expected_uuid, expected_hash = identities[case_id]
        if preset.get("uuid") != expected_uuid or preset.get("sha256") != expected_hash:
            raise ValueError(f"{case_id} does not match its frozen preset identity.")
        if case.get("audio", {}).get("repeatsPerEngine") != 3:
            raise ValueError(f"{case_id} does not have three repeats per engine.")
        if case.get("runs", {}).get("exactSolsticeRepeats") is not True:
            raise ValueError(f"{case_id} does not have sample-identical Solstice repeats.")
        _same_run_hashes(case, "equator2", 3, require_equal=False)
        _same_run_hashes(case, "solstice", 3)
        metrics = case.get("metrics")
        if not isinstance(metrics, dict) or not metrics:
            raise ValueError(f"{case_id} has no complete metric evidence.")
        failed = [
            (name, metric) for name, metric in metrics.items()
            if isinstance(metric, dict) and metric.get("matches") is not True
        ]
        close = case.get("phaserClose") or {}
        if failed and (
                close.get("pass") is not True
                or len(failed) > 2
                or any(name not in {"onsetFrame", "sideToMidDb", "softLevelDb"}
                       or not isinstance(metric.get("difference"), (int, float))
                       or metric["difference"] >
                       {"onsetFrame": 2048.0, "sideToMidDb": 3.0,
                        "softLevelDb": 1.5}[name]
                       for name, metric in failed)):
            raise ValueError(f"{case_id} is outside the Phaser close metric limits.")
        if case_id.endswith("Phaser Dry / Wet/0") and case.get(
                "exactEmptyRack") is not True:
            raise ValueError(f"{case_id} has no exact end-to-end zero-mix proof.")
        expected_control = PHASER_CONTROLS.get(case_id, "")
        if case.get("controlCaseId") != expected_control:
            raise ValueError(f"{case_id} has the wrong audible control.")
        if expected_control:
            audible = case.get("audibleChange") or {}
            if (case.get("status") != "audible-pass"
                    or audible.get("controlCaseId") != expected_control
                    or audible.get("metric") != "outputRmsDb"
                    or audible.get("direction") not in {"higher", "lower"}
                    or _finite_number(audible, "caseValue", case_id) == 0
                    or _finite_number(audible, "controlValue", case_id) == 0
                    or _finite_number(
                        audible, "referenceResidualRms", case_id) <= 1 / 32768
                    or _finite_number(
                        audible, "solsticeResidualRms", case_id) <= 1 / 32768):
                raise ValueError(f"{case_id} has no same-direction audible control pass.")
            if ((audible["caseValue"] > 0) != (
                    audible.get("direction") == "higher")
                    or audible["caseValue"] * audible["controlValue"] <= 0):
                raise ValueError(f"{case_id} records a contradictory control direction.")
            audible_count += 1
        elif case.get("status") != "metric-pass":
            raise ValueError(f"{case_id} is not an end-to-end close pass.")
    if audible_count != 9:
        raise ValueError("The Phaser campaign does not contain nine audible controls.")
    expected_counts = {
        "silence-pass": 0,
        "metric-pass": 18,
        "audible-pass": 9,
        "mismatch": 0,
        "blocked": 0,
    }
    if campaign.get("statusCounts") != expected_counts:
        raise ValueError("The Phaser campaign status counts changed.")


def validate_phaser_isolated(run_dir):
    run_dir = Path(run_dir)
    index = json.loads((run_dir / "index.json").read_text(encoding="utf-8"))
    rows = [
        json.loads(line)
        for line in (run_dir / "evidence.jsonl").read_text(
            encoding="utf-8").splitlines()
        if line
    ]
    if index.get("campaign") != "phaser-isolated":
        raise ValueError("The run is not the isolated Phaser campaign.")
    if (index.get("selectedCases") != 27 or index.get("renderedCases") != 27
            or index.get("reportRows") != 27
            or index.get("closePassCount") != 27):
        raise ValueError("The isolated Phaser campaign needs all 27 close passes.")
    if index.get("sourceDirty") is not False:
        raise ValueError("The isolated Phaser proof must use a clean source tree.")
    inputs = index.get("inputs") or {}
    repeats = index.get("repeatsPerEngine", inputs.get("repeatsPerEngine"))
    if repeats != 3:
        raise ValueError("The isolated Phaser campaign needs three repeats per engine.")
    dry_audio = (inputs.get("dryInputAudio") or {}).get("equator2") or []
    dry_hashes = inputs.get("dryInputAudioSha256") or []
    if len(dry_audio) != 3 or len(dry_hashes) != 3:
        raise ValueError("The isolated Phaser campaign needs three dry input renders.")
    if [row.get("case") for row in rows] != list(EXPECTED_PHASER_CASE_IDS):
        raise ValueError("The isolated Phaser campaign case order changed.")
    if [row.get("case") for row in index.get("cases") or []] != list(
            EXPECTED_PHASER_CASE_IDS):
        raise ValueError("The isolated Phaser index case order changed.")
    identities = phaser_fixture_identities()
    max_residual = 0.0
    paired_count = 0
    for row, binding in zip(rows, index["cases"]):
        case_id = row["case"]
        expected_uuid, expected_hash = identities[case_id]
        if (row.get("presetUuid") != expected_uuid
                or row.get("presetSha256") != expected_hash
                or binding.get("presetUuid") != expected_uuid
                or binding.get("presetSha256") != expected_hash):
            raise ValueError(f"{case_id} does not match its frozen preset identity.")
        if (row.get("status") != "metric-pass"
                or row.get("closePass") is not True
                or row.get("residualMatches") is not True
                or row.get("exactSolsticeRepeats") is not True
                or row.get("repeatsPerEngine") != 3):
            raise ValueError(f"{case_id} is not a complete isolated close pass.")
        runs = ((row.get("audioFiles") or {}).get("runs") or [])
        if len(runs) != 3:
            raise ValueError(f"{case_id} does not have three isolated A/B pairs.")
        native_hashes = [run.get("solsticeTrimmedSha256") for run in runs]
        if (len(set(native_hashes)) != 1
                or any(parity_report.SHA256_PATTERN.fullmatch(value or "") is None
                       for value in native_hashes)):
            raise ValueError(f"{case_id} has no exact native repeat proof.")
        metrics = {metric.get("name"): metric for metric in row.get("metrics") or []}
        for name in ("peakDb", "sideRmsDb"):
            metric = metrics.get(name) or {}
            difference = metric.get("difference")
            if (not isinstance(difference, (int, float))
                    or not math.isfinite(difference) or difference > 0.5):
                raise ValueError(f"{case_id} has no passing {name} close limit.")
        residual = row.get("residualRms")
        limit = row.get("residualTolerance")
        if (not isinstance(residual, (int, float)) or not math.isfinite(residual)
                or not isinstance(limit, (int, float)) or not math.isfinite(limit)
                or residual > limit):
            raise ValueError(f"{case_id} has invalid close residual evidence.")
        max_residual = max(max_residual, float(residual))
        self_control = case_id.endswith("Phaser Dry / Wet/0")
        if self_control:
            if row.get("exactZeroMix") is not True:
                raise ValueError(f"{case_id} is not an exact zero-mix control.")
        else:
            paired_runs = ((row.get("pairedDryAudio") or {}).get("equator2") or [])
            if len(paired_runs) != 3:
                raise ValueError(f"{case_id} has incomplete paired dry audio.")
            paired_count += 3
        if row.get("dryInputAudioSha256") != dry_hashes:
            raise ValueError(f"{case_id} has mismatched dry input hashes.")
    if paired_count != 78 or index.get("pairedCaseWavCount") != 240:
        raise ValueError("The isolated Phaser campaign WAV count changed.")
    return {
        "caseCount": 27,
        "closePassCount": 27,
        "maxResidualRms": max_residual,
        "caseWavCount": 162,
        "pairedDryWavCount": paired_count,
        "commonDryWavCount": 3,
    }


def validate_flanger_campaign(campaign):
    cases = campaign.get("cases")
    if not isinstance(cases, list) or len(cases) != 24:
        raise ValueError("The Flanger campaign does not contain the exact 24 cases.")
    if campaign.get("caseCount") != 24:
        raise ValueError("The Flanger campaign caseCount is not 24.")
    if [case.get("id") for case in cases] != list(EXPECTED_FLANGER_CASE_IDS):
        raise ValueError("The Flanger campaign case IDs changed.")
    anchors = campaign.get("anchors")
    expected_anchors = (
        ("anchor-wavetable-default", 0),
        ("anchor-wavetable-default", 10),
        ("anchor-wavetable-default", 20),
        ("anchor-wavetable-default", 24),
    )
    if (not isinstance(anchors, list)
            or [(anchor.get("id"), anchor.get("position"))
                for anchor in anchors] != list(expected_anchors)):
        raise ValueError("The Flanger anchor schedule is incomplete.")
    for anchor in anchors:
        if anchor.get("measured") is not True:
            raise ValueError("A Flanger anchor was not measured.")
        _same_run_hashes(anchor, "equator2", 2, require_equal=False)
        _same_run_hashes(anchor, "solstice", 2)

    expected_hashes = flanger_fixture_hashes()
    audible_count = 0
    for case in cases:
        case_id = case.get("id")
        preset_hash = case.get("preset", {}).get("sha256")
        if (not isinstance(preset_hash, str)
                or parity_report.SHA256_PATTERN.fullmatch(preset_hash) is None):
            raise ValueError(f"{case_id} has no valid preset SHA-256 identity.")
        if preset_hash != expected_hashes[case_id]:
            raise ValueError(f"{case_id} does not match its frozen preset SHA-256.")
        if case.get("audio", {}).get("repeatsPerEngine") != 3:
            raise ValueError(f"{case_id} does not have three repeats per engine.")
        if case.get("runs", {}).get("exactSolsticeRepeats") is not True:
            raise ValueError(f"{case_id} does not have sample-identical Solstice repeats.")
        _same_run_hashes(case, "equator2", 3, require_equal=False)
        _same_run_hashes(case, "solstice", 3)
        expected_control = EXPECTED_FLANGER_CONTROLS.get(case_id, "")
        if case.get("controlCaseId") != expected_control:
            raise ValueError(f"{case_id} has the wrong audible control.")
        if expected_control:
            audible = case.get("audibleChange")
            if (case.get("status") != "audible-pass"
                    or not isinstance(audible, dict)
                    or audible.get("controlCaseId") != expected_control
                    or not isinstance(audible.get("metric"), str)
                    or not _finite_number(audible, "difference", case_id)
                    > _finite_number(audible, "tolerance", case_id)):
                raise ValueError(f"{case_id} has no audible control pass.")
            audible_count += 1
        elif case.get("status") != "metric-pass":
            raise ValueError(f"{case_id} is not a metric pass.")
        metrics = case.get("metrics")
        if not isinstance(metrics, dict) or not metrics:
            raise ValueError(f"{case_id} has no complete metric evidence.")
        if any(metric.get("matches") is not True
               for metric in metrics.values() if isinstance(metric, dict)):
            raise ValueError(f"{case_id} has a failing end-to-end metric.")
    if audible_count != 8:
        raise ValueError("The Flanger campaign does not contain eight audible controls.")
    expected_counts = {
        "silence-pass": 0,
        "metric-pass": 16,
        "audible-pass": 8,
        "mismatch": 0,
        "blocked": 0,
    }
    if campaign.get("statusCounts") != expected_counts:
        raise ValueError("The Flanger campaign status counts changed.")


def validate_flanger_isolated(run_dir):
    indexes = sorted(run_dir.glob("**/index.json"))
    shards = []
    for path in indexes:
        index = json.loads(path.read_text(encoding="utf-8"))
        if index.get("campaign") == "flanger-isolated":
            shards.append((path, index))
    if len(shards) == 1 and shards[0][1].get("selectedCases") == 24:
        index = shards[0][1]
        rows = index.get("cases")
        run = shards[0][0].parent
        runs = [(run.relative_to(run_dir).as_posix(), index)]
    elif len(shards) == 24:
        rows = []
        runs = []
        for path, index in shards:
            case_rows = index.get("cases")
            if (index.get("selectedCases") != 1 or index.get("renderedCases") != 1
                    or index.get("reportRows") != 1 or index.get("repeatsPerEngine") != 3
                    or index.get("closePassCount") != 1
                    or not isinstance(case_rows, list) or len(case_rows) != 1):
                raise ValueError("A Flanger isolated shard is incomplete.")
            rows.append(case_rows[0])
            runs.append((path.parent.relative_to(run_dir).as_posix(), index))
        rows.sort(key=lambda row: EXPECTED_FLANGER_CASE_IDS.index(row.get("case")))
        runs.sort(key=lambda item: EXPECTED_FLANGER_CASE_IDS.index(
            item[1]["cases"][0]["case"]))
        index = {"cases": rows, "strictPassCount": 0, "closePassCount": 0}
    else:
        raise ValueError("The Flanger isolated run has no complete indexed campaign.")
    if [row.get("case") for row in rows] != list(EXPECTED_FLANGER_CASE_IDS):
        raise ValueError("The Flanger isolated case IDs or order changed.")
    expected_hashes = flanger_fixture_hashes()
    strict_count = 0
    for row in rows:
        case_id = row.get("case")
        if row.get("presetSha256") != expected_hashes[case_id]:
            raise ValueError(f"{case_id} does not match its frozen preset SHA-256.")
        if (row.get("status") not in {"metric-pass", "silence-pass"}
                or row.get("closePass") is not True
                or row.get("strictResidualTolerance") != 1.0 / 32768.0):
            raise ValueError(f"{case_id} has no close family pass.")
        strict_count += int(row.get("strictPass") is True)
        residual = _finite_number(row, "residualRms", case_id)
        reference_rms = _finite_number(row, "referenceRms", case_id)
        close_limit = max(1.0 / 32768.0, 0.03162277660168379 * reference_rms)
        if (not math.isclose(
                _finite_number(row, "residualTolerance", case_id),
                close_limit, rel_tol=1.0e-12, abs_tol=1.0e-15)
                or residual > close_limit):
            raise ValueError(f"{case_id} exceeds its close residual limit.")
        audio = row.get("audioFiles") or {}
        if (len(audio.get("equator2") or []) != 3
                or len(audio.get("solstice") or []) != 3):
            raise ValueError(f"{case_id} has no three-repeat A/B audio.")
        if case_id.endswith("Dry / Wet/0"):
            if "pairedDryAudio" in row:
                raise ValueError(f"{case_id} has a redundant paired dry control.")
        elif len((row.get("pairedDryAudio") or {}).get("equator2") or []) != 3:
            raise ValueError(f"{case_id} has no complete paired input.")
    if strict_count != sum(
            int(case.get("strictPassCount") or 0) for _, case in runs):
        raise ValueError("The Flanger strict count disagrees with its rows.")
    expected_manifest = file_hash(EFFECT_FIXTURE_PATH)
    for path, case_index in runs:
        folder = run_dir / path
        if file_hash(folder / case_index["evidence"]) != case_index.get("evidenceSha256"):
            raise ValueError("The Flanger isolated evidence hash changed.")
        if file_hash(folder / case_index["report"]) != case_index.get("reportSha256"):
            raise ValueError("The Flanger isolated report hash changed.")
        if case_index.get("inputs", {}).get("manifestSha256") != expected_manifest:
            raise ValueError("The Flanger isolated manifest hash changed.")
    summary = {
        "schema": "solstice.flanger-isolated-index",
        "schemaVersion": 1,
        "caseCount": 24,
        "closePassCount": len(rows),
        "strictPassCount": strict_count,
        "repeatsPerEngine": 3,
        "manifestSha256": expected_manifest,
        "maximumResidualRms": max(float(row["residualRms"]) for row in rows),
        "cases": rows,
        "runs": [path for path, _ in runs],
    }
    (run_dir / "index.json").write_text(
        json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return summary


def run_flanger_isolated_shards(executable, run_dir):
    run_dir.mkdir(parents=True, exist_ok=True)
    for number, case_id in enumerate(EXPECTED_FLANGER_CASE_IDS, 1):
        shard = run_dir / f"{number:02d}"
        existing = list(shard.glob("**/index.json"))
        if len(existing) == 1:
            try:
                previous = json.loads(existing[0].read_text(encoding="utf-8"))
                rows = previous.get("cases") or []
                if (previous.get("selectedCases") == 1
                        and len(rows) == 1 and rows[0].get("case") == case_id):
                    print(f"Resume: {case_id}", flush=True)
                    continue
            except (OSError, json.JSONDecodeError):
                pass
        print(f"[{number}/24] {case_id}", flush=True)
        code = -1
        for attempt in range(1, 4):
            shutil.rmtree(shard, ignore_errors=True)
            shard.mkdir(parents=True, exist_ok=True)
            environment = dict(os.environ)
            environment["SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT"] = str(shard)
            environment["SOLSTICE_DIFFERENTIAL_FILTER"] = case_id
            environment["SOLSTICE_DIFFERENTIAL_EXACT_FILTER"] = "1"
            code = run_bounded_reference_process([
                str(executable),
                "--test-case=run isolated Flanger transfer campaign",
            ], environment, shard)
            if code == 0:
                break
            print(f"Retry {attempt}/3 after host exit {code}.", flush=True)
        if code != 0:
            raise RuntimeError(f"The Flanger isolated shard failed: {case_id}.")
    return validate_flanger_isolated(run_dir)


def run_flanger_end_to_end_shards(executable, run_dir):
    run_dir.mkdir(parents=True, exist_ok=True)
    expected_hashes = flanger_fixture_hashes()
    provenance = campaign_provenance(executable)
    cases = {}
    artifact_folders = {}
    reference_hashes = {}
    expected_runner = parity_report.validate_campaign_provenance(provenance)
    for number, case_id in enumerate(EXPECTED_FLANGER_CASE_IDS, 1):
        shard = run_dir / f"{number:02d}"
        identifier = f"flanger-{number:02d}"
        existing = list(shard.glob("**/campaign.json"))
        if len(existing) == 1:
            try:
                previous = json.loads(existing[0].read_text(encoding="utf-8"))
                rows = previous.get("cases") or []
                if (previous.get("caseCount") == 1
                        and len(rows) == 1 and rows[0].get("id") == case_id):
                    row = rows[0]
                    if (row.get("status") != "metric-pass"
                            or row.get("preset", {}).get("sha256")
                            != expected_hashes[case_id]
                            or row.get("audio", {}).get("repeatsPerEngine") != 3
                            or row.get("runs", {}).get("exactSolsticeRepeats") is not True):
                        raise ValueError(f"{case_id} has no completed metric pass.")
                    _same_run_hashes(row, "equator2", 3, require_equal=False)
                    _same_run_hashes(row, "solstice", 3)
                    if (not isinstance(row.get("metrics"), dict) or not row["metrics"]
                            or any(metric.get("matches") is not True
                                   for metric in row["metrics"].values()
                                   if isinstance(metric, dict))):
                        raise ValueError(f"{case_id} has incomplete completed metrics.")
                    solstice = row.get("engines", {}).get("solstice") or {}
                    parity_report.validate_engine_identities(
                        case_id, row.get("referenceEngine"),
                        row.get("engines", {}).get("equator2"),
                        solstice.get("runnerSha256"), expected_runner, reference_hashes)
                    cases[case_id] = row
                    artifact_folders[case_id] = existing[0].parent
                    print(f"Resume: {case_id}", flush=True)
                    continue
            except (OSError, json.JSONDecodeError):
                pass
        print(f"[{number}/24] {case_id}", flush=True)
        code = -1
        for attempt in range(1, 4):
            shutil.rmtree(shard, ignore_errors=True)
            shard.mkdir(parents=True, exist_ok=True)
            environment = campaign_environment(
                os.environ, shard, identifier, case_id)
            environment["SOLSTICE_DIFFERENTIAL_EXACT_FILTER"] = "1"
            code = run_bounded_reference_process(
                [str(executable), CAMPAIGN_TEST],
                environment, shard / identifier)
            if code == 0:
                break
            print(f"Retry {attempt}/3 after host exit {code}.", flush=True)
        if code != 0:
            raise RuntimeError(f"The Flanger end-to-end shard failed: {case_id}.")
        campaign_paths = list(shard.glob("**/campaign.json"))
        index_paths = list(shard.glob("**/index.json"))
        if len(campaign_paths) != 1 or len(index_paths) != 1:
            raise ValueError(f"{case_id} has no complete campaign artifact.")
        campaign = json.loads(campaign_paths[0].read_text(encoding="utf-8"))
        index = json.loads(index_paths[0].read_text(encoding="utf-8"))
        rows = campaign.get("cases")
        if (campaign.get("caseCount") != 1
                or not isinstance(rows, list) or len(rows) != 1
                or rows[0].get("id") != case_id):
            raise ValueError(f"{case_id} selected the wrong end-to-end row.")
        row = rows[0]
        if (row.get("status") != "metric-pass"
                or row.get("preset", {}).get("sha256") != expected_hashes[case_id]
                or row.get("audio", {}).get("repeatsPerEngine") != 3
                or row.get("runs", {}).get("exactSolsticeRepeats") is not True):
            raise ValueError(f"{case_id} has no exact three-repeat metric pass.")
        _same_run_hashes(row, "equator2", 3, require_equal=False)
        _same_run_hashes(row, "solstice", 3)
        if not isinstance(row.get("metrics"), dict) or not row["metrics"]:
            raise ValueError(f"{case_id} has no end-to-end metrics.")
        if any(metric.get("matches") is not True
               for metric in row["metrics"].values()
               if isinstance(metric, dict)):
            raise ValueError(f"{case_id} has a failing end-to-end metric.")
        solstice = row.get("engines", {}).get("solstice") or {}
        parity_report.validate_engine_identities(
            case_id, row.get("referenceEngine"), row.get("engines", {}).get("equator2"),
            solstice.get("runnerSha256"), expected_runner, reference_hashes)
        cases[case_id] = row
        artifact_folders[case_id] = index_paths[0].parent
        if len(index.get("cases") or []) != 3:
            raise ValueError(f"{case_id} has no case and anchor WAV index rows.")
    controls = []
    for case_id, control_id in EXPECTED_FLANGER_CONTROLS.items():
        case_index = json.loads(
            (artifact_folders[case_id] / "index.json").read_text(encoding="utf-8"))
        control_index = json.loads(
            (artifact_folders[control_id] / "index.json").read_text(encoding="utf-8"))
        case_runs = case_index["cases"][0]["runs"]
        control_runs = control_index["cases"][0]["runs"]
        residuals = []
        for case_run, control_run in zip(case_runs, control_runs):
            case_path = artifact_folders[case_id] / case_run["equator2A"]
            control_path = artifact_folders[control_id] / control_run["equator2A"]
            _, case_channels, case_values, _ = (
                parity_report.read_float_wav_payload(case_path))
            _, control_channels, control_values, _ = (
                parity_report.read_float_wav_payload(control_path))
            if (case_channels != 2 or case_channels != control_channels
                    or len(case_values) != len(control_values)):
                raise ValueError(f"{case_id} has incompatible audible control audio.")
            residuals.append(math.sqrt(
                sum((left - right) ** 2
                    for left, right in zip(case_values, control_values))
                / len(case_values)))
        if min(residuals) <= 1.0 / 32768.0:
            raise ValueError(f"{case_id} has no audible setting change.")
        audible = {
            "controlCaseId": control_id,
            "metric": "alignedResidualRms",
            "difference": max(residuals),
            "tolerance": 1.0 / 32768.0,
        }
        cases[case_id]["status"] = "audible-pass"
        cases[case_id]["audibleChange"] = audible
        controls.append(audible)
    ordered = [cases[case_id] for case_id in EXPECTED_FLANGER_CASE_IDS]
    counts = {
        "silence-pass": 0,
        "metric-pass": 16,
        "audible-pass": 8,
        "mismatch": 0,
        "blocked": 0,
    }
    summary = {
        "schema": "solstice.differential-campaign",
        "schemaVersion": 2,
        "caseCount": 24,
        "statusCounts": counts,
        "provenance": provenance,
        "cases": ordered,
        "audibleControlCount": len(controls),
        "audibleControlRuns": controls,
        "shards": [
            artifact_folders[case_id].relative_to(run_dir).as_posix()
            for case_id in EXPECTED_FLANGER_CASE_IDS
        ],
    }
    (run_dir / "campaign.json").write_text(
        json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return summary


def room_fixture_hashes():
    primary = {}
    with EFFECT_FIXTURE_PATH.open(encoding="utf-8") as source:
        for line in source:
            row = json.loads(line)
            case_id = row.get("case")
            if case_id in EXPECTED_ROOM_REVERB_CASE_IDS:
                primary[case_id] = row.get("presetSha256")
    paired_data = json.loads(ROOM_PAIRED_FIXTURE_PATH.read_text(encoding="utf-8"))
    paired = {
        row.get("case"): row.get("pairedDryPresetSha256")
        for row in paired_data.get("cases") or []
    }
    expected = set(EXPECTED_ROOM_REVERB_CASE_IDS)
    if set(primary) != expected or set(paired) != expected:
        raise ValueError("The frozen Room Reverb preset hashes are incomplete.")
    return primary, paired


def model_distortion_fixtures():
    result = {}
    with EFFECT_FIXTURE_PATH.open(encoding="utf-8") as source:
        for line in source:
            row = json.loads(line)
            if row.get("case") in EXPECTED_MODEL_DISTORTION_CASE_IDS:
                result[row["case"]] = row
    if set(result) != set(EXPECTED_MODEL_DISTORTION_CASE_IDS):
        raise ValueError("The frozen Model Distortion fixtures are incomplete.")
    return result


def validate_model_distortion_campaign(campaign):
    cases = campaign.get("cases")
    expected = list(EXPECTED_MODEL_DISTORTION_CASE_IDS)
    if not isinstance(cases, list) or [case.get("id") for case in cases] != expected:
        raise ValueError(
            "The Model Distortion campaign does not contain the exact 44 cases.")
    frozen = model_distortion_fixtures()
    silence_ids = {
        "Model Dist/slot-1/Effect 1 Model Distortion Input Gain/0",
        "Model Dist/slot-1/Effect 1 Model Distortion Output Gain/0",
    }
    status_counts = collections.Counter()
    proof = campaign.get("modelDistortionProof") or {}
    if (proof.get("caseCount") != 44
            or proof.get("audibleControlCount") != 7
            or proof.get("exactEmptyRack") is not True):
        raise ValueError("The Model Distortion campaign has incomplete family proof.")
    strict_end_to_end = proof.get("strictEndToEndPassCount")
    close_end_to_end = proof.get("closeEndToEndPassCount")
    if (not isinstance(strict_end_to_end, int)
            or not isinstance(close_end_to_end, int)
            or strict_end_to_end < 37
            or close_end_to_end > 5
            or strict_end_to_end + close_end_to_end != 42):
        raise ValueError("The Model Distortion end-to-end close proof is incomplete.")
    controls = proof.get("audibleControls")
    if (not isinstance(controls, list) or len(controls) != 7
            or any(control.get("pass") is not True for control in controls)):
        raise ValueError("The Model Distortion campaign has a masked control.")
    for case in cases:
        case_id = case["id"]
        expected_row = frozen[case_id]
        preset = case.get("preset") or {}
        if (preset.get("sha256") != expected_row.get("presetSha256")
                or preset.get("uuid") != expected_row.get("presetUuid")):
            raise ValueError(f"{case_id} changed its frozen preset identity.")
        requested = (case.get("requested") or {}).get("parameters") or {}
        expected_request = {expected_row["field"]: expected_row["value"]}
        if (expected_row["field"] == "Effect 1 Type"
                and requested == {"Effect 1 Type": "12.0"}):
            requested = expected_request
        if requested != expected_request:
            raise ValueError(f"{case_id} changed its requested parameter.")
        if case.get("audio", {}).get("repeatsPerEngine") != 3:
            raise ValueError(f"{case_id} does not have three repeats per engine.")
        runs = case.get("runs") or {}
        if (len(runs.get("equator2") or []) != 3
                or len(runs.get("solstice") or []) != 3
                or runs.get("exactSolsticeRepeats") is not True):
            raise ValueError(f"{case_id} has no exact three-repeat native proof.")
        expected_status = "silence-pass" if case_id in silence_ids else "metric-pass"
        if case.get("status") != expected_status:
            raise ValueError(f"{case_id} has no expected {expected_status}.")
        close_metrics = case.get("endToEndCloseMetrics")
        if case.get("endToEndClosePass") is True:
            if not isinstance(close_metrics, list) or not close_metrics:
                raise ValueError(f"{case_id} has no close-metric evidence.")
        status_counts[case["status"]] += 1
    anchors = campaign.get("anchors")
    expected_anchors = [0, 10, 20, 30, 40, 44]
    if (not isinstance(anchors, list)
            or [anchor.get("position") for anchor in anchors] != expected_anchors):
        raise ValueError("The Model Distortion anchor schedule changed.")
    for anchor in anchors:
        runs = anchor.get("runs") or {}
        if (len(runs.get("equator2") or []) != 3
                or len(runs.get("solstice") or []) != 3):
            raise ValueError("A Model Distortion anchor has no three-repeat evidence.")
    if status_counts != {"metric-pass": 42, "silence-pass": 2}:
        raise ValueError(
            "The Model Distortion campaign needs 42 metric passes and 2 silence passes.")


def utility_fixture_hashes():
    result = {}
    with EFFECT_FIXTURE_PATH.open(encoding="utf-8") as source:
        for line in source:
            row = json.loads(line)
            if row.get("case") in EXPECTED_UTILITY_GAIN_CASE_IDS:
                result[row["case"]] = row.get("presetSha256")
    if set(result) != set(EXPECTED_UTILITY_GAIN_CASE_IDS):
        raise ValueError("The frozen Utility Gain preset hashes are incomplete.")
    return result


def _validate_utility_comparison(
        case_id, comparison, expected_silence=False, require_accepted=True):
    if not isinstance(comparison, dict):
        raise ValueError(f"{case_id} has no Utility Gain comparison.")
    residual = _finite_number(comparison, "residualRms", case_id)
    reference = _finite_number(comparison, "referenceRms", case_id)
    close_limit = _finite_number(comparison, "closeLimit", case_id)
    peak = _finite_number(comparison, "peakDifferenceDb", case_id)
    side = _finite_number(comparison, "sideDifferenceDb", case_id)
    if min(residual, reference, close_limit, peak, side) < 0.0:
        raise ValueError(f"{case_id} has a negative Utility Gain comparison value.")
    expected_limit = max(1.0 / 32768.0, 0.0316 * reference)
    if not math.isclose(close_limit, expected_limit, rel_tol=1.0e-12, abs_tol=1.0e-12):
        raise ValueError(f"{case_id} has a contradictory Utility close limit.")
    exact = comparison.get("exact") is True
    strict = comparison.get("strict") is True
    silence = comparison.get("silence") is True
    close = comparison.get("close") is True
    one_sided = comparison.get("oneSidedSilence") is True
    expected_close = (
        not one_sided and residual <= close_limit and peak <= 0.5 and side <= 0.5)
    if close != expected_close:
        raise ValueError(f"{case_id} has a contradictory Utility close result.")
    if silence != expected_silence:
        raise ValueError(f"{case_id} has the wrong Utility silence role.")
    if one_sided or (require_accepted and not (exact or strict or close or silence)):
        raise ValueError(f"{case_id} has no accepted Utility comparison.")
    metrics = comparison.get("metrics")
    if (not isinstance(metrics, dict)
            or (not metrics and not expected_silence)):
        raise ValueError(f"{case_id} has incomplete Utility comparison metrics.")
    if strict and any(metric.get("matches") is not True for metric in metrics.values()):
        raise ValueError(f"{case_id} has a strict comparison with a failed metric.")
    return exact, strict, close


def validate_utility_gain_campaign(
        campaign, expected_ids=EXPECTED_UTILITY_GAIN_CASE_IDS):
    cases = campaign.get("cases")
    expected_ids = list(expected_ids)
    if not isinstance(cases, list) or len(cases) != len(expected_ids):
        raise ValueError(
            f"The Utility Gain campaign does not contain its {len(expected_ids)} frozen cases.")
    if campaign.get("provenance", {}).get("sourceDirty") is not False:
        raise ValueError("The Utility Gain proof must come from a clean source tree.")
    if [case.get("id") for case in cases] != expected_ids:
        raise ValueError("The Utility Gain campaign case IDs changed.")
    anchors = campaign.get("anchors")
    positions = [0, *range(10, len(cases), 10), len(cases)]
    expected_anchors = [("anchor-wavetable-default", position) for position in positions]
    if (not isinstance(anchors, list)
            or [(anchor.get("id"), anchor.get("position"))
                for anchor in anchors] != expected_anchors):
        raise ValueError("The Utility Gain anchor schedule changed.")
    for anchor in anchors:
        if anchor.get("measured") is not True:
            raise ValueError("A Utility Gain anchor was not measured.")
        _same_run_hashes(anchor, "equator2", 2, require_equal=False)
        _same_run_hashes(anchor, "solstice", 2, require_equal=False)

    expected_hashes = utility_fixture_hashes()
    exact_count = strict_count = close_count = control_count = control_pass_count = 0
    silence_count = 0
    for case in cases:
        case_id = case.get("id")
        expected_control = EXPECTED_UTILITY_CONTROLS.get(case_id, "")
        if case.get("controlCaseId") != expected_control:
            raise ValueError(f"{case_id} has the wrong one-field control.")
        control_count += bool(expected_control)
        if case.get("utilityControlPass") is not True:
            raise ValueError(f"{case_id} failed its one-field control direction.")
        if expected_control:
            control_pass_count += 1
            signed = _finite_number(
                case, "utilityControlSignedResidual", case_id)
            if ("Phase Shift" in case_id or "Output Config" in case_id) and signed > 1.0 / 32768.0:
                raise ValueError(f"{case_id} failed the signed channel control.")
        if case.get("audio", {}).get("repeatsPerEngine") != 3:
            raise ValueError(f"{case_id} does not have three repeats per engine.")
        for engine in ("equator2", "pairedInput", "isolated", "solstice"):
            _same_run_hashes(case, engine, 3)
        for repeat in ("exactReferenceRepeats", "exactPairedInputRepeats",
                       "exactIsolatedRepeats", "exactSolsticeRepeats"):
            if case.get(repeat) is not True:
                raise ValueError(f"{case_id} does not have exact {repeat}.")
        if case.get("sourceSampleIdentity") is not True:
            raise ValueError(f"{case_id} does not retain the paired source identity.")
        preset_hash = case.get("preset", {}).get("sha256")
        if preset_hash != expected_hashes[case_id]:
            raise ValueError(f"{case_id} does not match its frozen preset SHA-256.")
        if case.get("utilityParityPass") is not True:
            raise ValueError(f"{case_id} has no Utility parity pass.")
        expected_silence = case_id == EXPECTED_UTILITY_GAIN_CASE_IDS[1]
        if case.get("utilitySilencePass") is not expected_silence:
            raise ValueError(f"{case_id} has the wrong Utility silence pass state.")
        isolated = _validate_utility_comparison(
            case_id, case.get("isolatedUtility"), expected_silence)
        _validate_utility_comparison(
            case_id, case.get("endToEndUtility"), expected_silence,
            require_accepted=False)
        exact_count += isolated[0]
        strict_count += isolated[1]
        close_count += isolated[2]
        silence_count += expected_silence
        expected_status = (
            "silence-pass" if expected_silence
            else "audible-pass" if expected_control else "metric-pass")
        if case.get("status") != expected_status:
            raise ValueError(f"{case_id} has the wrong pass status.")

    proof = campaign.get("utilityGainProof")
    expected = {
        "caseCount": len(cases),
        "passCount": len(cases),
        "silencePassCount": silence_count,
        "controlCount": control_count,
        "controlPassCount": control_pass_count,
        "exactComparisonCount": exact_count,
        "strictComparisonCount": strict_count,
        "closeComparisonCount": close_count,
    }
    if not isinstance(proof, dict) or proof != expected:
        raise ValueError("The Utility Gain proof aggregate does not match its rows.")
    audible_count = control_count - silence_count
    expected_status_counts = {
        "silence-pass": silence_count,
        "metric-pass": len(cases) - silence_count - audible_count,
        "audible-pass": audible_count,
        "mismatch": 0, "blocked": 0}
    if campaign.get("statusCounts") != expected_status_counts:
        raise ValueError("The Utility Gain campaign needs all exact, strict, or close passes.")


def validate_room_reverb_campaign(campaign):
    cases = campaign.get("cases")
    if not isinstance(cases, list) or len(cases) != 13:
        raise ValueError("The Room Reverb campaign does not contain the exact 13 cases.")
    proof = campaign.get("roomReverbProof")
    if not isinstance(proof, dict):
        raise ValueError("The Room Reverb campaign has no strict proof.")
    provenance = campaign.get("provenance") or {}
    if provenance.get("sourceDirty") is not False:
        raise ValueError(
            "The Room Reverb proof must come from a clean source tree.")
    source_revision = provenance.get("sourceRevision")
    ancestry = subprocess.run(
        ["git", "-C", str(REPO), "merge-base", "--is-ancestor",
         str(source_revision or ""), "HEAD"],
        capture_output=True, text=True, check=False)
    if ancestry.returncode != 0:
        raise ValueError(
            "The Room Reverb sourceRevision is not an ancestor of branch HEAD.")

    expected_ids = list(EXPECTED_ROOM_REVERB_CASE_IDS)
    if [case.get("id") for case in cases] != expected_ids:
        raise ValueError("The Room Reverb campaign case IDs changed.")
    expected_primary_hashes, expected_paired_hashes = room_fixture_hashes()
    anchors = campaign.get("anchors")
    expected_anchors = [
        ("anchor-wavetable-default", 0),
        ("anchor-wavetable-default", 10),
        ("anchor-wavetable-default", 13),
    ]
    if (not isinstance(anchors, list)
            or [(anchor.get("id"), anchor.get("position"))
                for anchor in anchors] != expected_anchors):
        raise ValueError("The Room Reverb anchor schedule changed.")
    for anchor in anchors:
        if anchor.get("measured") is not True:
            raise ValueError("A Room Reverb anchor was not measured.")
        _same_run_hashes(anchor, "equator2", 2, require_equal=False)
        _same_run_hashes(anchor, "solstice", 2, require_equal=False)
    expected_self_control_count = 0
    source_identity_hash = None
    residuals = []
    for case in cases:
        case_id = case.get("id")
        expected_self_control = case_id == ROOM_REVERB_SELF_CONTROL_ID
        if case.get("selfControl") is not expected_self_control:
            raise ValueError(f"{case_id} has the wrong self-control role.")
        expected_self_control_count += int(expected_self_control)
        if case.get("strictPass") is not True:
            raise ValueError(f"{case_id} has no strict pass.")
        direct_metrics = case.get("metrics")
        if not isinstance(direct_metrics, dict) or set(direct_metrics) != (
                ROOM_REVERB_DIRECT_METRIC_NAMES):
            raise ValueError(f"{case_id} has an incomplete direct metric set.")
        if any(not isinstance(metric, dict)
               for metric in direct_metrics.values()):
            raise ValueError(f"{case_id} has an invalid direct metric.")
        if any(
                not _validate_isolated_metric(
                    case_id, dict(metric, name=name))
                for name, metric in direct_metrics.items()):
            raise ValueError(f"{case_id} has a failing direct metric.")
        if case.get("metricsComplete") is not True or case.get("metricsPass") is not True:
            raise ValueError(f"{case_id} has incomplete or failing transfer metrics.")
        if case.get("tailMetricsComplete") is not True:
            raise ValueError(f"{case_id} has incomplete tail metrics.")
        tail_names = {
            "tail1LevelDb", "tail1DecayDb", "tail2LevelDb", "tail2DecayDb"
        }
        isolated = case.get("isolatedMetrics")
        if not isinstance(isolated, list):
            raise ValueError(f"{case_id} has no isolated tail metrics.")
        isolated_names_list = [
            metric.get("name") for metric in isolated
            if isinstance(metric, dict)
        ]
        isolated_names = set(isolated_names_list)
        if len(isolated_names_list) != len(isolated_names) or not isolated_names:
            raise ValueError(f"{case_id} has duplicate or empty isolated metrics.")
        if isolated_names != ROOM_REVERB_METRIC_NAMES:
            raise ValueError(f"{case_id} has an incomplete isolated metric set.")
        if not tail_names.issubset(isolated_names):
            raise ValueError(f"{case_id} has missing tail metrics.")
        isolated_by_name = {metric["name"]: metric for metric in isolated}
        for name in direct_metrics:
            _compare_direct_isolated_metric(
                case_id, direct_metrics[name], isolated_by_name[name])
        if any(not _validate_isolated_metric(case_id, metric) for metric in isolated):
            raise ValueError(f"{case_id} has a failing isolated metric.")
        for name in ("exactSolsticeRepeats", "exactReferenceRepeats",
                     "exactPairedInputRepeats", "exactIsolatedRepeats"):
            if case.get(name) is not True:
                raise ValueError(f"{case_id} does not have exact {name}.")
        if case.get("audio", {}).get("repeatsPerEngine") != 3:
            raise ValueError(f"{case_id} does not have three repeats per engine.")
        equator2_hash = _same_run_hashes(case, "equator2", 3)
        paired_hash = _same_run_hashes(case, "pairedDry", 3)
        _same_run_hashes(case, "solstice", 3)
        preset_hash = case.get("preset", {}).get("sha256")
        if (not isinstance(preset_hash, str)
                or parity_report.SHA256_PATTERN.fullmatch(preset_hash) is None):
            raise ValueError(f"{case_id} has no valid preset SHA-256 identity.")
        if preset_hash != expected_primary_hashes[case_id]:
            raise ValueError(f"{case_id} does not match its frozen preset SHA-256.")
        paired_preset_hash = case.get("preset", {}).get("pairedDrySha256")
        if (not isinstance(paired_preset_hash, str)
                or parity_report.SHA256_PATTERN.fullmatch(paired_preset_hash) is None):
            raise ValueError(f"{case_id} has no valid paired input preset identity.")
        if paired_preset_hash != expected_paired_hashes[case_id]:
            raise ValueError(f"{case_id} does not match its frozen paired input SHA-256.")
        if expected_self_control:
            if case.get("sourceSampleIdentity") is not False:
                raise ValueError(f"{case_id} has the wrong source identity control state.")
            if (paired_preset_hash != case.get("preset", {}).get("sha256")
                    or paired_hash != equator2_hash):
                raise ValueError(
                    f"{case_id} does not bind the paired input to its source.")
        else:
            if case.get("sourceSampleIdentity") is not True:
                raise ValueError(f"{case_id} does not pass source sample identity.")
            if source_identity_hash is None:
                source_identity_hash = paired_hash
            elif paired_hash != source_identity_hash:
                raise ValueError(f"{case_id} has a different paired source input.")
        residual = case.get("isolatedResidualRms")
        residual_bound = case.get("isolatedResidualBound")
        if not isinstance(residual, (int, float)) or not math.isfinite(residual):
            raise ValueError(f"{case_id} has no finite isolated residual.")
        if not isinstance(residual_bound, (int, float)) or not math.isfinite(residual_bound):
            raise ValueError(f"{case_id} has no finite isolated residual bound.")
        if residual < 0.0 or residual_bound != 1.0 / 32768.0 or residual >= residual_bound:
            raise ValueError(f"{case_id} exceeds its isolated residual bound.")
        if case.get("residualPass") is not True:
            raise ValueError(f"{case_id} has no residual pass.")
        if not expected_self_control:
            residuals.append(float(residual))

    parity_count = len(residuals)
    recomputed = {
        "caseCount": len(cases),
        "parityCaseCount": parity_count,
        "parityPassCount": sum(
            case.get("strictPass") is True
            for case in cases if case.get("selfControl") is False),
        "sourceIdentityPassCount": sum(
            case.get("sourceSampleIdentity") is True
            for case in cases if case.get("selfControl") is False),
        "selfControlCount": expected_self_control_count,
        "selfControlPassCount": sum(
            case.get("strictPass") is True
            for case in cases if case.get("selfControl") is True),
        "exactSolsticeRepeatCount": sum(
            case.get("exactSolsticeRepeats") is True for case in cases),
        "meanIsolatedResidualRms": sum(residuals) / parity_count,
        "maxIsolatedResidualRms": max(residuals),
        "residualBound": 1.0 / 32768.0,
    }
    if proof.get("sourceIdentityAnchorCase") != expected_ids[0]:
        raise ValueError(
            "The Room Reverb source identity anchor does not match the first parity row.")

    expected_counts = {
        "caseCount": 13,
        "parityCaseCount": 12,
        "parityPassCount": 12,
        "sourceIdentityPassCount": 12,
        "selfControlCount": 1,
        "selfControlPassCount": 1,
        "exactSolsticeRepeatCount": 13,
    }
    for key, expected in expected_counts.items():
        if recomputed[key] != expected or proof.get(key) != recomputed[key]:
            raise ValueError(
                f"The Room Reverb {key} aggregate does not match the 13 case rows.")
    for key in ("meanIsolatedResidualRms", "maxIsolatedResidualRms",
                "residualBound"):
        recorded = proof.get(key)
        if not isinstance(recorded, (int, float)) or not math.isfinite(recorded):
            raise ValueError(f"The Room Reverb {key} aggregate is not finite.")
        if not math.isclose(
                float(recorded), recomputed[key], rel_tol=1.0e-12, abs_tol=1.0e-15):
            raise ValueError(
                f"The Room Reverb {key} aggregate does not match the 13 case rows.")

    status_counts = dict.fromkeys(EXPECTED_STATUS_COUNTS, 0)
    observed_statuses = [case.get("status") for case in cases]
    if any(status not in status_counts for status in observed_statuses):
        raise ValueError("The Room Reverb campaign has an unknown row status.")
    for status, count in collections.Counter(observed_statuses).items():
        status_counts[status] = count
    if campaign.get("caseCount") != len(cases):
        raise ValueError("The Room Reverb campaign caseCount does not match its rows.")
    if campaign.get("statusCounts") != status_counts:
        raise ValueError("The Room Reverb status counts do not match its rows.")
    if status_counts["mismatch"] != 0 or status_counts["blocked"] != 0:
        raise ValueError("The Room Reverb campaign has mismatched or blocked rows.")
    if status_counts != {
            "silence-pass": 0, "metric-pass": 13, "audible-pass": 0,
            "mismatch": 0, "blocked": 0}:
        raise ValueError(
            "The Room Reverb campaign needs exactly 13 metric-pass rows.")
    if recomputed["maxIsolatedResidualRms"] >= recomputed["residualBound"]:
        raise ValueError(
            "The Room Reverb maximum residual is not below 1/32768.")


def _validate_room_reverb_wav(path, index, expected_hash):
    actual_hash = parity_report.wav_payload_hash(path)
    if actual_hash != expected_hash:
        raise ValueError(
            f"The Room Reverb WAV payload hash differs: {path}.")
    sample_rate, channels, values, _ = (
        parity_report.read_float_wav_payload(path))
    if (sample_rate != index.get("sampleRate")
            or channels != index.get("channels")
            or len(values) // channels != index.get("frames")):
        raise ValueError(
            f"The Room Reverb WAV header differs: {path}.")


def validate_room_reverb_index_files(run_dir, index):
    case_rows = {
        entry.get("caseId"): entry for entry in index.get("cases") or []
        if entry.get("caseId") in EXPECTED_ROOM_REVERB_CASE_IDS
    }
    if set(case_rows) != set(EXPECTED_ROOM_REVERB_CASE_IDS):
        raise ValueError("The Room Reverb index is missing a case row.")
    files = set()
    for entry in index.get("cases") or []:
        for run in entry.get("runs") or []:
            for key in ("equator2A", "solsticeB"):
                path = run.get(key)
                resolved = run_dir / path if isinstance(path, str) else run_dir
                if not resolved.is_file():
                    raise ValueError(f"The Room Reverb WAV is missing: {path}.")
                expected_hash = run.get(
                    "equator2TrimmedSha256" if key == "equator2A"
                    else "solsticeTrimmedSha256")
                _validate_room_reverb_wav(resolved, index, expected_hash)
                files.add(resolved.resolve())
    if len(files) != ROOM_REVERB_WAV_COUNT:
        raise ValueError("The Room Reverb run does not contain 90 WAV files.")


def validate_musical_index_files(run_dir, index):
    files = set()
    for entry in index.get("cases") or []:
        for item in entry.get("runs") or []:
            for engine, path_key, hash_key in (
                ("equator2", "equator2A", "equator2TrimmedSha256"),
                ("solstice", "solsticeB", "solsticeTrimmedSha256"),
            ):
                relative = Path(item.get(path_key, ""))
                path = (Path(run_dir) / relative).resolve()
                if path in files or Path(run_dir).resolve() not in path.parents:
                    raise ValueError("The musical WAV paths are not unique and local.")
                files.add(path)
                rate, channels, samples = parity_report.read_float_wav(path)
                if (rate != index.get("sampleRate")
                        or channels != index.get("channels")
                        or len(samples) != index.get("frames") * channels
                        or item.get(hash_key) != parity_report.wav_payload_hash(path)
                        or not samples
                        or any(not math.isfinite(sample) for sample in samples)
                        or max(abs(sample) for sample in samples) <= 0):
                    raise ValueError(
                        f"The musical {engine} WAV has invalid samples or hash.")
    if len(files) != 16:
        raise ValueError("The musical run does not contain 16 WAV files.")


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
    if [case.get("id") for case in campaign["cases"]] == list(
            EXPECTED_ROOM_REVERB_CASE_IDS):
        validate_room_reverb_index_files(run_dir, index)
    if campaign.get("mode") == "musical":
        validate_musical_index_files(run_dir, index)
    campaign_path.write_text(json.dumps(campaign, separators=(",", ":")) + "\n",
                             encoding="utf-8")
    index_path.write_text(json.dumps(index, separators=(",", ":")) + "\n", encoding="utf-8")
    copy = os.environ.get("SOLSTICE_DIFFERENTIAL_OUTPUT")
    if copy:
        Path(copy).resolve().write_text(
            json.dumps(campaign, separators=(",", ":")) + "\n", encoding="utf-8")
    return campaign, index


def reference_timeout_blocker(run_dir):
    """Return the reference timeout blocker, or None when no timeout occurred."""
    path = run_dir / "reference-timeout.json"
    if not path.is_file():
        return None
    blocker = json.loads(path.read_text(encoding="utf-8"))
    if (blocker.get("status") != "blocked"
            or blocker.get("stage") not in {
                "reference-load", "reference-state", "reference-render"}
            or not isinstance(blocker.get("caseId"), str)
            or not blocker["caseId"]
            or type(blocker.get("run")) is not int
            or blocker["run"] <= 0
            or type(blocker.get("timeoutMilliseconds")) not in (int, float)
            or not math.isfinite(blocker["timeoutMilliseconds"])
            or blocker["timeoutMilliseconds"] <= 0
            or not isinstance(blocker.get("message"), str)
            or not blocker["message"]):
        raise ValueError(f"{path} does not contain a valid blocked reference timeout.")
    return blocker


REFERENCE_STAGE_READ_ATTEMPTS = 20
REFERENCE_STAGE_READ_RETRY_SECONDS = 0.01


def reference_stage_marker(run_dir):
    """Return the active bounded reference stage, or None."""
    path = run_dir / "reference-stage.json"
    for attempt in range(REFERENCE_STAGE_READ_ATTEMPTS):
        try:
            text = path.read_text(encoding="utf-8")
            break
        except FileNotFoundError:
            return None
        except PermissionError as error:
            if attempt + 1 == REFERENCE_STAGE_READ_ATTEMPTS:
                raise RuntimeError(
                    f"Cannot read reference stage marker {path} after "
                    f"{REFERENCE_STAGE_READ_ATTEMPTS} permission failures: "
                    f"{error}") from error
            time.sleep(REFERENCE_STAGE_READ_RETRY_SECONDS)
    marker = json.loads(text)
    if (marker.get("status") != "running"
            or marker.get("stage") not in {"reference-load", "reference-state"}
            or not isinstance(marker.get("caseId"), str)
            or not marker["caseId"]
            or type(marker.get("run")) is not int
            or marker["run"] <= 0):
        raise ValueError(f"{path} does not contain a valid running reference stage.")
    return marker


def reference_stage_timeout(environment):
    """Return the render and process stage timeout in milliseconds."""
    try:
        timeout = int(environment.get(
            "SOLSTICE_REFERENCE_RENDER_TIMEOUT_MS", "120000"))
    except (TypeError, ValueError):
        return 120000
    return timeout if timeout > 0 else 120000


def stop_reference_process(process):
    if process.poll() is not None:
        return
    process.terminate()
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=5)


def run_bounded_reference_process(command, environment, run_dir):
    """Run one reference worker and bound message-thread load and state calls."""
    process = subprocess.Popen(command, env=environment)
    try:
        timeout = reference_stage_timeout(environment)
        active = None
        started = None
        last = None
        unreadable_since = None
        while True:
            try:
                return process.wait(timeout=0.05)
            except subprocess.TimeoutExpired:
                pass
            try:
                marker = reference_stage_marker(run_dir)
                unreadable_since = None
            except RuntimeError:
                # Another process can hold the marker for a short time. Keep
                # the last stage and its deadline while the marker is locked.
                now = time.monotonic()
                if unreadable_since is None:
                    unreadable_since = now
                if (now - unreadable_since) * 1000 >= timeout:
                    raise
                marker = last
            last = marker
            identity = None if marker is None else (
                marker["stage"], marker["caseId"], marker["run"])
            if identity != active:
                active = identity
                started = None if identity is None else time.monotonic()
            if started is None or marker is None:
                continue
            if (time.monotonic() - started) * 1000 < timeout:
                continue
            stop_reference_process(process)
            blocker = {
                "status": "blocked",
                "stage": marker["stage"],
                "caseId": marker["caseId"],
                "run": marker["run"],
                "timeoutMilliseconds": timeout,
                "message": "The reference load or state stage exceeded its "
                           "process-safe deadline.",
            }
            (run_dir / "reference-timeout.json").write_text(
                json.dumps(blocker, separators=(",", ":")) + "\n",
                encoding="utf-8")
            return REFERENCE_RENDER_TIMEOUT_EXIT_CODE
    finally:
        stop_reference_process(process)


def repair_source_blocks(run_dir, executable):
    campaign_path = run_dir / "campaign.json"
    index_path = run_dir / "index.json"
    campaign = json.loads(campaign_path.read_text(encoding="utf-8"))
    index = json.loads(index_path.read_text(encoding="utf-8"))
    blocked = [
        case for case in campaign.get("cases", [])
        if case.get("status") == "blocked"
    ]
    if not blocked:
        return 0
    cases = {case["id"]: case for case in campaign["cases"]}
    entries = {entry["caseId"]: entry for entry in index["cases"]}
    shard_root = run_dir / "source-repairs"
    unresolved = []
    for number, blocked_case in enumerate(blocked, 1):
        case_id = blocked_case["id"]
        repaired = None
        for attempt in range(1, 4):
            identifier = f"case-{number:03d}-attempt-{attempt}"
            environment = campaign_environment(
                os.environ, shard_root, identifier, case_id)
            environment["SOLSTICE_DIFFERENTIAL_EXACT_FILTER"] = "1"
            run_bounded_reference_process(
                [str(executable), CAMPAIGN_TEST],
                environment, shard_root / identifier)
            shard = shard_root / identifier
            try:
                shard_campaign = json.loads(
                    (shard / "campaign.json").read_text(encoding="utf-8"))
                shard_index = json.loads(
                    (shard / "index.json").read_text(encoding="utf-8"))
            except (OSError, json.JSONDecodeError):
                continue
            shard_cases = [
                case for case in shard_campaign.get("cases", [])
                if case.get("id") == case_id
            ]
            shard_entries = [
                entry for entry in shard_index.get("cases", [])
                if entry.get("caseId") == case_id
            ]
            if (len(shard_cases) != 1 or len(shard_entries) != 1
                    or shard_cases[0].get("status") == "blocked"):
                continue
            repaired = shard, shard_cases[0], shard_entries[0]
            break
        if repaired is None:
            unresolved.append(case_id)
            continue
        shard, case, entry = repaired
        for run in entry.get("runs") or []:
            for key in ("equator2A", "solsticeB"):
                relative = Path(run[key])
                destination = run_dir / relative
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(shard / relative, destination)
        cases[case_id] = case
        entries[case_id] = entry
        print(f"Repaired {case_id} in a fresh reference process.", flush=True)
    campaign["cases"] = [cases[case["id"]] for case in campaign["cases"]]
    campaign["statusCounts"] = {
        status: sum(case.get("status") == status for case in campaign["cases"])
        for status in (
            "silence-pass", "metric-pass", "audible-pass", "mismatch", "blocked")
    }
    index["cases"] = [entries[entry["caseId"]] for entry in index["cases"]]
    campaign_path.write_text(
        json.dumps(campaign, indent=2) + "\n", encoding="utf-8")
    index_path.write_text(
        json.dumps(index, indent=2) + "\n", encoding="utf-8")
    if unresolved:
        raise ValueError("Still blocked after fresh-process repair: " + ", ".join(unresolved))
    if not any(shard_root.glob("*/failed-prefixes")):
        shutil.rmtree(shard_root)
    return len(blocked)


SOURCE_RESUME_ATTEMPTS_WITHOUT_PROGRESS = 3


def source_checkpoint_count(run_dir):
    """Return the number of case and anchor checkpoints in a source run."""
    completed = run_dir / "completed"
    return sum(
        1 for folder in ("cases", "anchors")
        for _ in (completed / folder).glob("*.json"))


def resume_source_timeout(executable, environment, run_dir, attempt=1):
    """Run one bounded fresh worker that resumes the same source run."""
    original_timeout = run_dir / "reference-timeout.json"
    if original_timeout.is_file():
        original_timeout.replace(
            run_dir / ("reference-timeout-initial.json" if attempt == 1
                       else f"reference-timeout-{attempt}.json"))
    stage = run_dir / "reference-stage.json"
    try:
        stage.unlink()
    except FileNotFoundError:
        pass
    resumed = dict(environment)
    resumed["SOLSTICE_DIFFERENTIAL_RESUME_SOURCE"] = "1"
    return run_bounded_reference_process(
        [str(executable), CAMPAIGN_TEST], resumed, run_dir)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--filter", help="case ID or family part (default: all cases)")
    parser.add_argument("--isolated", action="store_true",
                        help="run the exact Flanger isolated transfer campaign")
    parser.add_argument(
        "--validate-phaser-isolated", type=Path,
        help="validate one completed isolated Phaser run and exit")
    parser.add_argument("--root", type=Path,
                        default=Path(os.environ.get("SOLSTICE_DIFFERENTIAL_EXPORT_ROOT")
                                     or DEFAULT_ROOT),
                        help=f"local output root (default: {DEFAULT_ROOT})")
    parser.add_argument("--workers", type=int, default=None,
                        help="number of report analysis and encoder processes")
    parser.add_argument(
        "--resume", metavar="RUN_ID",
        help="continue a stopped source-matrix run folder with the same "
             "build")
    parity_report.add_web_audio_arguments(parser)
    arguments = parser.parse_args(argv)
    if arguments.validate_phaser_isolated:
        try:
            result = validate_phaser_isolated(arguments.validate_phaser_isolated)
        except (OSError, ValueError, json.JSONDecodeError) as error:
            parser.error(str(error))
        print(json.dumps(result, indent=2))
        return 0
    source_matrix = bool(
        arguments.filter and arguments.filter.lower() == "source-matrix")
    if arguments.resume and not source_matrix:
        parser.error("--resume accepts only --filter source-matrix.")
    musical = bool(
        arguments.filter and arguments.filter.lower() == "musical")
    encoder = None if musical else parity_report.web_audio_encoder(arguments, parser)

    root = arguments.root.resolve()
    identifier = arguments.resume or run_id()
    run_dir = root / identifier
    if arguments.resume:
        if not run_dir.is_dir():
            parser.error(f"{run_dir} is not a run folder.")
    elif run_dir.exists():
        parser.error(f"{run_dir} already exists. Each run needs a new folder.")
    try:
        build_runner()
        executable = DEFAULT_EXE.resolve()
        if not executable.is_file():
            raise FileNotFoundError(f"The built differential runner is missing: {executable}")
    except (FileNotFoundError, RuntimeError, ValueError) as error:
        parser.error(str(error))
    print(f"Run folder: {run_dir}", flush=True)
    if arguments.isolated:
        if arguments.filter and arguments.filter.lower() != "flanger":
            parser.error("--isolated accepts only the Flanger family.")
        try:
            index = run_flanger_isolated_shards(executable, run_dir)
        except (OSError, RuntimeError, ValueError, json.JSONDecodeError) as error:
            print(f"The isolated proof is incomplete: {error}", file=sys.stderr)
            return 1
        print(
            f"Flanger isolated: {index['closePassCount']}/24 close, "
            f"{index['strictPassCount']}/24 strict, 3 repeats.")
        return 0
    if arguments.filter and arguments.filter.lower() == "flanger":
        try:
            campaign = run_flanger_end_to_end_shards(executable, run_dir)
        except (OSError, RuntimeError, ValueError, json.JSONDecodeError) as error:
            print(f"The Flanger end-to-end proof is incomplete: {error}", file=sys.stderr)
            return 1
        print(
            "Flanger end-to-end: "
            f"{campaign['caseCount']}/24 rows, "
            f"{campaign['audibleControlCount']}/8 audible controls.")
        return 0
    environment = campaign_environment(os.environ, root, identifier, arguments.filter)
    attempt = 0
    try:
        if arguments.resume:
            attempt = 1 + sum(
                1 for _ in run_dir.glob("reference-timeout-*.json"))
            print(f"Resuming {identifier} in fresh C++ worker {attempt}.",
                  flush=True)
            code = resume_source_timeout(
                executable, environment, run_dir, attempt)
        else:
            code = run_bounded_reference_process(
                [str(executable), CAMPAIGN_TEST], environment, run_dir)
    except (OSError, RuntimeError, ValueError,
                json.JSONDecodeError) as error:
        print(f"The reference process watchdog is incomplete: {error}",
              file=sys.stderr)
        return 1
    blocker = None
    if code == REFERENCE_RENDER_TIMEOUT_EXIT_CODE:
        try:
            blocker = reference_timeout_blocker(run_dir)
        except (OSError, ValueError, json.JSONDecodeError) as error:
            print(f"The reference timeout proof is incomplete: {error}", file=sys.stderr)
            return 1
        if blocker is None:
            print(
                "The reference worker exited for a timeout without a blocker marker.",
                file=sys.stderr)
            return 1
        print(
            f"Blocked at {blocker['stage']}: {blocker['caseId']} repeat "
            f"{blocker['run']} exceeded {blocker['timeoutMilliseconds']} ms: "
            f"{blocker['message']}",
            file=sys.stderr)
        if not source_matrix:
            return 1
        stalled = 0
        progress = source_checkpoint_count(run_dir)
        while code == REFERENCE_RENDER_TIMEOUT_EXIT_CODE:
            attempt += 1
            print(f"Resuming the same source run in fresh C++ worker {attempt}.",
                  flush=True)
            try:
                code = resume_source_timeout(
                    executable, environment, run_dir, attempt)
            except (OSError, RuntimeError, ValueError,
                    json.JSONDecodeError) as error:
                print(f"The source resume proof is incomplete: {error}",
                      file=sys.stderr)
                return 1
            if code != REFERENCE_RENDER_TIMEOUT_EXIT_CODE:
                break
            try:
                resumed_blocker = reference_timeout_blocker(run_dir)
            except (OSError, ValueError, json.JSONDecodeError) as error:
                print(f"The resumed reference timeout is incomplete: {error}",
                      file=sys.stderr)
                return 1
            if resumed_blocker is None:
                print(
                    "The resumed reference worker exited for a timeout "
                    "without a new blocker marker.",
                    file=sys.stderr)
                return 1
            print(
                f"Blocked at {resumed_blocker['stage']}: "
                f"{resumed_blocker['caseId']} repeat "
                f"{resumed_blocker['run']} exceeded "
                f"{resumed_blocker['timeoutMilliseconds']} ms: "
                f"{resumed_blocker['message']}",
                file=sys.stderr)
            completed = source_checkpoint_count(run_dir)
            stalled = 0 if completed > progress else stalled + 1
            progress = completed
            if stalled >= SOURCE_RESUME_ATTEMPTS_WITHOUT_PROGRESS:
                print(
                    f"{stalled} fresh workers in a row completed no new "
                    "source case.",
                    file=sys.stderr)
                return 1
        if code != 0 and not (run_dir / "index.json").is_file():
            return code
    blocker = None
    if not (run_dir / "index.json").is_file():
        print(f"The campaign stopped before it wrote {run_dir / 'index.json'}.", file=sys.stderr)
        return code or 1
    proof_error = None
    try:
        if arguments.filter and arguments.filter.lower() == "source-matrix":
            repaired = repair_source_blocks(run_dir, executable)
            if repaired:
                code = 0
        bind_campaign(run_dir, executable, filtered=bool(arguments.filter))
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"The campaign proof is incomplete: {error}", file=sys.stderr)
        proof_error = error
    report_encoder = (
        encoder if not musical and code == 0 and proof_error is None else None)
    parity_report.print_outputs(*parity_report.write_report(
        run_dir, arguments.workers, report_encoder))
    return code or (1 if proof_error else 0)


if __name__ == "__main__":
    sys.exit(main())
