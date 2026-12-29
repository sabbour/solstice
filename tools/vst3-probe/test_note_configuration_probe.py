import re
import struct
import unittest
from pathlib import Path
from unittest.mock import mock_open, patch

import effect_readback
import note_configuration_probe as probe


def tree(kind, properties=None, children=()):
    return kind, properties or {}, list(children)


def component(identity, value=1):
    preset = tree("EQUATOR_PRESET", {"uuid": identity}, [
        tree("PARAM", {"id": "Observed field", "value": value}),
    ])
    core = tree("Eq2CoreState", {"modified": False}, [
        preset, tree("MPEConfiguration", {"observed": value}),
    ])
    return tree("RoliStudioPlayer", {}, [
        tree("PluginGraph", {}, [tree("Equator2", {"stateData": "opaque"}, [])]),
    ]), core


def encoded_int(value):
    if value < 128:
        return bytes([1, value])
    return bytes([2, value & 255, value >> 8])


def encoded_var(value):
    if isinstance(value, str):
        data = value.encode() + b"\0"
        return encoded_int(len(data) + 1) + b"\5" + data
    return encoded_int(1) + b"\2"


def encoded_tree(node):
    kind, props, children = node
    return (kind.encode() + b"\0" + encoded_int(len(props))
            + b"".join(name.encode() + b"\0" + encoded_var(value) for name, value in props.items())
            + encoded_int(len(children)) + b"".join(encoded_tree(child) for child in children))


def encoded_state(core):
    data = b"HEAD" + b"fixture-uuid\0" + encoded_tree(core)
    alphabet = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"
    chars = "".join(alphabet[(int.from_bytes(data[index:index + 3], "little") >> (6 * bit)) & 63]
                    for index in range(0, len(data), 3) for bit in range(4))
    node = tree("Equator2", {"stateData": str(len(data)) + "." + chars})
    player = tree("RoliStudioPlayer", {}, [tree("PluginGraph", {}, [node])])
    chunk = encoded_tree(player)
    bank = b"\0" * 0xAC + len(chunk).to_bytes(4, "big") + chunk
    chars = "".join(alphabet[(int.from_bytes(bank[index:index + 3], "little") >> (6 * bit)) & 63]
                    for index in range(0, len(bank), 3) for bit in range(4))
    xml = b"<IComponent>" + str(len(bank)).encode() + b"." + chars.encode() + b"</IComponent>"
    return b"\0" * 4 + struct.pack("<I", len(xml)) + xml


