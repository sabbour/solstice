import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import types
import unittest
from unittest import mock


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
RUNNER = "tools/prism/azure/runner.py"
FILES = (
    "tools/prism/scratch-model.json", "tools/prism/synthesis/scratch_model.py",
    "tools/prism/synthesis/scratch_energy.py", "tools/prism/synthesis/scratch_transfer.py",
    RUNNER, "preset-schema/2.0.11.document.json", "preset-schema/2.0.11.field-values.json",
)


def sha(value):
    return hashlib.sha256(value).hexdigest()


def module(name):
    spec = importlib.util.spec_from_file_location(name, HERE / (name + ".py"))
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def fake_azure():
    identity = types.ModuleType("azure.identity")
    identity.ManagedIdentityCredential = object
    blob = types.ModuleType("azure.storage.blob")
    blob.BlobServiceClient = object
    return {"azure": types.ModuleType("azure"), "azure.identity": identity,
            "azure.storage": types.ModuleType("azure.storage"), "azure.storage.blob": blob}


class Blob:
    def __init__(self, value):
        self.value = value

    def download_blob(self):
        return self

    def readall(self):
        return self.value


class Client:
    def __init__(self, values):
        self.values = values

    def get_blob_client(self, container, name):
        return Blob(self.values[container + "/" + name])


class RuntimeTests(unittest.TestCase):
    def test_bootstrap_checks_manifest_then_runner_before_execution(self):
        with mock.patch.dict(sys.modules, fake_azure()):
            bootstrap = module("scratch_bootstrap")
        runner = b"public runner"
        manifest = json.dumps({"format": "prism-scratch-code-v1", "files": {RUNNER: sha(runner)}}).encode()
        client = Client({"code/immutable/manifest.json": manifest, "code/immutable/" + RUNNER: runner})
        with tempfile.TemporaryDirectory(dir=HERE) as directory:
            target = Path(directory) / "runner.py"
            bootstrap.load(client, "immutable", target, sha(manifest))
            self.assertEqual(runner, target.read_bytes())
            target.unlink()
            client.values["code/immutable/" + RUNNER] = b"changed"
            with self.assertRaisesRegex(ValueError, "downloaded public runner"):
                bootstrap.load(client, "immutable", target, sha(manifest))
            self.assertFalse(target.exists())
            client.values["code/immutable/manifest.json"] = b"changed"
            with self.assertRaisesRegex(ValueError, "public code manifest"):
                bootstrap.load(client, "immutable", target, sha(manifest))

    def test_runner_rechecks_all_public_files_and_transfer(self):
        with mock.patch.dict(sys.modules, fake_azure()):
            runner = module("runner")
        with tempfile.TemporaryDirectory(dir=HERE) as directory:
            root = Path(directory)
            code, data = root / "code", root / "data"
            hashes = {}
            for name in FILES:
                path = code / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(name.encode())
                hashes[name] = sha(name.encode())
            manifest = json.dumps({"format": "prism-scratch-code-v1", "files": hashes}).encode()
            (code / "manifest.json").write_bytes(manifest)
            data.mkdir()
            (data / "transfer.json").write_text(json.dumps({"format": "prism-scratch-transfer-v1", "shards": {"000000": {}}}))
            runner.verify_code(code, sha(manifest), code / RUNNER)
            runner.verify_transfer(data, sha((data / "transfer.json").read_bytes()))
            (code / "extra.py").write_bytes(b"extra")
            with self.assertRaisesRegex(ValueError, "downloaded public code files differ"):
                runner.verify_code(code, sha(manifest), code / RUNNER)
            (code / "extra.py").unlink()
            (code / RUNNER).write_bytes(b"bad")
            with self.assertRaisesRegex(ValueError, "downloaded public code SHA256"):
                runner.verify_code(code, sha(manifest), code / RUNNER)
            (data / "transfer.json").write_text("{}")
            with self.assertRaisesRegex(ValueError, "sanitized scratch transfer SHA256"):
                runner.verify_transfer(data, sha(b"fixed"))

    def test_max_steps_are_exact_and_resume_is_rejected(self):
        with mock.patch.dict(sys.modules, fake_azure()):
            runner = module("runner")
        runner.pilot_steps(["--max-steps", "2500"], "2500")
        runner.pilot_steps(["--max-steps=2500"], "2500")
        for args, expected in ((["--max-steps", "02500"], "2500"), (["--max-steps", "2500", "--max-steps", "2500"], "2500"),
                               (["--max-steps", "2500", "--resume"], "2500"), ([], "2500"), (["--max-steps", "0"], "0")):
            with self.assertRaisesRegex(ValueError, "positive|max steps"):
                runner.pilot_steps(args, expected)

    def test_old_image_bootstrap_fails_before_any_azure_access(self):
        with mock.patch.dict(sys.modules, fake_azure()):
            runner = module("runner")
        with mock.patch.dict(os.environ, {"PRISM_PILOT": "1", "PRISM_RUN_ID": "pilot"}, clear=True), \
                mock.patch.object(runner, "service") as service:
            with self.assertRaisesRegex(ValueError, "pilot image bootstrap cannot verify"):
                runner.main()
            service.assert_not_called()


