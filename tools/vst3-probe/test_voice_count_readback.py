import re
import unittest
from pathlib import Path
from unittest.mock import call, mock_open, patch

import effect_readback
import voice_count_readback as probe


class VoiceCountReadbackTests(unittest.TestCase):
    def test_preset_copy_changes_only_uuid_and_voice_count(self):
        baseline = effect_readback.SOURCES["init"].read_bytes()
        copy = effect_readback.make_preset("init", {"Voice Count": "7"})
        restored = re.sub(
            rb'(<EQUATOR_PRESET [^>]*?uuid=")[0-9a-f]+',
            lambda match: match.group(1) + re.search(
                rb'<EQUATOR_PRESET [^>]*?uuid="([0-9a-f]+)', baseline
            ).group(1),
            copy,
            count=1,
        )
        restored = restored.replace(b'<PARAM id="Voice Count" value="7"/>',
                                    b'<PARAM id="Voice Count" value="16.0"/>')
        self.assertEqual(restored, baseline)

    def test_readback_rejects_stale_or_ambiguous_state(self):
        path = Path("state")
        with patch.object(probe, "loaded_preset", return_value=(
            {"uuid": "old"}, [("Voice Count", 2)]
        )):
            with self.assertRaisesRegex(ValueError, "UUID"):
                probe.read_voice_count(path, "new")
        with patch.object(probe, "loaded_preset", return_value=(
            {"uuid": "new"}, [("Voice Count", 2), ("Voice Count", 4)]
        )):
            with self.assertRaisesRegex(ValueError, "one Voice Count"):
                probe.read_voice_count(path, "new")
        for value in ("bad", "NaN", "Infinity"):
            with self.subTest(value=value), patch.object(probe, "loaded_preset", return_value=(
                {"uuid": "new"}, [("Voice Count", value)]
            )):
                with self.assertRaisesRegex(ValueError, "invalid Voice Count"):
                    probe.read_voice_count(path, "new")

    def test_new_output_rejects_outside_and_existing_directories(self):
        with patch.object(Path, "mkdir") as mkdir:
            with self.assertRaises(ValueError):
                probe.new_output(probe.ROOT.parent / "outside")
            mkdir.assert_not_called()
        with patch.object(Path, "mkdir", side_effect=FileExistsError):
            with self.assertRaises(FileExistsError):
                probe.new_output(probe.ROOT / "already-exists")

    def test_records_changed_load_and_reopen_values(self):
        data = b'<EQUATOR_PRESET uuid="abc"><PARAM id="Voice Count" value="7"/></EQUATOR_PRESET>'
        with patch.object(probe, "make_preset", return_value=data), \
             patch.object(probe, "read_voice_count", side_effect=["7.0", "4.0"]) as read, \
             patch.object(probe.subprocess, "run") as run, \
             patch.object(Path, "write_bytes"), patch.object(Path, "write_text") as write, \
             patch.object(Path, "read_bytes", return_value=b"fixture"), \
             patch.object(Path, "open", mock_open()):
            result = probe.run_probe(Path("probe.exe"), Path("owned"), [7])
        self.assertEqual(result["cases"], [{
            "candidate": 7, "loaded": "7.0", "reloaded": "4.0",
            "loadMatches": True, "reloadMatches": False,
        }])
        self.assertEqual(read.call_args_list, [
            call(Path("owned/case-000.state"), "abc"),
            call(Path("owned/case-000.reopened.state"), "abc"),
        ])
        self.assertEqual(run.call_count, 2)
        self.assertEqual(run.call_args_list[0].args[0][1::2],
                         ["--load-preset", "--dump-state"])
        self.assertEqual(run.call_args_list[1].args[0][1::2],
                         ["--set-state-file", "--dump-state"])
        self.assertEqual(write.call_count, 1)

    def test_process_failure_does_not_write_report(self):
        data = b'<EQUATOR_PRESET uuid="abc"></EQUATOR_PRESET>'
        with patch.object(probe, "make_preset", return_value=data), \
             patch.object(probe.subprocess, "run", side_effect=probe.subprocess.TimeoutExpired("probe", 600)), \
             patch.object(Path, "write_bytes"), patch.object(Path, "write_text") as write, \
             patch.object(Path, "open", mock_open()):
            with self.assertRaises(probe.subprocess.TimeoutExpired):
                probe.run_probe(Path("probe.exe"), Path("owned"), [7])
        write.assert_not_called()


if __name__ == "__main__":
    unittest.main()