class NoteConfigurationProbeTests(unittest.TestCase):
    def test_init_copy_only_changes_uuid_and_keeps_line_endings(self):
        path = effect_readback.SOURCES["init"]
        baseline = path.read_bytes()
        with patch.object(probe.uuid, "uuid4") as generator:
            generator.return_value.hex = "a" * 32
            copied, identity = probe.copied_preset(path)
        self.assertEqual(identity, "a" * 32)
        self.assertEqual(re.sub(rb'(<EQUATOR_PRESET\b[^>]*?\buuid=")[0-9a-f]{32}',
                                lambda match: match.group(1) + b"848d262d8ecb4782b64c0cf785589366",
                                copied, count=1), baseline)
        self.assertNotEqual(copied, baseline)
        self.assertIn(b"\r\n", copied)

    def test_file_diff_ignores_only_uuid(self):
        before = b'<EQUATOR_PRESET version="2.0.11" uuid="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"><X/></EQUATOR_PRESET>\r\n'
        after = before.replace(b"a" * 32, b"b" * 32)
        self.assertEqual(probe.preset_diff(before, after), "")
        after = after.replace(b"<X/>", b"<X value=\"2\"/>")
        self.assertIn('<X value="2"/>', probe.preset_diff(before, after))

    def test_rejects_wrong_format_or_multiple_uuid(self):
        for content in (b'<EQUATOR_PRESET version="2.0.10" uuid="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"/>',
                        b'<EQUATOR_PRESET version="2.0.11" uuid="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"/>'
                        b'<EQUATOR_PRESET version="2.0.11" uuid="bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"/>'):
            with self.subTest(content=content), patch.object(Path, "read_bytes", return_value=content):
                with self.assertRaisesRegex(ValueError, "one format 2.0.11"):
                    probe.copied_preset(Path("copy"))

    def test_decodes_core_and_preserves_unknown_state_types(self):
        root = tree("Eq2CoreState", {}, [tree("EQUATOR_PRESET", {"uuid": "abc"}, [
                                             tree("PARAM", {"id": "Observed field", "value": "2"})]),
                                         tree("MPEConfiguration", {"observed": "2"})])
        with patch.object(Path, "read_bytes", return_value=encoded_state(root)):
            decoded = probe.state_component(Path("state"))
            self.assertEqual(effect_readback.loaded_preset(Path("state")),
                             ({"uuid": "abc"}, [("Observed field", "2")]))
            self.assertEqual(effect_readback.preset_tree(Path("state")), ({"uuid": "abc"}, root[2][0][2]))
        self.assertEqual(probe.equator_core(decoded), root)
        self.assertEqual(probe.equator_preset(decoded), root[2][0])
        reader = effect_readback.TreeReader(b"\1\2\x09x", preserve_unknown=True)
        self.assertEqual(reader.var(), {"marker": 9, "hex": "78"})

    def test_core_owner_and_parameter_paths_are_separate(self):
        old, old_core = component("old")
        new, new_core = component("new", 2)
        with patch.object(probe, "state_component", return_value=old), \
             patch.object(probe, "equator_core", return_value=old_core), \
             patch.object(probe, "equator_preset", return_value=old_core[2][0]):
            before = probe.state_snapshot(Path("before"), "old")
        with patch.object(probe, "state_component", return_value=new), \
             patch.object(probe, "equator_core", return_value=new_core), \
             patch.object(probe, "equator_preset", return_value=new_core[2][0]):
            after = probe.state_snapshot(Path("after"), "new")
        self.assertEqual(probe.value_changes(before[0], after[0], True), [
            {"path": "/EQUATOR_PRESET/PARAM[id=Observed field]/@value", "before": 1, "after": 2},
        ])
        self.assertIn({"path": "/Eq2CoreState/MPEConfiguration/@observed", "before": 1, "after": 2},
                      probe.value_changes(before[2], after[2], True))
        self.assertEqual(probe.value_changes(before[1], after[1], True), [])

    def test_rejects_stale_state_and_duplicate_parameters(self):
        value, core = component("old")
        with patch.object(probe, "state_component", return_value=value), \
             patch.object(probe, "equator_preset", return_value=core[2][0]):
            with self.assertRaisesRegex(ValueError, "UUID"):
                probe.state_snapshot(Path("state"), "new")
        repeated = tree("EQUATOR_PRESET", {}, [tree("PARAM", {"id": "X", "value": "1"}),
                                               tree("PARAM", {"id": "X", "value": "2"})])
        paths = probe.tree_paths(repeated)
        self.assertIn("/EQUATOR_PRESET/PARAM[id=X]/@value", paths)
        self.assertIn("/EQUATOR_PRESET/PARAM[id=X]#2/@value", paths)

    def test_rejects_output_in_repository_and_existing_external_paths(self):
        paths = (probe.ROOT, probe.ROOT / "new", probe.ROOT.parents[1] / "new",
                 probe.ROOT.parent / "other-worktree" / "new")
        with patch.object(Path, "mkdir") as mkdir:
            for path in paths:
                with self.subTest(path=path), self.assertRaisesRegex(ValueError, "outside"):
                    probe.new_output(path)
            mkdir.assert_not_called()
        external = Path(probe.ROOT.anchor)
        with self.assertRaises(FileExistsError):
            probe.new_output(external)
        external = external / "note-configuration-probe-test-output"
        with patch.object(Path, "mkdir") as mkdir:
            self.assertEqual(probe.new_output(external), external.resolve())
            mkdir.assert_called_once_with()

    def test_loads_and_reopens_each_side_without_assuming_a_field(self):
        def snapshot(path, identity):
            value = 2 if path.name.startswith("after") else 1
            return ({"/field": value}, {}, {"/MPEConfiguration/observed": value})

        with patch.object(probe, "copied_preset", side_effect=[(b"before", "a"), (b"after", "b")]), \
             patch.object(probe, "state_snapshot", side_effect=snapshot), \
             patch.object(probe.subprocess, "run") as run, \
             patch.object(Path, "read_bytes", return_value=b"fixture"), \
             patch.object(Path, "write_bytes"), patch.object(Path, "write_text"), \
             patch.object(Path, "open", mock_open()):
            result = probe.run_probe(Path("probe.exe"), Path("owned"), Path("before"), Path("after"),
                                     "GLOBAL CHANNEL", "old", "new")
        self.assertEqual(result["presetStateDiff"], [{"path": "/field", "before": 1, "after": 2}])
        self.assertEqual(result["coreStateDiff"],
                         [{"path": "/MPEConfiguration/observed", "before": 1, "after": 2}])
        self.assertEqual(result["reopen"]["after"], {"preset": [], "component": [], "core": []})
        self.assertEqual([entry.args[0][1::2] for entry in run.call_args_list],
                         [["--load-preset", "--dump-state"], ["--set-state-file", "--dump-state"]] * 2)
        self.assertTrue(all(entry.kwargs["timeout"] == 600 for entry in run.call_args_list))

    def test_state_only_reports_reopen_changes_and_missing_preset_diff(self):
        def snapshot(path, identity):
            value = 2 if path.name.startswith("after") else 1
            if "reopened" in path.name:
                value = 3
            return ({"/field": value}, {}, {"/MPEConfiguration/observed": value})

        with patch.object(probe, "state_component"), \
             patch.object(probe, "equator_preset", return_value=tree("EQUATOR_PRESET", {"uuid": "abc"})), \
             patch.object(probe, "state_snapshot", side_effect=snapshot), \
             patch.object(probe.subprocess, "run") as run, \
             patch.object(Path, "read_bytes", return_value=b"state"), \
             patch.object(Path, "write_bytes"), patch.object(Path, "write_text"), \
             patch.object(Path, "open", mock_open()):
            result = probe.run_probe(Path("probe.exe"), Path("owned"), None, None,
                                     "GLOBAL CHANNEL", "old", "new", Path("before-state"), Path("after-state"))
        self.assertIsNone(result["presetFileDiff"])
        self.assertEqual(result["reopen"]["after"]["core"],
                         [{"path": "/MPEConfiguration/observed", "before": 2, "after": 3}])
        self.assertEqual(run.call_count, 4)


if __name__ == "__main__":
    unittest.main()
