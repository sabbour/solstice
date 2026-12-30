#!/usr/bin/env python3
"""Portable tests for the four-choice VST3 routing state probe."""

import json
import re
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import effect_routing_state as probe  # noqa: E402


def tree(choice, uuid="abc", field="0.0"):
    values = {probe.FIELD: choice, **{key: field for key in probe.UNRELATED}}
    children = [("PARAM", {"id": key, "value": value}, []) for key, value in values.items()]
    children.append(("MODMATRIX", {}, [("CONNECTION", {"source": "a", "dest": "b"}, [])]))
    return {"uuid": uuid}, children


class EffectRoutingStateTests(unittest.TestCase):
    def test_copies_change_only_uuid_and_routing(self):
        source = probe.INIT.read_bytes()
        original = source.decode("utf-8")
        uuids = set()
        for choice in range(4):
            with self.subTest(choice=choice):
                variant = probe.case_preset(source, choice)
                uuids.add(probe.uuid_of(variant))
                changed = variant.decode("utf-8")
                changed = re.sub(r'uuid="[0-9a-f]+"', 'uuid="FIXTURE"', changed)
                changed = changed.replace(f'"{probe.FIELD}" value="{choice}.0"',
                                          f'"{probe.FIELD}" value="0.0"')
                self.assertEqual(changed, re.sub(r'uuid="[0-9a-f]+"', 'uuid="FIXTURE"', original))
        self.assertEqual(len(uuids), 4)
        self.assertNotIn(probe.uuid_of(source), uuids)

    def test_rejects_unknown_choices(self):
        for choice in (-1, 4):
            with self.assertRaises(ValueError):
                probe.case_preset(probe.INIT.read_bytes(), choice)

    def test_restore_uses_a_fresh_process_and_baseline(self):
        initial, restored = probe.commands(Path("probe"), Path("baseline"), Path("preset"),
                                           Path("initial"), Path("restored"))
        self.assertEqual(initial, ["probe", "--load-preset", "preset", "--dump-state", "initial"])
        self.assertEqual(restored, ["probe", "--load-preset", "baseline", "--set-state-file", "initial",
                                    "--dump-state", "restored"])

    def test_accepts_four_choices_and_unrelated_fixture_settings(self):
        fixture = dict(probe.fixture_params(probe.INIT.read_bytes()))
        for choice in range(4):
            with self.subTest(choice=choice):
                state = tree(choice)
                for _, properties, _ in state[1]:
                    if properties.get("id") in fixture:
                        properties["value"] = fixture[properties["id"]]
                state[1][0][1]["value"] = f"{choice}.0"
                self.assertEqual(probe.state_errors(state, choice, "abc", fixture), [])

    def test_rejects_wrong_uuid_choice_or_unrelated_value(self):
        fixture = dict(probe.fixture_params(probe.INIT.read_bytes()))
        self.assertIn("UUID", probe.state_errors(tree("0.0", "other"), 0, "abc", fixture)[0])
        self.assertIn(probe.FIELD, probe.state_errors(tree("1.0"), 0, "abc", fixture)[0])
        state = tree("0.0")
        state[1][1][1]["value"] = "0.75"
        self.assertIn("Effect Routing Feedback", probe.state_errors(state, 0, "abc", fixture)[0])

    def test_restore_rejects_any_unrelated_data_change(self):
        initial = tree("2.0")
        restored = tree("2.0")
        self.assertEqual(probe.roundtrip_errors(initial, restored), [])
        restored[1][-1][2][0][1]["dest"] = "changed"
        self.assertEqual(probe.roundtrip_errors(initial, restored),
                         ["The restored state changed unrelated preset data."])
        self.assertEqual(probe.roundtrip_errors(initial, tree("2.0", "other")),
                         ["The restored root attributes changed."])

    def test_rejects_duplicate_parameters(self):
        children = tree("0.0")[1]
        children.append(children[0])
        with self.assertRaisesRegex(ValueError, "Duplicate PARAM"):
            probe.params(children)

    def test_waits_for_the_probe_to_exit_without_killing_on_file_size(self):
        output, log = MagicMock(), MagicMock()
        output.stat.return_value.st_size = 10
        with patch.object(probe.subprocess, "run") as run, patch.object(probe.subprocess, "Popen") as popen:
            probe.invoke(["probe"], output, log)
        run.assert_called_once_with(["probe"], stdout=log.open.return_value.__enter__.return_value,
                                    stderr=probe.subprocess.STDOUT, cwd=probe.ROOT, timeout=600, check=True)
        popen.assert_not_called()

    def test_exited_probe_must_write_state(self):
        output, log = MagicMock(), MagicMock()
        output.exists.return_value = False
        with patch.object(probe.subprocess, "run"):
            with self.assertRaisesRegex(RuntimeError, "no state"):
                probe.invoke(["probe"], output, log)

    def test_failed_restore_keeps_load_and_runs_next_choice(self):
        failed = probe.subprocess.CalledProcessError(1, ["probe", "--set-state-file"])
        with tempfile.TemporaryDirectory(dir=".") as folder:
            work = Path(folder)
            with patch.object(sys, "argv", ["probe", "--work", folder, "--choices", "2", "3"]), \
                    patch.object(probe, "check_work", return_value=work), \
                    patch.object(probe, "invoke", side_effect=[None, failed, None, None]), \
                    patch.object(probe, "preset_tree", side_effect=[tree(2), tree(3), tree(3)]), \
                    patch.object(probe, "state_errors", return_value=[]):
                self.assertEqual(probe.main(), 1)
            summary = json.loads((work / "summary.json").read_text(encoding="utf-8"))
            self.assertEqual(summary["2"]["initialReadback"], 2)
            self.assertNotIn("restoredReadback", summary["2"])
            self.assertIn("2-1.log", summary["2"]["errors"][0])
            self.assertEqual(summary["3"]["restoredReadback"], 3)
            self.assertEqual(summary["3"]["errors"], [])

    def test_rejects_empty_restored_preset_after_a_successful_exit(self):
        fixture = dict(probe.fixture_params(probe.INIT.read_bytes()))
        initial = tree("2.0")
        restored = ({}, [("MPEConfiguration", {}, []), ("GUIState", {}, [])])
        self.assertEqual(probe.state_errors(restored, 2, "abc", fixture),
                         ["The state UUID is None, expected abc."])
        self.assertEqual(probe.roundtrip_errors(initial, restored),
                         ["The restored root attributes changed.",
                          "The restored state changed unrelated preset data."])


if __name__ == "__main__":
    unittest.main()
