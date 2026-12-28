# Runs on the render VM through az vm run-command as SYSTEM. render-vm.ps1 puts
# $Blob, $TrainUrl, $ShardStart, $ShardEnd, $Workers, $Processes, $Seed,
# $GeneratorArgs, $SeparateProcesses, and $SeparateArgs in front of this script.
# A run command stops after 90 minutes, so this script writes the settings to
# C:\prism\render-config.json and starts C:\prism\render-task.ps1 as a
# scheduled task. The task also starts at boot, so it continues after a spot
# eviction and a VM start. The generator and the separator skip shards that are
# already complete. At the end the task uploads the results and deallocates the VM.
$ErrorActionPreference = 'Stop'
$root = 'C:\prism'
@{
    blob = $Blob; train = $TrainUrl; start = [int]$ShardStart; end = [int]$ShardEnd
    workers = [int]$Workers; processes = [int]$Processes; seed = [int]$Seed
    generator = @(-split $GeneratorArgs | Where-Object { $_ })
    separateProcesses = [int]$SeparateProcesses; separate = @(-split $SeparateArgs | Where-Object { $_ })
} | ConvertTo-Json | Set-Content "$root\render-config.json"

Set-Content "$root\pooled.py" @'
"""Writes transfer shards with pooled features and training metadata."""
import hashlib, json, sys
from pathlib import Path
import numpy as np
source, target = Path(sys.argv[1]), Path(sys.argv[2])
target.mkdir(parents=True, exist_ok=True)

def write_json(path, value):
    path.write_text(json.dumps(value))

def transfer_row(row):
    row = {key: value for key, value in row.items()
           if key not in ("audio_sha256", "original_sha256", "preset_name", "replayed")}
    if row.get("asset"):
        slot, kind, ident = row["asset"][:3]
        row["asset"] = [slot, kind, hashlib.sha256(ident.encode()).hexdigest()]
    return row

def transfer_manifest(value):
    allowed = ("version", "seed", "shard_size", "frames", "rate", "bands",
               "feature_frames", "feature_hop", "feature_window", "pooled_bands",
               "pooled_hop", "pooled_window", "controls", "categorical", "count",
               "separation_fraction", "dense_fraction", "splits", "class_count",
               "duplicate_names")
    return {key: value[key] for key in allowed if key in value}

for path in sorted(source.glob("[0-9][0-9][0-9][0-9].npz")):
    out = target / path.name
    if out.exists() and out.stat().st_mtime >= path.stat().st_mtime:
        continue
    with np.load(path) as z:
        keep = {k: z[k] for k in z.files if k.startswith("pooled") or k == "features" and "pooled" not in z.files}
    np.savez(out, **keep)
for path in sorted(source.glob("[0-9][0-9][0-9][0-9].json")):
    write_json(target / path.name, [transfer_row(row) for row in json.loads(path.read_text())])
manifest = source / "manifest.json"
if manifest.exists():
    write_json(target / manifest.name, transfer_manifest(json.loads(manifest.read_text())))
skipped = source / "skipped.json"
if skipped.exists():
    source_value = json.loads(skipped.read_text())
    presets = [{key: row[key] for key in ("preset", "reason") if key in row}
               for row in source_value.get("presets", [])]
    write_json(target / skipped.name, dict(count=len(presets), presets=presets))
for path in sorted(source.glob("*.jsonl")):
    allowed = ("preset", "variant", "reason", "error")
    rows = []
    for line in path.read_text().splitlines():
        if line:
            row = json.loads(line)
            rows.append({key: row[key] for key in allowed if key in row})
    (target / path.name).write_text("".join(json.dumps(row) + "\n" for row in rows))
'@

Set-Content "$root\render-task.ps1" @'
$root = 'C:\prism'
$config = Get-Content "$root\render-config.json" -Raw | ConvertFrom-Json
$ErrorActionPreference = 'Stop'
Remove-Item "$root\pooled" -Recurse -Force -ErrorAction SilentlyContinue
$env:PRISM_PROBE = "$root\probe\solstice_prism_synth_probe.exe"
$env:PRISM_LAB_DIR = "$root\lab"
$env:AZCOPY_AUTO_LOGIN_TYPE = 'MSI'
$python = "$root\python\python.exe"
$log = "$root\render.log"
function Write-Log([string]$text) { Add-Content $log "$(Get-Date -Format s) $text" }

