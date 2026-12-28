#!/usr/bin/env python3
"""Unit tests for the modulation close gate."""

import unittest

import modulation_close


def metric(equator2, solstice, repeat_noise=0.0):
    return {
        "equator2": equator2,
        "solstice": solstice,
        "equator2RepeatNoise": repeat_noise,
        "solsticeRepeatNoise": 0.0,
    }


def pair(case_id, equator2, solstice, repeat_noise=0.0):
    control = {
        "id": case_id.replace("-active", "-control"),
        "status": "metric-pass",
        "controlCaseId": "",
        "runs": {"exactSolsticeRepeats": True},
        "metrics": {},
    }
    active = {
        "id": case_id,
        "status": "mismatch",
        "controlCaseId": control["id"],
        "runs": {"exactSolsticeRepeats": True},
        "metrics": {},
    }
    for name in modulation_close.LEVEL_METRICS:
        control["metrics"][name] = metric(0.0, 0.0)
        active["metrics"][name] = metric(equator2, solstice, repeat_noise)
    control["metrics"]["onsetFrame"] = metric(0.0, 0.0)
    active["metrics"]["onsetFrame"] = metric(0.0, 0.0)
    return active, control


class ModulationCloseTests(unittest.TestCase):
    def test_selects_all_twelve_envelope_pairs(self):
        cases = {"modulation-629-amp-default": {}}
        for envelope in ("amp", "env2"):
            for mode in (
                "ads-r", "adr", "adadr", "ads-pr",
                "pluck-level-0", "pluck-width-0.5",
            ):
                cases[f"modulation-629-{envelope}-{mode}"] = {
                    "controlCaseId": "modulation-629-amp-default"}

        self.assertEqual(
            modulation_close.select_active_ids(cases),
            sorted(case_id for case_id in cases if case_id
                   != "modulation-629-amp-default"))

    def test_close_response_uses_active_and_control_differences(self):
        result, failures = modulation_close.check_pair(
            *pair("modulation-274-macro-source-level-active", 6.0, 5.0))
        self.assertTrue(result["closePass"])
        self.assertEqual(failures, [])
        self.assertEqual(result["responseErrorsDb"]["outputRmsDb"], 1.0)

    def test_repeat_noise_extends_the_measured_close_limit(self):
        result, failures = modulation_close.check_pair(
            *pair(
                "modulation-274-macro-source-level-active",
                6.0, 1.0, repeat_noise=3.0))
        self.assertTrue(result["closePass"])
        self.assertEqual(failures, [])
        self.assertEqual(result["responseLimitsDb"]["outputRmsDb"], 7.0)

    def test_pitch_routes_do_not_use_rms_sign_as_direction(self):
        result, failures = modulation_close.check_pair(
            *pair("modulation-274-macro-lfo-frequency-active", 1.0, -1.0))
        self.assertTrue(result["closePass"])
        self.assertEqual(failures, [])

    def test_amplitude_routes_reject_opposite_direction(self):
        result, failures = modulation_close.check_pair(
            *pair("modulation-274-macro-source-level-active", 1.0, -1.0))
        self.assertFalse(result["closePass"])
        self.assertIn(
            "modulation-274-macro-source-level-active changes in the wrong direction.",
            failures)

    def test_nonfinite_onset_response_fails(self):
        active, control = pair(
            "modulation-274-macro-source-level-active", 1.0, 1.0)
        active["metrics"]["onsetFrame"]["equator2"] = float("nan")
        result, failures = modulation_close.check_pair(active, control)
        self.assertFalse(result["closePass"])
        self.assertIn(
            "modulation-274-macro-source-level-active has no finite "
            "onsetFrame response.",
            failures)


if __name__ == "__main__":
    unittest.main()
