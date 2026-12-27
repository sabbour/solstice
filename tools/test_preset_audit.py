import unittest
from pathlib import Path

import preset_audit


class PresetAuditTests(unittest.TestCase):
    def rendered(self, path="Current"):
        return {"path": path, "format": "2.0.11", "library": "Factory", "compiled": True,
                "uneditedSaveExact": True, "renderFrames": 96000, "renderFinite": True,
                "renderRms": 0.0000295, "peakLeft": 0.2, "peakRight": 0.1}

    def test_random_sources_group_across_slots_and_formats(self):
        def row(name, route, source, dest, version):
            return {"name": name, "path": name, "format": version, "library": "Factory",
                    "first": {"error": "route", "field": "source", "route": route,
                              "source": source, "destination": dest}}

        data = preset_audit.report([
            row("Trombone Ensemble Brass", 32, "Note On Randomise 1:0", "Source 3:2", "2.0.9"),
            row("Triple Suns", 6, "Note On Randomise 4:0", "Source 1:2", "2.0.9"),
            row("Trombone Ensemble Brass MPE", 32, "Note On Randomise 1:0", "Source 3:2", "2.0.8"),
            row("Another", 6, "Keytracking 1:0", "Source 1:2", "2.0.8"),
        ])
        self.assertEqual([group["count"] for group in data["causes"]], [3, 1])
        self.assertEqual({row["first"]["route"] for row in data["causes"][0]["examples"]}, {6, 32})

    def test_anchor_does_not_replace_first_failure(self):
        data = preset_audit.report([
            {"library": "Factory", "format": "2.0.9", "path": "Trigger Happy",
             "first": {"error": "curve", "route": 2, "curve": "unsupported-coefficient",
                       "source": "Macro:0", "destination": "Source 1:1"},
             "anchor": {"source": "Macro:4", "destination": "Effect 7:3", "route": 38, "effectType": "5.0"}},
            {"library": "Soundpacks", "format": "1.9.0", "path": "Old", "error": "upgrade:unsupported-version"},
            self.rendered(),
        ])
        self.assertEqual(data["counts"], {"total": 3, "pass": 1, "fail": 1, "unsupported": 1})
        self.assertEqual(data["causes"][0]["cause"], "route curve: unsupported-coefficient")
        self.assertIn("`Effect 7:3` / Simple Delay: no route diagnostic", preset_audit.markdown(data))

    def test_report_uses_the_native_error_after_a_repaired_record(self):
        row = {"library": "Factory", "format": "2.0.9", "path": "old",
               "error": "upgrade:invalid-number", "offset": 321, "field": "Later field"}
        text = preset_audit.markdown(preset_audit.report([row]))
        self.assertIn("upgrade:invalid-number", text)
        self.assertIn("at byte 321 Later field", text)

    def test_counts_paths_and_rejects_partial_or_duplicate_runs(self):
        rows = [dict(self.rendered(path), name="Bass") for path in ("MPE", "Standard")]
        self.assertEqual(preset_audit.report(rows, 2)["counts"]["pass"], 2)
        for records in ([], rows[:1], [rows[0], dict(rows[0], path="mpe")]):
            with self.assertRaises(ValueError):
                preset_audit.report(records, 2)

    def test_comparison_detects_lost_passes_and_replaced_files(self):
        baseline = {"presets": [{"path": "MPE", "status": "pass"}, {"path": "Standard", "status": "fail"}]}
        rows = [self.rendered("Standard"), dict(self.rendered("MPE"), renderRms=0)]
        data = preset_audit.report(rows, baseline=baseline)
        self.assertEqual(data["transitions"], {"fail -> pass": 1, "pass -> fail": 1})
        self.assertIn("| pass -> fail | 1 |", preset_audit.markdown(data))
        with self.assertRaisesRegex(ValueError, "installed paths differ"):
            preset_audit.report([self.rendered("MPE")], baseline=baseline)
        with self.assertRaises(ValueError):
            preset_audit.report([self.rendered("MPE"), self.rendered("Other")], baseline=baseline)
        baseline["presets"][0]["sha256"] = "original"
        with self.assertRaisesRegex(ValueError, "Preset bytes differ"):
            preset_audit.report([dict(self.rendered("MPE"), sha256="changed"), self.rendered("Standard")],
                                baseline=baseline)

    def test_filtered_comparison_uses_only_selected_baseline_paths(self):
        baseline = {"presets": [
            {**self.rendered("MPE"), "sha256": "same", "status": "pass"},
            {**self.rendered("Standard"), "sha256": "other", "status": "fail"},
        ]}
        data = preset_audit.report([dict(self.rendered("MPE"), sha256="same")],
                                   baseline=baseline, filtered=True)
        self.assertTrue(data["filtered"])
        self.assertEqual(data["transitions"], {"pass -> pass": 1})
        self.assertIn("filtered audit did not select `Sychronized`",
                      preset_audit.markdown(data))
        with self.assertRaisesRegex(ValueError, "Preset bytes differ"):
            preset_audit.report([dict(self.rendered("MPE"), sha256="changed")],
                                baseline=baseline, filtered=True)
        with self.assertRaisesRegex(ValueError, "installed paths differ"):
            preset_audit.report([self.rendered("Other")], baseline=baseline, filtered=True)

    def test_filtered_reports_use_a_separate_output_folder(self):
        build = Path("build") / "x64-release"
        self.assertEqual(preset_audit.audit_folder(build, False),
                         build / "preset-audit")
        self.assertEqual(preset_audit.audit_folder(build, True),
                         build / "preset-audit-filtered")
        self.assertNotEqual(preset_audit.audit_folder(build, False),
                            preset_audit.audit_folder(build, True))

    def test_positive_audio_needs_a_full_finite_render_and_exact_bytes(self):
        for change, error in [
            ({"uneditedSaveExact": False}, "save:byte-change"),
            ({"compiled": False}, "compile:missing"),
            ({"renderFrames": 95999}, "render:incomplete"),
            ({"renderFinite": False}, "render:non-finite"),
            ({"peakRight": float("inf")}, "render:non-finite"),
            ({"renderRms": float("nan")}, "render:non-finite"),
            ({"renderRms": 0}, "render:inaudible"),
            ({"peakLeft": 0, "peakRight": 0}, "render:inaudible"),
        ]:
            with self.subTest(change=change):
                result = preset_audit.report([{**self.rendered(), **change}])
                self.assertEqual(result["causes"][0]["cause"], error)
        for key in ("renderFrames", "renderRms", "peakLeft", "peakRight", "renderFinite",
                    "compiled", "uneditedSaveExact"):
            row = self.rendered()
            del row[key]
            self.assertEqual(preset_audit.report([row])["counts"]["fail"], 1)

    def test_first_asset_error_precedes_missing_render_proof(self):
        row = {"library": "Factory", "format": "2.0.9", "path": "old", "name": "Big Trance Stack",
               "first": {"error": "missing-asset", "assetId": "Wave", "value": "0.0"}}
        data = preset_audit.report([row])
        self.assertEqual(data["causes"][0]["cause"], "missing asset: named wavetable")
        self.assertNotIn("error", data["presets"][0])
        row["first"]["assetId"] = "282a18ee-8311-456d-b190-0e127761715d"
        self.assertEqual(preset_audit.report([row])["causes"][0]["cause"], "missing asset: sampler instrument")

    def test_flanger_acceptance_reports_the_installed_path_and_render(self):
        data = preset_audit.report([{
            **self.rendered(),
            "name": "Sychronized",
            "path": r"C:\Public\ROLI\Factory Library\Sychronized.equatorpreset",
            "renderRms": 0.125,
        }])
        self.assertEqual(data["counts"]["pass"], 1)
        text = preset_audit.markdown(data)
        self.assertIn("Sychronized.equatorpreset", text)
        self.assertIn("finite=true", text)
        self.assertIn("uneditedSaveExact=true", text)

    def test_big_trance_stack_requires_render_and_byte_proof(self):
        row = dict(self.rendered(), name="Big Trance Stack")
        data = preset_audit.report([dict(row)])
        self.assertEqual(data["counts"]["fail"], 1)
        self.assertEqual(data["presets"][0]["error"], "save:reopen")
        row["saveBytesIdentical"] = True
        self.assertEqual(preset_audit.report([dict(row, peakLeft=0)])["counts"]["fail"], 1)
        self.assertEqual(preset_audit.report([row])["counts"]["pass"], 1)


if __name__ == "__main__":
    unittest.main()