function Invoke-AzCopy([string]$source, [string]$target, [string[]]$flags) {
    & "$root\azcopy.exe" copy $source $target @flags | Out-Null
    return $LASTEXITCODE
}

function Copy-Out([string]$source, [string]$target, [string]$pattern, [switch]$Recursive, [switch]$Required) {
    $flags = @('--overwrite', 'ifSourceNewer', '--include-pattern', $pattern, '--exclude-pattern', '*.tmp*',
        '--log-level', 'ERROR', '--output-level', 'quiet')
    if ($Recursive) { $flags += '--recursive' }
    if (Invoke-AzCopy $source $target $flags) {
        $message = "upload failed: $source"
        Write-Log $message
        if ($Required) { throw $message }
    }
}

# Only pooled features and labels go to the training account. Raw audio stays
# on the VM and never reaches cloud storage.
# While Python runs, only finished shard files go: an upload holds a file open,
# and Windows then stops Python from appending to errors.jsonl or replacing skipped.json.
function Pool-Features([switch]$Final) {
    if ($Final -and $config.separateProcesses -gt 0 -and -not (Test-Path "$root\sep")) {
        throw 'Missing separated feature folder.'
    }
    & $python "$root\pooled.py" "$root\out" "$root\pooled\factory-data"
    if ($LASTEXITCODE) { throw 'Could not pool factory features.' }
    if (Test-Path "$root\sep") {
        & $python "$root\pooled.py" "$root\sep" "$root\pooled\factory-separated"
        if ($LASTEXITCODE) { throw 'Could not pool separated features.' }
    }
}

function Send-Train([switch]$Final) {
    if (-not $config.train -and -not $Final) { return }
    Pool-Features -Final:$Final
    if (-not $config.train) { return }
    $pattern = if ($Final) { '*.npz;*.json;*.jsonl' } else { '0*.npz;0*.json;1*.npz;1*.json' }
    Copy-Out "$root\pooled\factory-data\*" "$($config.train)/factory-data" $pattern -Required:$Final
    if ($config.separateProcesses -gt 0) {
        if (Test-Path "$root\pooled\factory-separated") {
            Copy-Out "$root\pooled\factory-separated\*" "$($config.train)/factory-separated" $pattern -Required:$Final
        }
    }
}

function Get-Count([string]$folder) {
    @(Get-ChildItem $folder -Filter *.npz -ErrorAction SilentlyContinue | Where-Object Name -match '^\d{4}\.npz$').Count
}

