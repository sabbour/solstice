# Runs on the render VM through az vm run-command as SYSTEM. render-vm.ps1 puts
# $Blob, $TrainUrl, $ShardStart, $ShardEnd, $Workers, $Processes, $Seed,
# $GeneratorArgs, $SeparateProcesses, $SeparateArgs, $Binding, $PresetRoots,
# and $AssetRoot in front of this script.
# A run command stops after 90 minutes, so this script writes the settings to
# C:\prism\render-config.json and starts C:\prism\render-task.ps1 as a
# scheduled task. The task also starts at boot, so it continues after a spot
# eviction and a VM start. The generator and the separator skip shards that are
# already complete. At the end the task uploads the results and deallocates the VM.
$ErrorActionPreference = 'Stop'
$root = 'C:\prism'
$generatorArguments = @([regex]::Matches($GeneratorArgs, '(?:[^\s"'']+|"[^"]*"|''[^'']*'')+') |
    ForEach-Object { $_.Value.Trim('"', "'") })
@{
    blob = $Blob; train = $TrainUrl; start = [int]$ShardStart; end = [int]$ShardEnd
    workers = [int]$Workers; processes = [int]$Processes; seed = [int]$Seed
    generator = $generatorArguments
    separateProcesses = [int]$SeparateProcesses; separate = @(-split $SeparateArgs | Where-Object { $_ })
    binding = $Binding; presetRoots = @($PresetRoots -split ';'); assetRoot = $AssetRoot
} | ConvertTo-Json | Set-Content "$root\render-config.json"

Set-Content "$root\render-task.ps1" @'
$root = 'C:\prism'
$config = Get-Content "$root\render-config.json" -Raw | ConvertFrom-Json
$ErrorActionPreference = 'Stop'
Remove-Item "$root\transfer" -Recurse -Force -ErrorAction SilentlyContinue
$rootFlags = @()
foreach ($path in $config.presetRoots) { $rootFlags += @('--preset-root', $path) }
& "$root\python\python.exe" "$root\tools\local_label_map.py" snapshot `
    --output "$root\render-label-map.current.json" --binding $config.binding `
    @rootFlags --asset-root $config.assetRoot
if ($LASTEXITCODE) { throw 'Could not inspect the VM render label map.' }
if (Test-Path "$root\out\render-binding.json") {
    & "$root\python\python.exe" "$root\tools\local_label_map.py" validate-record `
        --map "$root\render-label-map.current.json" --output "$root\out"
    if ($LASTEXITCODE) { throw 'The resumed factory data no longer matches its render map.' }
} else {
    Move-Item "$root\render-label-map.current.json" "$root\render-label-map.json"
    & "$root\python\python.exe" "$root\tools\local_label_map.py" record `
        --map "$root\render-label-map.json" --output "$root\out"
    if ($LASTEXITCODE) { throw 'Could not record the VM render label map.' }
}
Move-Item "$root\render-label-map.current.json" "$root\render-label-map.json" -Force -ErrorAction SilentlyContinue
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

