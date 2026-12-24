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
"""Writes small copies of each shard with only the pooled features, for the local computer."""
import shutil, sys
from pathlib import Path
import numpy as np
source, target = Path(sys.argv[1]), Path(sys.argv[2])
target.mkdir(parents=True, exist_ok=True)
for path in sorted(source.glob("[0-9][0-9][0-9][0-9].npz")):
    out = target / path.name
    if out.exists() and out.stat().st_mtime >= path.stat().st_mtime:
        continue
    with np.load(path) as z:
        keep = {k: z[k] for k in z.files if k.startswith("pooled") or k == "features" and "pooled" not in z.files}
    np.savez(out, **keep)
for path in list(source.glob("[0-9][0-9][0-9][0-9].json")) + list(source.glob("*.jsonl")) + [source / "manifest.json", source / "skipped.json"]:
    if path.exists():
        shutil.copy2(path, target / path.name)
'@

Set-Content "$root\render-task.ps1" @'
$root = 'C:\prism'
$config = Get-Content "$root\render-config.json" -Raw | ConvertFrom-Json
$env:PRISM_PROBE = "$root\probe\solstice_prism_synth_probe.exe"
$env:PRISM_LAB_DIR = "$root\lab"
$env:AZCOPY_AUTO_LOGIN_TYPE = 'MSI'
$python = "$root\python\python.exe"
$log = "$root\render.log"
function Write-Log([string]$text) { Add-Content $log "$(Get-Date -Format s) $text" }

function Copy-Out([string]$source, [string]$target, [string]$pattern, [switch]$Recursive) {
    $flags = @('--overwrite', 'ifSourceNewer', '--include-pattern', $pattern, '--exclude-pattern', '*.tmp*',
        '--log-level', 'ERROR', '--output-level', 'quiet')
    if ($Recursive) { $flags += '--recursive' }
    & "$root\azcopy.exe" copy $source $target @flags
    if ($LASTEXITCODE) { Write-Log "upload failed: $source" }
}

# The full features go to the training account. The raw clips go there only when
# the GPU job separates them. Raw audio never comes to the local computer.
# While Python runs, only finished shard files go: an upload holds a file open,
# and Windows then stops Python from appending to errors.jsonl or replacing skipped.json.
function Send-Train([switch]$Final) {
    if (-not $config.train) { return }
    $pattern = if ($Final) { '*.npz;*.json;*.jsonl' } else { '0*.npz;0*.json;1*.npz;1*.json' }
    Copy-Out "$root\out\*" "$($config.train)/factory-data" $pattern
    if ($config.separateProcesses -gt 0) {
        if (Test-Path "$root\sep") { Copy-Out "$root\sep\*" "$($config.train)/factory-separated" $pattern }
    } elseif (Test-Path "$root\raw") {
        Copy-Out "$root\raw\*" "$($config.train)/raw" '*.wav' -Recursive
    }
}

function Get-Count([string]$folder) {
    @(Get-ChildItem $folder -Filter *.npz -ErrorAction SilentlyContinue | Where-Object Name -match '^\d{4}\.npz$').Count
}

# Runs one Python script over the shard range in several processes. A process
# that stops with an error starts again on its range, up to three times. Then
# one process runs once more for any shard that is still missing.
function Invoke-Shards([string]$name, [string[]]$arguments, [int]$parts, [int]$threads) {
    $start = $config.start; $end = $config.end
    $step = [math]::Ceiling(($end - $start) / $parts)
    Write-Log "$name shards $start..$($end - 1) in $parts processes"
    $jobs = @()
    for ($p = 0; $p -lt $parts; $p++) {
        $a = $start + $p * $step; $b = [math]::Min($end, $a + $step)
        if ($a -ge $b) { continue }
        $jobs += [pscustomobject]@{ part = $p; tries = 0; proc = $null
            args = @($arguments) + @('--shard-start', $a, '--shard-end', $b) + @(if ($threads) { '--workers', $threads }) }
    }
    $launch = {
        param($job)
        $job.tries++
        $job.proc = Start-Process $python -PassThru -WindowStyle Hidden `
            -RedirectStandardOutput "$root\$name-$($job.part)-$($job.tries).log" `
            -RedirectStandardError "$root\$name-$($job.part)-$($job.tries).err" -ArgumentList $job.args
    }
    foreach ($job in $jobs) {
        & $launch $job
        # The processes share manifest and skip files, so the first one writes them alone.
        Start-Sleep 5
    }
    while (@($jobs | Where-Object { -not $_.proc.HasExited }).Count) {
        Start-Sleep 600
        foreach ($job in $jobs | Where-Object { $_.proc.HasExited -and $_.proc.ExitCode -and $_.tries -lt 4 }) {
            Write-Log "$name part $($job.part) stopped with code $($job.proc.ExitCode); start again"
            & $launch $job
        }
        Send-Train
        Write-Log "$name running=$(@($jobs | Where-Object { -not $_.proc.HasExited }).Count) out=$(Get-Count "$root\out") sep=$(Get-Count "$root\sep")"
    }
    Write-Log "$name final pass"
    Start-Process $python -Wait -WindowStyle Hidden `
        -RedirectStandardOutput "$root\$name-final.log" -RedirectStandardError "$root\$name-final.err" `
        -ArgumentList (@($arguments) + @('--shard-start', $start, '--shard-end', $end) + @(if ($threads) { '--workers', $config.workers }))
}

$generate = @("$root\synthesis\factory_dataset.py", 'generate', '--output', "$root\out", '--seed', $config.seed) + @($config.generator)
Invoke-Shards 'render' $generate $config.processes ([math]::Max(1, [int]($config.workers / $config.processes)))
if ($config.separateProcesses -gt 0) {
    $separate = @("$root\synthesis\separate.py", '--input', "$root\out", '--raw', "$root\raw", '--output', "$root\sep",
        '--model', "$root\tools\htdemucs_6s_fp16weights.onnx", '--device', 'cpu') + @($config.separate)
    Invoke-Shards 'separate' $separate $config.separateProcesses 0
}
Send-Train -Final
& $python "$root\pooled.py" "$root\out" "$root\pooled\factory-data"
if (Test-Path "$root\sep") { & $python "$root\pooled.py" "$root\sep" "$root\pooled\factory-separated" }
Copy-Out "$root\pooled\*" "$($config.blob)/out" '*.npz;*.json;*.jsonl' -Recursive
Write-Log "done out=$(Get-Count "$root\out") sep=$(Get-Count "$root\sep")"
& "$root\azcopy.exe" copy $log "$($config.blob)/out/render-done.log" --log-level ERROR --output-level quiet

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