# Runs one Python script per shard, with up to $parts processes at a time. Each
# process takes the next shard from a queue, so no process waits at the end with
# a long range. A shard whose output is missing after its process ends goes back
# in the queue, up to three times. The scripts skip shards that are complete.
function Invoke-Shards([string]$name, [string[]]$arguments, [string]$output, [int]$parts, [int]$threads) {
    $queue = [System.Collections.Generic.Queue[int]]::new()
    $tries = @{}
    $failed = @{}
    for ($s = $config.start; $s -lt $config.end; $s++) { $queue.Enqueue($s); $tries[$s] = 0 }
    Write-Log "$name shards $($config.start)..$($config.end - 1) with $parts processes"
    $running = @{}
    $last = Get-Date
    while ($queue.Count -or $running.Count) {
        foreach ($shard in @($running.Keys)) {
            if (-not $running[$shard].HasExited) { continue }
            $running.Remove($shard)
            if (Test-Path ("$output\{0:D4}.npz" -f $shard)) { continue }
            if ($tries[$shard] -lt 4) {
                $queue.Enqueue($shard)
            } else {
                $failed[$shard] = $true
                Write-Log "$name shard $shard failed after $($tries[$shard]) attempts"
            }
        }
        while ($queue.Count -and $running.Count -lt $parts) {
            $shard = $queue.Dequeue()
            $tries[$shard]++
            $running[$shard] = Start-Process $python -PassThru -WindowStyle Hidden `
                -RedirectStandardOutput ("$root\$name-{0:D4}-$($tries[$shard]).log" -f $shard) `
                -RedirectStandardError ("$root\$name-{0:D4}-$($tries[$shard]).err" -f $shard) `
                -ArgumentList (@($arguments) + @('--shard-start', $shard, '--shard-end', ($shard + 1)) + @(if ($threads) { '--workers', $threads }))
            # The processes share manifest and skip files, so they do not start at the same moment.
            Start-Sleep 2
        }
        Start-Sleep 15
        if (((Get-Date) - $last).TotalMinutes -ge 10) {
            Send-Train
            Write-Log "$name running=$($running.Count) queued=$($queue.Count) out=$(Get-Count "$root\out") sep=$(Get-Count "$root\sep")"
            $last = Get-Date
        }
    }
    if ($failed.Count) {
        throw "$name failed for shards $((@($failed.Keys) | Sort-Object) -join ',') after four attempts"
    }
}

$generate = @("$root\synthesis\factory_dataset.py", 'generate', '--output', "$root\out", '--seed', $config.seed) + @($config.generator)
Invoke-Shards 'render' $generate "$root\out" $config.processes ([math]::Max(1, [int]($config.workers / $config.processes)))
if ($config.separateProcesses -gt 0) {
    $separate = @("$root\synthesis\separate.py", '--input', "$root\out", '--raw', "$root\raw", '--output', "$root\sep",
        '--model', "$root\tools\htdemucs_6s_fp16weights.onnx", '--device', 'cpu') + @($config.separate)
    Invoke-Shards 'separate' $separate "$root\sep" $config.separateProcesses 0
}
Send-Train -Final
Copy-Out "$root\pooled\*" "$($config.blob)/out" '*.npz;*.json;*.jsonl' -Recursive -Required
$done = "$root\render-done.log"
@((Get-Content $log) + "done out=$(Get-Count "$root\out") sep=$(Get-Count "$root\sep")") |
    Set-Content $done
Copy-Out $done "$($config.blob)/out/render-done.log" '*' -Required
Write-Log "done out=$(Get-Count "$root\out") sep=$(Get-Count "$root\sep")"

# The VM deallocates itself, so it stops billing even when nobody is watching.
# Its identity has Virtual Machine Contributor on this VM only.
$imds = @{ Metadata = 'true' }
$vmId = Invoke-RestMethod -Headers $imds -UseBasicParsing `
    'http://169.254.169.254/metadata/instance/compute/resourceId?api-version=2021-02-01&format=text'
for ($i = 0; $i -lt 10; $i++) {
    try {
        $arm = (Invoke-RestMethod -Headers $imds -UseBasicParsing `
            'http://169.254.169.254/metadata/identity/oauth2/token?api-version=2018-02-01&resource=https://management.azure.com/').access_token
        Write-Log 'deallocate'
        Invoke-RestMethod -Method Post -UseBasicParsing -Headers @{ Authorization = "Bearer $arm" } `
            "https://management.azure.com$vmId/deallocate?api-version=2024-07-01"
        break
    } catch {
        Write-Log "deallocate failed: $_"
        Start-Sleep 60
    }
}
'@

$action = New-ScheduledTaskAction -Execute 'powershell.exe' `
    -Argument "-NoProfile -ExecutionPolicy Bypass -File $root\render-task.ps1"
$settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit (New-TimeSpan -Days 2) -AllowStartIfOnBatteries
Register-ScheduledTask prism-render -Action $action -Trigger (New-ScheduledTaskTrigger -AtStartup) `
    -Settings $settings -User SYSTEM -RunLevel Highest -Force | Out-Null
Start-ScheduledTask prism-render
Start-Sleep 20
Get-ScheduledTask prism-render | Select-Object -ExpandProperty State
Get-Content "$root\render.log" -Tail 3 -ErrorAction SilentlyContinue
