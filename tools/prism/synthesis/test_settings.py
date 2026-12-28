import os
from pathlib import Path
import unittest

import numpy as np

import factory_dataset as data
import lab
import settings
import train
import separate


class SettingsTests(unittest.TestCase):
    def test_active_controls_are_preset_specific(self):
        fields = {"Source 1 Enabled": "1", "Source 1 Type": "0", "Source 1 Wavetable Unison": ".75",
                  "Filter 1 Enabled": "1", "Filter 2 Enabled": "0", "Effect 1 Type": "4",
                  "Effect 1 Enabled": "1", "Effect 1 Chorus Dry / Wet": ".2",
                  "Effect 2 Type": "0", "Effect 2 Enabled": "0",
                  "Effect 3 Type": "0", "Effect 3 Enabled": "0"}
        text = '<CONNECTION source="LFO 2:0" dest="Source 1:2" weight=".5">'
        active = settings.active(fields, text)
        self.assertTrue(active["Source 1 Wavetable Detune"])
        self.assertTrue(active["Filter 1 Type"])
        self.assertFalse(active["Filter 2 Type"])
        self.assertTrue(active["LFO 2 Depth"])
        self.assertFalse(active["LFO 3 Depth"])
        self.assertTrue(active["Effect 1 Chorus"])
        self.assertTrue(active["Effect 2 Delay"])
        self.assertTrue(active["Effect 3 Reverb"])
        self.assertFalse(active["Effect 2 Chorus"])

    def test_native_route_replacement_and_effect_insertion(self):
        text = '<CONNECTION source="LFO 1:0" dest="Filter 1:0" weight=".4">'
        self.assertEqual(settings.native("LFO 1 Depth", .8, {}, text),
                         [["route", "LFO 1:0", "Filter 1:0", "0.800000000000"]])
        self.assertEqual(settings.native("Effect 2 Chorus", .5, {}, "")[:2],
                         [["effect", 2, "Chorus"], ["param", "Effect 2 Enabled", "1"]])
        self.assertEqual(settings.native("Source 1 Wavetable Unison", 5, {}, ""),
                         [["param", "Source 1 Wavetable Unison", "1.0"]])
        self.assertEqual(settings.native("LFO 1 Rate", 1e-8, {}, ""),
                         [["param", "LFO 1 Frequency", "0.000000010000"]])

    def test_held_presets_and_phrases_are_disjoint(self):
        held = [i for i in range(100) if data.split(i, 0, 68) == "preset"]
        self.assertTrue(5 <= len(held) <= 15)
        self.assertTrue(all(data.split(i, 0, 68) == data.split(i, 71, 68) == "preset" for i in held))
        self.assertEqual(data.split(next(i for i in range(100) if i not in held), 60, 68), "phrase")
        self.assertEqual(data.split(next(i for i in range(100) if i not in held), 59, 68), "train")

    def test_mpe_and_standard_copies_share_the_preset_split(self):
        paths = [Path("Presets/A/MPE/Sound.equatorpreset"),
                 Path("Presets/A/Standard/Sound.equatorpreset")]
        classes = data.class_ids(paths)
        self.assertEqual(data.split(0, 0, 68, classes[0]),
                         data.split(1, 0, 68, classes[1]))

    def test_feature_parameters_change_bands_and_grid_resolution(self):
        old = data.BANDS, data.HOP, data.WINDOW
        try:
            data.configure(32, 2400, 600)
            audio = np.zeros((data.FRAMES, 2), dtype=np.float32)
            self.assertEqual(data.pooled(audio).shape, (80, 2, 32))
            self.assertEqual(data.note_grid([[60, .1, .2]]).shape, (80, 16))
        finally:
            data.configure(*old)

    def test_raw_audio_keeps_float32_peaks(self):
        path = Path("test-settings-raw.wav")
        try:
            audio = np.asarray([[1.25, -1.5], [.125, -.25]], dtype=np.float32)
            data.write_raw(path, audio)
            np.testing.assert_array_equal(separate.read(path), audio)
        finally:
            path.unlink(missing_ok=True)

    def test_song_density_and_polyphony(self):
        for seed in range(100):
            notes, velocity = data.phrase(seed, 3, 4, 0, 1)
            self.assertGreaterEqual(len(notes), 21)
            self.assertLessEqual(len(notes), 56)
            self.assertTrue(40 <= velocity <= 127)
            self.assertTrue(any(n[1] < 0 for n in notes))
            for time in np.arange(0, 3.5, .05):
                self.assertLessEqual(sum(n[1] <= time < n[2] for n in notes), 9)

    def test_bed_ratio_and_synthetic_drums(self):
        rng = np.random.default_rng(68)
        clean = np.column_stack((np.ones(48000), np.ones(48000))) * .1
        other = np.column_stack((np.ones(48000), np.ones(48000))) * .2
        mixed, db = separate.mix(clean, other, rng, -15)
        self.assertEqual(db, -15)
        self.assertTrue(np.isfinite(mixed).all())
        self.assertGreater(np.max(np.abs(mixed-clean)), .1)

    def test_app_separator_contract(self):
        class Model:
            def run(self, names, inputs):
                self.input = inputs["mix"]
                return [np.zeros((1, 6, 2, separate.MODEL_SAMPLES), dtype=np.float32)]
        model = Model()
        audio = np.zeros((4800, 2), dtype=np.float32)
        stems = separate.infer(model, audio)
        self.assertEqual(model.input.shape, (1, 2, 343980))
        self.assertEqual(stems.shape, (6, 4800, 2))

    def test_categorical_targets_and_active_masks(self):
        row = {"preset": 0, "controls": [True] * len(data.FIELDS),
               "choices": {"Filter 1 Type": 4, "Source 1 Wavetable Unison": 5},
               "categorical": {"Filter 1 Type": True, "Source 1 Wavetable Unison": True}}
        targets = train.targets((row, None, None), {"keep": 0})
        self.assertEqual(targets[5].tolist(), [4, 0, 4, 0])
        self.assertEqual(targets[6].tolist(), [True, False, True, False])

    @unittest.skipUnless(os.environ.get("PRISM_NATIVE_CHECK"), "native probe opt-in")
    def test_each_family_changes_native_audio(self):
        renderer = lab.Renderer(workers=1)
        try:
            base = lab.ops_from(dict(lab.default_theta(), wave="sawtooth", filter="LP24", cutoff=.65))
            base += [["param", "Source 1 Wavetable Unison", "0.75"],
                     ["param", "Source 1 Wavetable Detune", "0.2"]]
            fields = data.params(Path(__file__).parents[3] / "test-data/equator2-2.0.11/init-mpe.equatorpreset")
            fields.update({"Filter 1 Enabled": "1", "Source 1 Wavetable Unison": ".75"})
            checks = {
                "Source 1 Wavetable Detune": (0, .8), "Source 1 Wavetable Unison": (1, 5),
                "Source 1 Coarse": (0, .25), "Source 1 Level": (.1, .8),
                "Filter 1 Type": (0, 4), "Filter 1 Envelope Amount": (0, .7),
                "Filter 1 Envelope Decay": (.05, .5), "LFO 1 Rate": (.02, .2),
                "LFO 1 Depth": (0, .7), "Effect 1 Chorus": (0, .8),
                "Effect 2 Delay": (0, .8), "Effect 3 Reverb": (0, .8),
            }
            notes = [[60, .1, 1.4], [64, 1.6, 2.8]]
            for field, (low, high) in checks.items():
                with self.subTest(field=field):
                    setup = list(base)
                    if field.startswith("Filter") and "Envelope" in field:
                        setup += [["route", "Envelope 2:0", "Filter 1:0", "0.3"]]
                    if field.startswith("LFO"):
                        setup += [["route", "LFO 1:0", "Source 1:2", "0.3"]]
                    if field.startswith("Effect"):
                        n = int(field.split()[1])
                        kind = field.split()[2]
                        setup += [["effect", n, settings.EFFECTS[kind][1]],
                                  ["param", "Effect %d Enabled" % n, "1"]]
                    audios = [renderer.render(setup + settings.native(field, target, fields, ""), notes, data.FRAMES)
                              for target in (low, high)]
                    self.assertGreater(np.max(np.abs(audios[0]-audios[1])), 1e-5, field)
        finally:
            renderer.close()


if __name__ == "__main__":
    unittest.main()
