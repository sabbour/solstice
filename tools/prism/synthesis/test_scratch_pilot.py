from types import SimpleNamespace
from pathlib import Path
import unittest
from unittest.mock import Mock, patch

import numpy as np

import scratch_pilot as pilot


class ScratchPilotTests(unittest.TestCase):
    def test_all_overloads_count_as_a_missing_result_without_replay(self):
        with patch.object(pilot, "render", return_value=np.full((4, 2), 1.1)) as render:
            result = pilot.compare(None, Path("test"), [1, 2, 3, 4], "fit", "replay", [None, None])
        self.assertEqual(result, {"winner": None, "rejected": 4})
        self.assertEqual(render.call_count, 4)

    def test_reopen_uses_the_best_safe_fit_before_new_notes(self):
        clips = [np.full((4, 2), value) for value in (1.2, .5, .2, .5, .7)]
        with patch.object(pilot, "render", side_effect=clips) as render, \
                patch.object(pilot.joint, "distances", side_effect=[[.1, .2], [.3, .1], [.4, .3]]):
            result = pilot.compare(None, Path("test"), [1, 2, 3], "fit", "replay", [None, None])
        self.assertEqual(result["winner"], 1)
        self.assertEqual(result["rejected"], 1)
        self.assertEqual(result["replay"], [.4, .3])
        self.assertEqual([call.args[1] for call in render.call_args_list], ["fit"] * 4 + ["replay"])
        for call in render.call_args_list[-2:]:
            self.assertEqual(call.kwargs["preset"], Path("test") / "1.equatorpreset")

    def test_arms_share_the_start_and_use_four_fitting_renders_each(self):
        values = {pilot.ASSET: "triangle", "Amp Envelope Attack": .2,
                  "Amp Envelope Decay": .5, "Amp Envelope Release": .6}
        arms = pilot.proposals(values, np.array([0., 4., 2., 2., 1., 3.]))
        self.assertEqual(arms["one"][0], arms["four"][0])
        self.assertEqual(len({str(ops) for ops in arms["one"]}), 4)
        self.assertEqual([ops[0][2] for ops in arms["four"]], ["triangle", "scratch-morph", "square", "pulse"])

    def test_confusion_counts_repeat_labels_and_excludes_training(self):
        session = Mock()
        session.run.return_value = [np.eye(6)[[3, 3, 2]]]
        feature = SimpleNamespace(get=lambda: np.zeros((200, 2, 128)))
        examples = [({"split": split, "values": {pilot.ASSET: "pulse"}}, feature, 100)
                    for split in ("train", "validation", "validation", "validation")]
        matrix = pilot.validate(examples, {"test": session})["test"]
        self.assertEqual(matrix[3], [0, 0, 1, 2, 0, 0])
        self.assertEqual(session.run.call_args.args[1]["features"].shape[0], 3)