# Only fine features and labels go to the training account. Raw audio stays
# on the VM and never reaches cloud storage.
# While Python runs, only finished shard files go: an upload holds a file open,
# and Windows then stops Python from appending to errors.jsonl or replacing skipped.json.
function Sanitize-Features([switch]$Final) {
    if ($Final -and $config.separateProcesses -gt 0 -and -not (Test-Path "$root\sep")) {
        throw 'Missing separated feature folder.'
    }
    $manifest = "$root\out\manifest.json"
    if (-not (Test-Path $manifest) -and -not $Final) {
        return
    } elseif (-not (Test-Path $manifest)) {
        throw 'Missing factory manifest.'
    }
    $target = "$root\transfer\factory-data"
    Remove-Item $target -Recurse -Force -ErrorAction SilentlyContinue
    & $python "$root\tools\sanitize_dataset.py" --source "$root\out" --target $target `
        --map "$root\render-label-map.json" --binding $config.binding
    if ($LASTEXITCODE) { throw 'Could not sanitize factory features.' }
    if (Test-Path "$root\sep") {
        if (Test-Path "$root\sep\render-binding.json") {
            & $python "$root\tools\local_label_map.py" validate-record `
                --map "$root\render-label-map.json" --output "$root\sep"
        } else {
            & $python "$root\tools\local_label_map.py" record `
                --map "$root\render-label-map.json" --output "$root\sep"
        }
        if ($LASTEXITCODE) { throw 'The separated data render map is invalid.' }
        $separated = "$root\transfer\factory-separated"
        Remove-Item $separated -Recurse -Force -ErrorAction SilentlyContinue
        & $python "$root\tools\sanitize_dataset.py" --source "$root\sep" --target $separated `
            --manifest "$root\out\manifest.json" --map "$root\render-label-map.json" `
            --binding $config.binding
        if ($LASTEXITCODE) { throw 'Could not sanitize separated features.' }
    }
}

function Send-Train([switch]$Final) {
    if (-not $config.train -and -not $Final) { return }
    Sanitize-Features -Final:$Final
    if (-not (Test-Path "$root\transfer\factory-data\privacy.json")) { return }
    if (-not $config.train) { return }
    $pattern = if ($Final) { '*.npz;*.json;*.jsonl' } else { '0*.npz;0*.json;1*.npz;1*.json' }
    Copy-Out "$root\transfer\factory-data\*" "$($config.train)/factory-data" $pattern -Required:$Final
    if ($config.separateProcesses -gt 0) {
        if (Test-Path "$root\transfer\factory-separated") {
            Copy-Out "$root\transfer\factory-separated\*" "$($config.train)/factory-separated" $pattern -Required:$Final
        }
    }
}

function Get-Count([string]$folder) {
    @(Get-ChildItem $folder -Filter *.npz -ErrorAction SilentlyContinue | Where-Object Name -match '^\d{4}\.npz$').Count
}

function Test-RenderShardComplete([string]$output, [int]$shard) {
    $prefix = Join-Path $output ("{0:D4}" -f $shard)
    if (-not (Test-Path "$prefix.complete.json") -or
            -not (Test-Path "$prefix.npz") -or
            -not (Test-Path "$prefix.json")) { return $false }
    try {
        $marker = Get-Content "$prefix.complete.json" -Raw | ConvertFrom-Json
        $rows = Get-Content "$prefix.json" -Raw | ConvertFrom-Json
        $firstPreset = $shard * 10
        if (-not $marker.version -or $marker.clips -ne $rows.Count) { return $false }
        $manifest = Get-Content (Join-Path $output 'manifest.json') -Raw | ConvertFrom-Json
        $expectedCount = [math]::Min(10, [int]$manifest.count - ($shard * 10))
        if ($expectedCount -le 0 -or @($marker.presets).Count -ne $expectedCount) { return $false }
        if ($marker.version -ne $manifest.version) { return $false }
        $expected = @($firstPreset..($firstPreset + $expectedCount - 1))
        $actual = @($marker.presets)
        for ($index = 0; $index -lt $expected.Count; $index++) {
            if ([int]$actual[$index] -ne [int]$expected[$index]) { return $false }
        }
        return $true
    } catch {
        return $false
    }
}

function Test-SeparateShardComplete([string]$output, [int]$shard) {
    $prefix = Join-Path $output ("{0:D4}" -f $shard)
    if (-not (Test-Path "$prefix.npz") -or -not (Test-Path "$prefix.json")) {
        return $false
    }
    try {
        $rows = Get-Content "$prefix.json" -Raw | ConvertFrom-Json
        & $python -c `
            "import numpy as np; z=np.load(r'$prefix.npz'); assert len(z['features']) == len(z['grids']) == $($rows.Count) > 0" `
            2>$null | Out-Null
        return -not $LASTEXITCODE
    } catch {
        return $false
    }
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
            $complete = if ($name -eq 'separate') {
                Test-SeparateShardComplete $output $shard
            } else {
                Test-RenderShardComplete $output $shard
            }
            if ($complete) { continue }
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
Copy-Out "$root\transfer\*" "$($config.blob)/out" '*.npz;*.json;*.jsonl' -Recursive -Required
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
