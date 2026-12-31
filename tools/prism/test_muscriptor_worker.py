import hashlib
import io
import json
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import muscriptor_worker as worker


class MuScriptorTests(unittest.TestCase):
    def test_direct_checkpoint_reads_only_on_windows_arm64(self):
        def read(path, device, backend="mmap"):
            return path, device, backend

        module = SimpleNamespace(load_file=read)
        module.TranscriptionModel = SimpleNamespace(load_model=lambda path, device: module.load_file(path, device))
        with patch.dict("sys.modules", muscriptor=SimpleNamespace(transcription_model=module)), \
                patch("sysconfig.get_platform", side_effect=["win-arm64", "win-amd64"]):
            self.assertEqual(worker.load_model("large"), ("large", "cpu", "pread"))
            self.assertIs(module.load_file, read)
            self.assertEqual(worker.load_model("large"), ("large", "cpu", "mmap"))

    def test_worker_distinguishes_missing_access_from_memory_exhaustion(self):
        args = ["model.safetensors", "clip.wav", "download"]
        denied = worker.urllib.error.HTTPError("https://huggingface.co", 403, "", {}, None)
        with patch.object(worker, "prepare", side_effect=denied) as prepare:
            with self.assertRaises(SystemExit) as stopped:
                worker.main(args)
            self.assertEqual(stopped.exception.code, 2)
            prepare.assert_called_once_with(Path(args[0]), False, "large")
        with patch.object(worker, "prepare"), patch.object(worker, "transcribe") as transcribe:
            for error in (MemoryError(), RuntimeError("DefaultCPUAllocator: not enough memory")):
                transcribe.side_effect = error
                with self.assertRaises(SystemExit) as stopped:
                    worker.main(args)
                self.assertEqual(stopped.exception.code, 4)
            transcribe.side_effect = RuntimeError("Invalid audio")
            with self.assertRaises(RuntimeError):
                worker.main(args)

    def test_missing_token_stops_before_download(self):
        with TemporaryDirectory(dir=".") as folder, \
                patch.object(worker, "read_token", return_value=""), \
                patch.object(worker.urllib.request, "build_opener") as build:
            with self.assertRaises(SystemExit) as stopped:
                worker.prepare(Path(folder) / "model.safetensors", False)
            self.assertEqual(stopped.exception.code, 2)
            build.assert_not_called()

    def test_pair_chords_and_repeated_notes_without_drum_hits(self):
        def start(index, pitch, time, instrument="synth"):
            return SimpleNamespace(index=index, pitch=pitch, start_time=time, instrument=instrument)

        def end(index, time):
            return SimpleNamespace(start_event_index=index, end_time=time)

        events = [start(1, 60, 0), start(2, 64, 0), start(3, 35, 0, "drums"),
                  end(3, .1), end(1, .2), start(4, 60, .2), end(4, .5), end(2, .7)]
        self.assertEqual(worker.notes(events, .6), [(0, .2, 60), (0, .6, 64), (.2, .5, 60)])
        with self.assertRaises(ValueError):
            worker.notes(events[:-1], .6)

    def test_retry_after_interrupted_transfer_and_reuse_without_credentials(self):
        data = b"verified checkpoint"
        with TemporaryDirectory(dir=".") as folder, \
                patch.dict(worker.MODELS, large=("revision", len(data), hashlib.sha256(data).hexdigest(), {})), \
                patch.object(worker, "read_token", return_value="test-value") as token, \
                patch.object(worker.urllib.request, "build_opener") as build:
            weights = Path(folder) / "model.safetensors"
            first, second = io.BytesIO(data[:4]), io.BytesIO(data[4:])
            first.status = 200
            second.status, second.headers = 206, {"Content-Range": f"bytes 4-{len(data)-1}/{len(data)}"}
            opener = build.return_value
            opener.open.side_effect = [first, second]
            with self.assertRaises(SystemExit):
                worker.prepare(weights, False)
            self.assertFalse(weights.exists())
            with patch.object(worker, "progress") as report:
                worker.prepare(weights, False)
            self.assertEqual(report.call_args_list[0].args, (f"downloading 4 {len(data)}",))
            self.assertEqual(report.call_args_list[-2].args, (f"downloading {len(data)} {len(data)}",))
            self.assertEqual(report.call_args.args, ("verify",))
            request = opener.open.call_args.args[0]
            self.assertIn("/muscriptor-large/", request.full_url)
            self.assertEqual(request.get_header("Range"), "bytes=4-")
            self.assertEqual(request.get_header("Authorization"), "Bearer test-value")
            redirect = worker.OfficialRedirect().redirect_request
            redirected = redirect(request, None, 302, "", {}, "https://cdn.hf.co/weights")
            self.assertFalse(redirected.has_header("Authorization"))
            with self.assertRaises(ValueError):
                redirect(request, None, 302, "", {}, "https://other.example/weights")
            self.assertTrue(all(b"test-value" not in path.read_bytes() for path in weights.parent.iterdir()))
            token.reset_mock()
            build.reset_mock()
            worker.prepare(weights, True)
            weights.write_bytes(b"x" * len(data))
            with self.assertRaises(SystemExit):
                worker.prepare(weights, True)
            token.assert_not_called()
            build.assert_not_called()

    def test_server_ignores_range_and_progress_restarts_before_writing(self):
        data = b"fresh"
        with TemporaryDirectory(dir=".") as folder, \
                patch.dict(worker.MODELS, large=("revision", len(data), hashlib.sha256(data).hexdigest(), {})), \
                patch.object(worker, "read_token", return_value="test-value"), \
                patch.object(worker.urllib.request, "build_opener") as build, \
                patch.object(worker, "progress") as report:
            weights = Path(folder) / "model.safetensors"
            weights.with_suffix(".partial").write_bytes(b"old")
            response = io.BytesIO(data)
            response.status = 200
            build.return_value.open.return_value = response
            worker.prepare(weights, False)
            self.assertEqual(weights.read_bytes(), data)
            self.assertEqual([call.args[0] for call in report.call_args_list],
                             ["downloading 3 5", "downloading 0 5", "downloading 5 5", "verify"])

    def test_switch_sizes_and_reuse_verified_weights_offline(self):
        with TemporaryDirectory(dir=".") as folder, \
                patch.dict(worker.MODELS), \
                patch.object(worker, "read_token", return_value="test-value") as token, \
                patch.object(worker.urllib.request, "build_opener") as build:
            for variant, (revision, _, _, architecture) in worker.MODELS.items():
                data = variant.encode().ljust(16)
                worker.MODELS[variant] = revision, len(data), hashlib.sha256(data).hexdigest(), architecture
                weights = Path(folder) / variant / "model.safetensors"
                response = io.BytesIO(data)
                response.status = 200
                build.return_value.open.return_value = response
                worker.prepare(weights, False, variant)
                request = build.return_value.open.call_args.args[0]
                self.assertIn(f"/muscriptor-{variant}/resolve/{revision}/", request.full_url)
                config = json.loads(weights.with_name("config.json").read_bytes())
                self.assertEqual(config, dict(model_type="muscriptor", variant=variant, **architecture))
            self.assertEqual(build.return_value.open.call_count, 3)
            token.reset_mock()
            build.reset_mock()
            for variant in worker.MODELS:
                weights = Path(folder) / variant / "model.safetensors"
                worker.prepare(weights, True, variant)
                other = "medium" if variant == "small" else "small"
                with self.assertRaises(SystemExit) as stopped:
                    worker.prepare(weights, True, other)
                self.assertEqual(stopped.exception.code, 3)
            token.assert_not_called()
            build.assert_not_called()


if __name__ == "__main__":
    unittest.main()
