$ErrorActionPreference = 'Stop'

Describe 'local render orchestration' {
    BeforeAll {
        $script:root = Join-Path $TestDrive 'PRISM local workflow'
        $script:impl = Join-Path $script:root 'implementation'
        $script:synthesis = Join-Path $script:impl 'tools\prism\synthesis'
        $script:presets = @(
            (Join-Path $script:root 'Factory Library\Presets One'),
            (Join-Path $script:root 'Factory Library\Presets Two')
        )
        $script:assets = Join-Path $script:root 'Factory Library\Assets'
        $script:data = Join-Path $script:root 'local data'
        $script:code = Join-Path $script:root 'training code'
        @(
            $script:synthesis
            $script:presets
            $script:code
            (Join-Path $script:assets 'Samples')
        ) | ForEach-Object {
            New-Item -ItemType Directory $_ | Out-Null
        }
        Set-Content (Join-Path $script:presets[0] 'One.equatorpreset') 'one'
        Set-Content (Join-Path $script:presets[1] 'Two.equatorpreset') 'two'
        Set-Content (Join-Path $script:assets 'Samples\Asset.roliinstrument') `
            ('ROLI' + "`0" * 4 + '0123456789abcdef0123456789abcdef')
        Set-Content (Join-Path $script:code 'train.py') 'print("train")'

        @'
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

parser = argparse.ArgumentParser()
parser.add_argument("action")
parser.add_argument("--output", type=Path, required=True)
parser.add_argument("--raw-output", type=Path, required=True)
parser.add_argument("--preset-root", action="append", required=True)
parser.add_argument("--asset-root", type=Path, required=True)
parser.add_argument("--workers", type=int)
args = parser.parse_args()
assert args.action == "generate"
assert len(args.preset_root) == 2
preset = next(Path(args.preset_root[0]).glob("*.equatorpreset"))
args.output.mkdir(parents=True, exist_ok=True)
args.raw_output.mkdir(parents=True, exist_ok=True)
np.savez(
    args.output / "0000.npz",
    features=np.ones((1, 200, 2, 128), dtype=np.float16),
    grids=np.ones((1, 128), dtype=np.uint8),
    features_other=np.full((1, 200, 2, 128), 2, dtype=np.float16),
    features_combined=np.full((1, 200, 2, 128), 3, dtype=np.float16),
    pooled=np.ones((1, 40, 2, 64), dtype=np.float16),
)
(args.output / "0000.json").write_text(json.dumps([{
    "preset": 0,
    "class_id": 0,
    "variant": 0,
    "original_sha256": hashlib.sha256(preset.read_bytes()).hexdigest(),
}]))
(args.output / "0000.complete.json").write_text(json.dumps({
    "version": "factory-test", "presets": [0], "clips": 1,
}))
(args.output / "manifest.json").write_text(json.dumps({
    "version": "factory-test",
    "preset_root": args.preset_root,
    "asset_root": str(args.asset_root),
    "bands": 128,
    "feature_frames": 200,
    "feature_hop": 960,
    "feature_window": 2048,
    "count": 2,
}))
raw_shard = args.raw_output / "0000"
raw_shard.mkdir(parents=True, exist_ok=True)
(raw_shard / "0-8.wav").write_bytes(b"RIFF-local-audio")
'@ | Set-Content (Join-Path $script:synthesis 'factory_dataset.py')

        @'
import argparse
import json
from pathlib import Path

import numpy as np

parser = argparse.ArgumentParser()
parser.add_argument("--input", type=Path, required=True)
parser.add_argument("--raw", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
parser.add_argument("--model", type=Path, required=True)
parser.add_argument("--device")
parser.add_argument("--threads", type=int)
args = parser.parse_args()
assert args.input.joinpath("0000.complete.json").exists()
assert args.raw.joinpath("0000", "0-8.wav").exists()
args.output.mkdir(parents=True, exist_ok=True)
row = json.loads((args.input / "0000.json").read_text())
row[0]["separated"] = True
(args.output / "0000.json").write_text(json.dumps(row))
np.savez(
    args.output / "0000.npz",
    features=np.ones((1, 200, 2, 128), dtype=np.float16),
    grids=np.ones((1, 128), dtype=np.uint8),
    features_other=np.full((1, 200, 2, 128), 2, dtype=np.float16),
    features_combined=np.full((1, 200, 2, 128), 3, dtype=np.float16),
    pooled=np.ones((1, 40, 2, 64), dtype=np.float16),
)
'@ | Set-Content (Join-Path $script:synthesis 'separate.py')
    }

    It 'creates, resumes, sanitizes, and uploads through production entrypoints' {
        Mock az {
            $command = $args -join ' '
            if ($command -like 'storage account list*') {
                return 'stprismtest'
            }
            if ($command -like 'containerapp job show*') {
                return '{"name":"train","image":"image","resources":{"cpu":"8","memory":"56Gi"},"env":[{"name":"AZURE_CLIENT_ID","value":"client"}]}'
            }
            if ($command -like 'storage blob upload-batch*-d data*') {
                $source = $args[$args.IndexOf('-s') + 1]
                @(Get-ChildItem $source -Recurse -File).Extension |
                    Should -Not -Contain '.wav'
                @(Get-ChildItem $source -Recurse -File).Name |
                    Should -Not -Contain '0000.complete.json'
                Test-Path (Join-Path $source 'factory-data\privacy.json') |
                    Should -BeTrue
                Test-Path (Join-Path $source 'factory-separated\privacy.json') |
                    Should -BeTrue
                return
            }
            if ($command -like 'containerapp job start*') {
                return 'execution-test'
            }
        }

        $entrypoint = Join-Path $PSScriptRoot 'render-local.ps1'
        & $entrypoint `
            -DataFolder $script:data -PresetRoot $script:presets `
            -AssetRoot $script:assets -ImplFolder $script:impl `
            -GeneratorArgs '--workers 1' -Separate `
            -SeparationModel (Join-Path $script:root 'models\stem model.onnx') `
            -SeparateArgs '--threads 1' -Upload `
            -CodeFolder $script:code `
            -TrainingArguments '--epochs 1' -RunId 'entrypoint-test'

        $map = Join-Path $script:data 'render-label-map.json'
        $binding = (Get-Content $map -Raw | ConvertFrom-Json).binding
        $mapBytes = [IO.File]::ReadAllBytes($map)
        foreach ($folder in 'factory-data', 'factory-separated') {
            $record = Get-Content (
                Join-Path $script:data "$folder\render-binding.json"
            ) -Raw | ConvertFrom-Json
            $record.binding | Should -Be $binding
        }
        Test-Path (Join-Path $script:data 'raw\0000\0-8.wav') | Should -BeTrue

        & $entrypoint `
            -DataFolder $script:data -PresetRoot $script:presets `
            -AssetRoot $script:assets -ImplFolder $script:impl `
            -GeneratorArgs '--workers 1' -Separate `
            -SeparationModel (Join-Path $script:root 'models\stem model.onnx') `
            -SeparateArgs '--threads 1'

        [IO.File]::ReadAllBytes($map) | Should -Be $mapBytes
        Should -Invoke az -Times 6 -Exactly
    }

    It 'rejects unbound existing render shards' {
        foreach ($folder in 'factory-data', 'factory-separated') {
            $caseData = Join-Path $TestDrive "unbound $folder"
            $featureFolder = Join-Path $caseData $folder
            New-Item -ItemType Directory $featureFolder -Force | Out-Null
            Set-Content (Join-Path $featureFolder '0000.npz') 'existing shard'

            {
                & (Join-Path $PSScriptRoot 'render-local.ps1') `
                    -DataFolder $caseData -PresetRoot $script:presets `
                    -AssetRoot $script:assets -ImplFolder $script:impl
            } | Should -Throw '*no render binding*'
        }
    }

    It 'rejects a binding from a removed local map' {
        $caseData = Join-Path $TestDrive 'missing map'
        $featureFolder = Join-Path $caseData 'factory-data'
        New-Item -ItemType Directory $featureFolder -Force | Out-Null
        Set-Content (Join-Path $featureFolder '0000.npz') 'existing shard'
        Set-Content (Join-Path $featureFolder 'render-binding.json') `
            '{"binding":"old","map_sha256":"old"}'

        {
            & (Join-Path $PSScriptRoot 'render-local.ps1') `
                -DataFolder $caseData -PresetRoot $script:presets `
                -AssetRoot $script:assets -ImplFolder $script:impl
        } | Should -Throw '*no local render label map*'
    }

    It 'rejects stale raw clips before creating a map or running generation' {
        $caseData = Join-Path $TestDrive 'raw-only'
        $rawShard = Join-Path $caseData 'raw\0000'
        New-Item -ItemType Directory $rawShard -Force | Out-Null
        Set-Content (Join-Path $rawShard '0-8.wav') 'stale raw audio'
        $map = Join-Path $caseData 'render-label-map.json'

        {
            & (Join-Path $PSScriptRoot 'render-local.ps1') `
                -DataFolder $caseData -PresetRoot $script:presets `
                -AssetRoot $script:assets -ImplFolder $script:impl
        } | Should -Throw '*no local render label map*'

        Test-Path $map | Should -BeFalse
        Test-Path (Join-Path $caseData 'factory-data\render-binding.json') |
            Should -BeFalse
        Get-Content (Join-Path $rawShard '0-8.wav') |
            Should -Be 'stale raw audio'
    }
}