@unittest.skipUnless(shutil.which("pwsh"), "PowerShell 7 required")
class LauncherTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(dir=HERE)
        self.root = Path(self.temporary.name)
        self.code = self.root / "code"
        self.package = self.root / "package"
        self.package.mkdir()
        self.transfer = self.package / "transfer.json"
        self.transfer.write_text('{"format":"prism-scratch-transfer-v1","shards":{"000000":{}}}')
        self.manifest = self.root / "manifest.json"
        self.log = self.root / "azure.jsonl"
        self.driver = self.root / "driver.ps1"
        self.driver.write_text(r"""
$ErrorActionPreference = 'Stop'
function global:az {
    $command = @($args)
    Add-Content $env:FAKE_LOG (ConvertTo-Json -Compress -InputObject $command)
    $global:LASTEXITCODE = 0
    if ($command[0] -eq 'storage' -and $command[1] -eq 'account') {
        $accounts = @($env:FAKE_ACCOUNTS -split ',')
        if ($command[2] -eq 'show') {
            $name = $command[[array]::IndexOf($command, '-n') + 1]
            if ($env:FAKE_SHOW_WRONG -eq '1') { $accounts[0]; return }
            if ($accounts -contains $name) { $name }; return
        }
        $accounts[0]; return
    }
    if ($command[0] -eq 'containerapp' -and $command[1] -eq 'job' -and $command[2] -eq 'show') {
        $identity = @{type='UserAssigned'; userAssignedIdentities=@{'/identity'=@{clientId='client'}}}
        $container = @{name='trainer'; image='old'; resources=@{cpu='8'; memory='56Gi'}; env=@(@{name='AZURE_CLIENT_ID'; value='client'})}
        if ($env:FAKE_JOB_STORAGE) { $container.env += @{name='PRISM_STORAGE_ACCOUNT'; value=$env:FAKE_JOB_STORAGE} }
        $definition = @{name=$env:FAKE_JOB; identity=$identity; properties=@{provisioningState='Succeeded'; configuration=@{triggerType='Manual'}; template=@{containers=@($container)}}}
        if ($env:FAKE_LEGACY -eq '1') { $container | ConvertTo-Json -Depth 8 -Compress; return }
        if ($env:FAKE_OWNERSHIP -eq '1') { $definition.identity.userAssignedIdentities['/identity'].clientId='wrong' }
        $definition | ConvertTo-Json -Depth 8 -Compress; return
    }
    if ($command[0] -eq 'containerapp' -and $command[1] -eq 'job' -and $command[2] -eq 'execution') {
        if ($env:FAKE_ACTIVE -eq '1') { '["Running"]' } else { '[]' }; return
    }
    if ($command[0] -eq 'storage' -and $command[1] -eq 'blob' -and $command[2] -eq 'list') {
        $container = $command[[array]::IndexOf($command, '-c') + 1]
        if (($env:FAKE_OCCUPIED -eq 'code' -and $container -eq 'code') -or ($env:FAKE_OCCUPIED -eq 'models' -and $container -eq 'models')) { '["occupied"]' } else { '[]' }; return
    }
    if ($command[0] -eq 'storage' -and $command[1] -eq 'blob' -and $command[2] -eq 'download') {
        $destination = $command[[array]::IndexOf($command, '-f') + 1]
        if ($env:FAKE_REMOTE -eq '1') { Set-Content $destination 'wrong' } else { Copy-Item $env:FAKE_TRANSFER $destination }; return
    }
    if ($command[0] -eq 'containerapp' -and $command[1] -eq 'job' -and $command[2] -eq 'start') { 'execution'; return }
}
& $env:FAKE_SCRIPT @args
""")
        result = self.invoke("code", ["-Code", str(self.code), "-CodeManifest", str(self.manifest)])
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        self.transfer_sha = sha(self.transfer.read_bytes())
        self.code_sha = sha(self.manifest.read_bytes())

    def tearDown(self):
        self.temporary.cleanup()

    def invoke(self, action, extra=(), **env):
        arguments = ["-Action", action, "-Root", str(ROOT), *extra]
        if action == "launch":
            arguments += ["-Package", str(self.package), "-Code", str(self.code), "-Prefix", "data-fixed",
                          "-RunId", "pilot-run", "-ResourceGroup", "group"]
        environment = dict(os.environ, FAKE_SCRIPT=str(HERE / "scratch-cloud.ps1"), FAKE_LOG=str(self.log),
                           FAKE_JOB="job-prism-pilot", FAKE_TRANSFER=str(self.transfer), FAKE_ACCOUNTS="storage")
        environment.update(env)
        encoded = json.dumps(arguments)
        script = self.driver.read_text().split("& $env:FAKE_SCRIPT")[0]
        script += """$values = $env:FAKE_ARGS | ConvertFrom-Json -NoEnumerate
$named = @{}
for ($i = 0; $i -lt $values.Count; $i++) {
    $key = $values[$i].TrimStart('-')
    if ($i + 1 -lt $values.Count -and -not $values[$i + 1].StartsWith('-')) {
        $i++; $named[$key] = $values[$i]
    } else { $named[$key] = $true }
}
& $env:FAKE_SCRIPT @named
"""
        environment["FAKE_ARGS"] = encoded
        self.driver.write_text(script)
        return subprocess.run(["pwsh", "-NoProfile", "-File", str(self.driver)], env=environment, text=True,
                              capture_output=True)

    def pilot(self, extra=(), **env):
        args = ["-Pilot", "-JobName", "job-prism-pilot", "-StorageAccount", "storage", "-MaxSteps", "2500",
                "-Image", "registry.azurecr.io/prism@sha256:" + "a" * 64,
                "-TransferSha256", self.transfer_sha, "-CodeManifest", str(self.manifest),
                "-CodeManifestSha256", self.code_sha]
        for index, value in enumerate(extra):
            if value.startswith("-"):
                if value in args:
                    args[args.index(value) + 1] = extra[index + 1]
                else:
                    args.append(value)
                    if index + 1 < len(extra) and not extra[index + 1].startswith("-"):
                        args.append(extra[index + 1])
            elif index == 0 or not extra[index - 1].startswith("-") or extra[index - 1] in args:
                continue
        return self.invoke("launch", args, **env)

    def calls(self):
        return [json.loads(line) for line in self.log.read_text().splitlines()] if self.log.exists() else []

    def test_pilot_passes_pins_and_start_is_bounded(self):
        result = self.pilot()
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        calls = self.calls()
        uploads = [call for call in calls if call[:3] == ["storage", "blob", "upload"]]
        self.assertEqual(8, len(uploads))
        for call in uploads:
            self.assertEqual("false", call[call.index("--overwrite") + 1])
        start = next(call for call in calls if call[:3] == ["containerapp", "job", "start"])
        self.assertEqual("job-prism-pilot", start[start.index("-n") + 1])
        self.assertIn("PRISM_TRANSFER_SHA256=" + self.transfer_sha, start)
        self.assertIn("PRISM_CODE_MANIFEST_SHA256=" + self.code_sha, start)
        self.assertIn("PRISM_MAX_STEPS=2500", start)
        args = next(value for value in start if value.startswith("PRISM_ARGS="))
        self.assertEqual(1, args.count("--max-steps"))
        self.assertIn("--max-steps 2500", args)
        self.assertNotIn("--family-mixed", args)

    def test_family_mixed_pilot_forwards_once_and_rejects_nonpilot(self):
        result = self.pilot(["-FamilyMixed"])
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        start = next(call for call in self.calls() if call[:3] == ["containerapp", "job", "start"])
        args = next(value for value in start if value.startswith("PRISM_ARGS="))
        self.assertEqual("PRISM_ARGS=--dataset {data} --output {out} --device cuda --stream --epochs 40 "
                         "--batch-size 8 --family-mixed --max-steps 2500", args)
        self.assertEqual(1, args.split().count("--family-mixed"))
        self.assertEqual(1, args.split().count("--max-steps"))
        self.assertNotIn("--resume", args)
        for action, extra in (("launch", ["-FamilyMixed"]), ("code", ["-FamilyMixed"]), ("upload", ["-FamilyMixed"])):
            with self.subTest(action=action):
                self.log.unlink(missing_ok=True)
                result = self.invoke(action, extra)
                self.assertNotEqual(0, result.returncode)
                self.assertIn("FamilyMixed requires -Action launch with -Pilot", result.stdout + result.stderr)
                self.assertEqual([], self.calls())
        result = self.pilot(["-FamilyMixed", "-Resume"])
        self.assertNotEqual(0, result.returncode)
        self.assertIn("no Resume", result.stdout + result.stderr)
        self.assertFalse(any(call[:3] == ["containerapp", "job", "start"] for call in self.calls()))

    def test_two_accounts_never_fall_back_or_write_to_the_first(self):
        env = {"FAKE_ACCOUNTS": "firststorage,approvedstorage", "FAKE_JOB_STORAGE": "approvedstorage"}
        result = self.pilot(["-StorageAccount", "approvedstorage"], **env)
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        calls = self.calls()
        self.assertFalse(any(call[:3] == ["storage", "account", "list"] for call in calls))
        self.assertTrue(any(call[:3] == ["storage", "account", "show"] and
                            call[call.index("-n") + 1] == "approvedstorage" and
                            call[call.index("-g") + 1] == "group" for call in calls))
        for call in calls:
            if call[:2] == ["storage", "blob"]:
                self.assertEqual("approvedstorage", call[call.index("--account-name") + 1])
        start = next(call for call in calls if call[:3] == ["containerapp", "job", "start"])
        self.assertIn("PRISM_STORAGE_ACCOUNT=approvedstorage", start)
        for account, changes, message in (
                ("missingstorage", {}, "not in resource group group"),
                ("approvedstorage", {"FAKE_SHOW_WRONG": "1"}, "not in resource group group"),
                ("approvedstorage", {"FAKE_JOB_STORAGE": "firststorage"}, "job storage account differs")):
            with self.subTest(account=account, changes=changes):
                self.log.unlink(missing_ok=True)
                result = self.pilot(["-StorageAccount", account], **(env | changes))
                self.assertNotEqual(0, result.returncode, result.stdout + result.stderr)
                self.assertIn(message, result.stdout + result.stderr)
                calls = self.calls()
                self.assertFalse(any(call[:3] == ["storage", "account", "list"] for call in calls))
                self.assertFalse(any(call[:3] in (["storage", "blob", "upload"], ["containerapp", "job", "start"])
                                     for call in calls))

    def test_rejects_wrong_pins_active_job_and_occupied_output_before_writes(self):
        for extra, env, message in (
                (["-TransferSha256", "b" * 64], {}, "Local scratch transfer"),
                (["-CodeManifestSha256", "b" * 64], {}, "Public code manifest"),
                (["-StorageAccount", ""], {}, "explicit valid StorageAccount"),
                (["-StorageAccount", "Invalid!"], {}, "explicit valid StorageAccount"),
                (["-MaxSteps", "0"], {}, "positive MaxSteps"),
                (["-Image", "registry.azurecr.io/prism:mutable"], {}, "immutable image"),
                (["-Resume"], {}, "no Resume"),
                (["-JobName", "job-prism-train"], {}, "shared or baseline"),
                ([], {"FAKE_ACTIVE": "1"}, "active or unknown"),
                ([], {"FAKE_OCCUPIED": "code"}, "code/pilot-run is not empty"),
                ([], {"FAKE_OCCUPIED": "models"}, "models/pilot-run is not empty"),
                ([], {"FAKE_REMOTE": "1"}, "Frozen scratch dataset differs"),
                ([], {"FAKE_OWNERSHIP": "1"}, "user-assigned identity")):
            with self.subTest(extra=extra, env=env):
                self.log.unlink(missing_ok=True)
                result = self.pilot(extra, **env)
                self.assertNotEqual(0, result.returncode, result.stdout + result.stderr)
                self.assertIn(message, result.stdout + result.stderr)
                self.assertFalse(any(call[:3] in (["storage", "blob", "upload"], ["containerapp", "job", "start"])
                                     for call in self.calls()))

    def test_legacy_defaults_still_target_shared_job(self):
        result = self.invoke("launch", [], FAKE_LEGACY="1")
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        start = next(call for call in self.calls() if call[:3] == ["containerapp", "job", "start"])
        self.assertEqual("job-prism-train", start[start.index("-n") + 1])
        self.assertNotIn("PRISM_PILOT=1", start)
        self.assertNotIn("--max-steps", " ".join(start))
        self.assertNotIn("--family-mixed", " ".join(start))
        self.assertTrue(any(call[:3] == ["storage", "account", "list"] and
                            call[call.index("--query") + 1] == "[0].name" for call in self.calls()))
        self.log.unlink()
        result = self.invoke("launch", ["-Resume"], FAKE_LEGACY="1")
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        start = next(call for call in self.calls() if call[:3] == ["containerapp", "job", "start"])
        args = next(value for value in start if value.startswith("PRISM_ARGS="))
        self.assertEqual(1, args.split().count("--resume"))
        self.assertNotIn("--family-mixed", args)
        self.assertNotIn("--max-steps", args)


if __name__ == "__main__":
    unittest.main()
