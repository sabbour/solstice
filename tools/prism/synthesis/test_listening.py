import unittest
from pathlib import Path
import json

import numpy as np

import listening
import factory_dataset as data
import compare_listening


class ListeningTests(unittest.TestCase):
    def audio(self, pitch):
        t = np.arange(48000) / 48000
        x = np.sin(2 * np.pi * pitch * t) * .2
        return np.column_stack((x, x))

    def test_octave_penalty_rejects_an_octave_but_not_the_same_pitch(self):
        notes = [[69, .1, .8]]
        ref = self.audio(440)
        self.assertEqual(listening.octave_penalty(ref, ref.copy(), notes), 0)
        self.assertGreater(listening.octave_penalty(ref, self.audio(220), notes), .3)
        self.assertGreater(listening.octave_penalty(ref, self.audio(880), notes), .3)

    def test_envelope_distinguishes_slow_attack_from_gain(self):
        ref = self.audio(440)
        notes = [[69, .1, .8]]
        slow = ref.copy()
        slow[:12000] *= np.linspace(0, 1, 12000)[:, None]
        self.assertAlmostEqual(listening.envelope_distance(ref, ref * 2, notes), 0, places=8)
        self.assertGreater(listening.envelope_distance(ref, slow, notes), .1)

    def test_level_matching_uses_overall_rms(self):
        ref = self.audio(440)
        cand = self.audio(440) * .25
        cand[:24000] = 0
        matched = listening.match_level(ref, cand)
        self.assertAlmostEqual(np.sqrt((ref ** 2).mean()), np.sqrt((matched ** 2).mean()))

    def test_wav_peak_limit_keeps_the_matched_rms(self):
        ref = self.audio(440)
        ref[100] = 1.2
        path = Path("listening-test.wav")
        try:
            listening.write_audio(path, ref)
            written = listening.read_audio(path)
        finally:
            path.unlink(missing_ok=True)
        self.assertLessEqual(np.max(np.abs(written)), .981)
        self.assertAlmostEqual(np.sqrt((ref ** 2).mean()), np.sqrt((written ** 2).mean()), delta=.0001)

    def test_saved_copy_preserves_source_version_and_gets_its_own_uuid(self):
        source = Path("listening-source.equatorpreset")
        saved = Path("listening-saved.equatorpreset")
        try:
            source.write_bytes(b'<EQUATOR_PRESET version="2.0.9" uuid="old">')
            saved.write_bytes(b'<EQUATOR_PRESET version="2.0.11" uuid="old"><PARAM id="A" value="1"/>')
            listening.publish_preset(saved, source, "target", "match")
            self.assertIn(b'version="2.0.9"', saved.read_bytes())
            self.assertNotIn(b'uuid="old"', saved.read_bytes())
            self.assertIn(b'<PARAM id="A" value="1"/>', saved.read_bytes())
        finally:
            source.unlink(missing_ok=True)
            saved.unlink(missing_ok=True)

    def test_asset_masks_and_predicted_changes(self):
        fields = {"Source 1 Enabled": "1", "Source 1 Type": "1", "Filter 1 Enabled": "0",
                  "Filter 1 Cutoff": ".8", "Amp Envelope Attack": ".1"}
        self.assertEqual(listening.masks(fields), ([False, False, True, False, False, False], [1]))
        ops = listening.ops_for(fields, {"asset": [1, "sampler", "id", "name"],
                                         "edits": {"Filter 1 Cutoff": .3, "Amp Envelope Attack": -.2}})
        self.assertEqual(ops, [["sampler", 1, "id", "name"], ["param", "Filter 1 Cutoff", "1.0000000"],
                               ["param", "Amp Envelope Attack", "0.0000000"]])

    def test_lfo_edit_preserves_the_preset_route(self):
        text = '<CONNECTION source="LFO 1:0" dest="Filter 2:0" weight=".3">'
        ops = listening.ops_for({}, {"edits": {"LFO 1 Depth": .2}}, text=text)
        self.assertEqual(ops, [["route", "LFO 1:0", "Filter 2:0", "0.500000000000"]])

    def test_prediction_masks_unavailable_slots_and_keeps_compatible_asset(self):
        class Session:
            keep = 10

            def run(self, names, inputs):
                if names:
                    return [np.array([[1.0, 9.0, 8.0, 7.0, 6.0]])]
                slots = np.array([[0., 0, 0, 0, 0, 0, 10]])
                assets = np.array([[float(self.keep), 9, 8, 7]])
                return None, slots, assets, np.zeros((1, len(data.FIELDS)))
        labels = {"assets": {"keep": 0, "wavetable:id": 1, "sampler:id": 2, "sampler:other": 3},
                  "controls": data.FIELDS}
        session = Session()
        top, inputs = listening.predict(session, np.zeros((40, 2, 64)), data.note_grid([]), {0: "", 2: "", 4: ""})
        self.assertEqual([row[0] for row in top], [2, 4, 0])
        fields = {"Source 1 Enabled": "1", "Source 1 Type": "1"}
        prediction = listening.prediction(session, inputs, 2, fields,
                                           {"wavetable": {}, "sampler": {"id": "Sample"}}, labels)
        self.assertEqual(prediction["slot"], 0)
        self.assertIsNone(prediction["asset"])
        fields["Source 6 Enabled"] = "1"
        fields["Source 6 Type"] = "1"
        prediction = listening.prediction(session, inputs, 2, fields,
                                           {"wavetable": {}, "sampler": {"id": "Sample"}}, labels)
        self.assertEqual(prediction["slot"], 6)
        self.assertIsNone(prediction["asset"])
        session.keep = 0
        prediction = listening.prediction(session, inputs, 2, fields,
                                           {"wavetable": {}, "sampler": {"id": "Sample"}}, labels)
        self.assertEqual(prediction["asset"], [6, "sampler", "id", "Sample"])

    def test_prediction_masks_inactive_categorical_controls(self):
        class Session:
            def run(self, names, inputs):
                return None, np.zeros((1, 7)), np.zeros((1, 1)), np.zeros((1, 0)), np.zeros((1, 4, 15))
        fields = {"Filter 1 Enabled": "1", "Filter 2 Enabled": "0",
                  "Source 1 Enabled": "1", "Source 1 Type": "0"}
        labels = {"assets": {"keep": 0}, "controls": [], "categorical": dict(listening.settings.CATEGORICAL)}
        result = listening.prediction(Session(), (None, None), 0, fields, {}, labels)
        self.assertEqual(result["choices"], {"Filter 1 Type": 0, "Source 1 Wavetable Unison": 1})

    def test_prediction_uses_preset_routes_for_lfo_control_mask(self):
        class Session:
            def run(self, names, inputs):
                return None, np.zeros((1, 7)), np.zeros((1, 1)), np.array([[.4]])
        fields = {"Source 1 Enabled": "1"}
        labels = {"assets": {"keep": 0}, "controls": ["LFO 2 Depth"]}
        text = '<CONNECTION source="LFO 2:0" dest="Filter 2:0" weight=".3">'
        result = listening.prediction(Session(), (None, None), 0, fields, {}, labels, text)
        self.assertEqual(result["edits"], {"LFO 2 Depth": .4})

    def test_heldout_fine_pads_tail_and_repeats_the_grid(self):
        labels = dict(feature_mode="fine", feature_hop=960, feature_bands=128)
        archive = {"fine": np.ones((1, 175, 2, 128), dtype=np.float16),
                   "grids": np.full((1, 40, 16), 7, dtype=np.uint8)}
        feature = compare_listening.features(labels, archive, 0)
        self.assertEqual(feature.shape, (200, 2, 128))
        self.assertTrue((feature[:175] == 1).all())
        self.assertTrue((feature[175:] == np.float32(np.log(1e-5))).all())
        self.assertTrue((compare_listening.grid(labels, archive, 0) == 7).all())

    def test_report_accepts_a_new_effect_parameter(self):
        folder = Path("listening-report-test")
        folder.mkdir(exist_ok=True)
        preset = folder / "preset.equatorpreset"
        try:
            preset.write_text('<PARAM id="Filter 1 Cutoff" value=".5"/>')
            prediction = dict(edits={}, asset=None)
            trial = dict(name="a", mode="predicted", path=str(preset), prediction=prediction)
            evidence = dict(trials=[trial], chosen="a", chosen_mode="predicted",
                            final_ops=[["param", "Effect 6 Chorus Dry / Wet", ".4"]])
            (folder / "evidence.json").write_text(json.dumps(evidence))
            (folder / "results.md").write_text("report")
            listening.enrich_report(folder)
            self.assertIn("Readable final settings:", (folder / "results.md").read_text())
        finally:
            for path in folder.iterdir():
                path.unlink()
            folder.rmdir()


if __name__ == "__main__":
    unittest.main()
