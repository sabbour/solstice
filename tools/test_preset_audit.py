import unittest
from unittest.mock import patch

import preset_audit


class PresetAuditTests(unittest.TestCase):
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
            {"library": "Factory", "format": "2.0.11", "path": "Current"},
        ])
        self.assertEqual(data["counts"], {"total": 3, "pass": 1, "fail": 1, "unsupported": 1})
        self.assertEqual(data["causes"][0]["cause"], "route curve: unsupported-coefficient")
        self.assertIn("`Effect 7:3` / Simple Delay: no route diagnostic", preset_audit.markdown(data))

    def test_parser_diagnostic_locates_the_route_without_copying_the_token(self):
        text = ('<MODMATRIX><CONNECTION source="Macro:1" dest="Source 1:2" weight="1.0"/>'
                '<CONNECTION source="Macro:2" dest="Source 3:2" weight="2.5e-6"/></MODMATRIX>')
        with patch.object(preset_audit.Path, "read_text", return_value=text):
            detail = preset_audit.parser_detail({"error": "upgrade:invalid-number", "path": "old"})
        self.assertEqual(detail, {"field": "weight", "token": "exponent", "route": 2,
                                  "source": "Macro:2", "destination": "Source 3:2"})

    def test_flanger_acceptance_reports_the_installed_path_and_render(self):
        data = preset_audit.report([{
            "name": "Sychronized",
            "path": r"C:\Public\ROLI\Factory Library\Sychronized.equatorpreset",
            "format": "2.0.11",
            "library": "Factory",
            "uneditedSaveExact": True,
            "renderFinite": True,
            "renderRms": 0.125,
        }])
        self.assertEqual(data["counts"]["pass"], 1)
        text = preset_audit.markdown(data)
        self.assertIn("Sychronized.equatorpreset", text)
        self.assertIn("finite=true", text)
        self.assertIn("uneditedSaveExact=true", text)

    def test_big_trance_stack_requires_render_and_byte_proof(self):
        row = {"name": "Big Trance Stack", "path": "Big Trance Stack",
               "format": "2.0.9", "library": "Factory"}
        data = preset_audit.report([dict(row)])
        self.assertEqual(data["counts"]["fail"], 1)
        self.assertEqual(data["presets"][0]["error"],
                         "installed-check:incomplete")

        row.update({
            "saveBytesIdentical": True,
            "nativeRender": {
                "frames": 81920, "finite": True,
                "peakLeft": 0.2, "peakRight": 0.1,
            },
        })
        self.assertEqual(preset_audit.report([row])["counts"]["pass"], 1)


if __name__ == "__main__":
    unittest.main()
