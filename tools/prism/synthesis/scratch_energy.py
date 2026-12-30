"""Energy gate shared by scratch data generation and model loading."""
import math


DATASET_VERSION = "scratch-patch-v3"
HOLDOUT_VERSION = "waveform-holdout-v1"
HOLDOUT_PILOT = (600000, 600060)
HOLDOUT_ACCEPTANCE = (601000, 607000)
ENERGY_POLICY = {
    "version": 1,
    "peak_exclusive": 1e-6,
    "note_rms_min": 1e-4,
    "scope": "stereo RMS over note intervals",
    "max_draw_attempts": 8,
}


def validate_energy(row, policy=ENERGY_POLICY):
    ident = f"patch {row.get('patch', '?')} plan {row.get('plan', '?')}"
    for name in ("audio_peak", "audio_note_rms"):
        value = row.get(name)
        if type(value) not in (int, float) or not math.isfinite(value):
            raise ValueError(f"missing or invalid {name} for {ident}; use a new output folder")
    peak, rms = row["audio_peak"], row["audio_note_rms"]
    if peak <= policy["peak_exclusive"] or rms < policy["note_rms_min"] or rms > peak * (1 + 1e-6):
        raise ValueError(f"energy gate failed for {ident}: peak={peak}, note_rms={rms}; use a new output folder")


def validate_policy(value):
    if value != ENERGY_POLICY:
        raise ValueError("legacy or incompatible scratch energy policy; use a new output folder")
