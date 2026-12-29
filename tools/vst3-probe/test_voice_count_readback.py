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
        with patch.object(probe, "loaded_preset", side_effect=StopIteration):
            with self.assertRaisesRegex(ValueError, "readable Equator2 preset tree"):
                probe.read_voice_count(path, "new")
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

    def test_new_output_rejects_the_worktree_repository_and_worktrees_root(self):
        repository = probe.ROOT.parents[1]
        paths = (
            probe.ROOT,
            probe.ROOT / "new-output",
            repository / "new-output",
            probe.ROOT.parent / "new-output",
            probe.ROOT.parent / "voice-count-nonexistent-sibling" / "new-output",
        )
        with patch.object(Path, "mkdir") as mkdir:
            for path in paths:
                with self.subTest(path=path), self.assertRaisesRegex(ValueError, "outside the repository"):
                    probe.new_output(path)
            mkdir.assert_not_called()

    def test_new_output_rejects_a_worktree_symlink_to_an_external_target(self):
        path = probe.ROOT / "linked-output"
        external = Path(probe.ROOT.anchor) / "voice-count-probe-test-output"
        with patch.object(Path, "resolve", return_value=external), \
             patch.object(Path, "mkdir") as mkdir:
            with self.assertRaisesRegex(ValueError, "outside the repository"):
                probe.new_output(path)
            mkdir.assert_not_called()

    def test_new_output_creates_only_a_new_external_directory(self):
        external = Path(probe.ROOT.anchor) / "voice-count-probe-test-output"
        with patch.object(Path, "mkdir") as mkdir:
            self.assertEqual(probe.new_output(external), external.resolve())
            mkdir.assert_called_once_with()

    def test_new_output_rejects_existing_external_paths_without_deleting_them(self):
        external = Path(probe.ROOT.anchor)
        self.assertTrue(external.is_dir())
        with self.assertRaises(FileExistsError):
            probe.new_output(external)
        self.assertTrue(external.is_dir())

        path = external / "voice-count-probe-test-output"
        with patch.object(Path, "mkdir", side_effect=FileExistsError) as mkdir, \
             patch.object(Path, "unlink") as unlink, patch.object(Path, "rmdir") as rmdir:
            with self.assertRaises(FileExistsError):
                probe.new_output(path)
            mkdir.assert_called_once_with()
            unlink.assert_not_called()
            rmdir.assert_not_called()

        with patch.object(Path, "exists", lambda candidate: candidate == path), \
             patch.object(Path, "mkdir") as mkdir, \
             patch.object(Path, "unlink") as unlink:
            with self.assertRaises(FileExistsError):
                probe.new_output(path)
            mkdir.assert_not_called()
            unlink.assert_not_called()

    def test_new_output_rejects_an_existing_dangling_output_symlink(self):
        path = Path(probe.ROOT.anchor) / "voice-count-probe-test-output"
        with patch.object(Path, "is_symlink", return_value=True), \
             patch.object(Path, "mkdir") as mkdir:
            with self.assertRaisesRegex(FileExistsError, "already exists"):
                probe.new_output(path)
            mkdir.assert_not_called()

    def test_records_changed_load_and_reopen_values(self):
        data = b'<EQUATOR_PRESET uuid="abc"><PARAM id="Voice Count" value="7"/></EQUATOR_PRESET>'
        baseline = b'<EQUATOR_PRESET uuid="def"><PARAM id="Voice Count" value="16.0"/></EQUATOR_PRESET>'
        with patch.object(probe, "make_preset", side_effect=[data, baseline]) as make, \
             patch.object(probe, "read_voice_count", side_effect=["7.0", "4.0"]) as read, \
             patch.object(probe.subprocess, "run") as run, \
             patch.object(Path, "write_bytes") as copies, patch.object(Path, "write_text") as write, \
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
        self.assertEqual(make.call_args_list, [
            call("init", {"Voice Count": "7"}), call("init"),
        ])
        self.assertEqual(copies.call_args_list, [call(data), call(baseline)])
        self.assertEqual(run.call_count, 2)
        self.assertEqual(run.call_args_list[0].args[0], [
            "probe.exe", "--load-preset", str(Path("owned/case-000.equatorpreset")),
            "--dump-state", str(Path("owned/case-000.state")),
        ])
        self.assertEqual(run.call_args_list[1].args[0], [
            "probe.exe", "--load-preset", str(Path("owned/case-000.bootstrap.equatorpreset")),
            "--set-state-file", str(Path("owned/case-000.state")), "--pump-ms", "8000",
            "--dump-state", str(Path("owned/case-000.reopened.state")),
        ])
        self.assertTrue(all(item.kwargs["cwd"] == probe.ROOT for item in run.call_args_list))
        self.assertEqual(write.call_count, 1)

    def test_bootstrap_preserves_init_but_uses_a_distinct_uuid(self):
        baseline = effect_readback.SOURCES["init"].read_bytes()
        candidate = probe.make_preset("init", {"Voice Count": "2"})
        bootstrap = probe.make_preset("init")
        uuid = lambda data: re.search(rb'<EQUATOR_PRESET [^>]*?uuid="([0-9a-f]+)"', data).group(1)
        self.assertNotEqual(uuid(candidate), uuid(bootstrap))
        self.assertNotEqual(uuid(baseline), uuid(bootstrap))
        self.assertEqual(bootstrap.replace(uuid(bootstrap), uuid(baseline)), baseline)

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
