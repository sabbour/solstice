# Runs on the render VM through az vm run-command as SYSTEM. render-vm.ps1 puts
# $Blob, $TrainUrl, $ShardStart, $ShardEnd, $Workers, $Processes, $Seed, and $GeneratorArgs in front of
# this script. A run command stops after 90 minutes, so this script writes
# C:\prism\render-task.ps1 and starts it as a scheduled task. The task also
# starts at boot, so it continues after a spot eviction and a VM start. The
# generator skips shards that are already complete.
$ErrorActionPreference = 'Stop'
$root = 'C:\prism'
# Extra generator flags, such as feature bands and hop, go to every process.
$extra = (-split $GeneratorArgs | Where-Object { $_ } | ForEach-Object { ", '$_'" }) -join ''
$task = @"
`$root = '$root'
`$env:PRISM_PROBE = "`$root\probe\solstice_prism_synth_probe.exe"
`$env:PRISM_LAB_DIR = "`$root\lab"
`$env:AZCOPY_AUTO_LOGIN_TYPE = 'MSI'
`$log = "`$root\render.log"
function Send-Out {
    & "`$root\azcopy.exe" copy "`$root\out\*" '$Blob/out' --overwrite ifSourceNewer ``
        --include-pattern '*.npz;*.json;*.jsonl' --exclude-pattern '*.tmp*' --log-level ERROR --output-level quiet
    if (`$LASTEXITCODE) { Add-Content `$log "`$(Get-Date -Format s) upload failed" }
    # The GPU job reads features and the raw separation clips from the training account.
    # The raw clips never come to the local computer.
    if ('$TrainUrl') {
        & "`$root\azcopy.exe" copy "`$root\out\*" '$TrainUrl' --recursive --overwrite ifSourceNewer ``
            --include-pattern '*.npz;*.json;*.jsonl;*.wav' --exclude-pattern '*.tmp*' --log-level ERROR --output-level quiet
        if (`$LASTEXITCODE) { Add-Content `$log "`$(Get-Date -Format s) training upload failed" }
    }
}
`$start = $ShardStart; `$end = $ShardEnd; `$parts = $Processes
`$step = [math]::Ceiling((`$end - `$start) / `$parts)
Add-Content `$log "`$(Get-Date -Format s) start shards `$start..`$(`$end - 1) in `$parts processes"
`$procs = for (`$p = 0; `$p -lt `$parts; `$p++) {
    `$a = `$start + `$p * `$step; `$b = [math]::Min(`$end, `$a + `$step)
    if (`$a -ge `$b) { continue }
    # The processes share manifest.json and skipped.json, so the first one writes them alone.
    if (`$p) { Start-Sleep 30 }
    Start-Process "`$root\python\python.exe" -PassThru -WindowStyle Hidden ``
        -RedirectStandardOutput "`$root\render-`$p.log" -RedirectStandardError "`$root\render-`$p.err" ``
        -ArgumentList "`$root\synthesis\factory_dataset.py", 'generate', '--output', "`$root\out", ``
        '--shard-start', `$a, '--shard-end', `$b, '--workers', $([math]::Max(1, [int]($Workers / $Processes))), '--seed', $Seed$extra
}
while (@(`$procs | Where-Object { -not `$_.HasExited }).Count) {
    Start-Sleep 600
    Send-Out
    `$done = @(Get-ChildItem "`$root\out" -Filter 0*.npz).Count
    Add-Content `$log "`$(Get-Date -Format s) shards=`$done running=`$(@(`$procs | Where-Object { -not `$_.HasExited }).Count)"
}
# One process renders any shard that a stopped process did not finish.
Add-Content `$log "`$(Get-Date -Format s) final pass"
Start-Process "`$root\python\python.exe" -Wait -WindowStyle Hidden ``
    -RedirectStandardOutput "`$root\render-final.log" -RedirectStandardError "`$root\render-final.err" ``
    -ArgumentList "`$root\synthesis\factory_dataset.py", 'generate', '--output', "`$root\out", ``
    '--shard-start', `$start, '--shard-end', `$end, '--workers', $Workers, '--seed', $Seed$extra
Send-Out
`$done = @(Get-ChildItem "`$root\out" -Filter 0*.npz).Count
Add-Content `$log "`$(Get-Date -Format s) done shards=`$done"
& "`$root\azcopy.exe" copy `$log '$Blob/out/render-done.log' --log-level ERROR --output-level quiet
# The VM deallocates itself, so it stops billing even when nobody is watching.
# Its identity has Virtual Machine Contributor on this VM only.
`$imds = @{ Metadata = 'true' }
`$vmId = Invoke-RestMethod -Headers `$imds -UseBasicParsing ``
    'http://169.254.169.254/metadata/instance/compute/resourceId?api-version=2021-02-01&format=text'
for (`$i = 0; `$i -lt 10; `$i++) {
    try {
        `$arm = (Invoke-RestMethod -Headers `$imds -UseBasicParsing ``
            'http://169.254.169.254/metadata/identity/oauth2/token?api-version=2018-02-01&resource=https://management.azure.com/').access_token
        Add-Content `$log "`$(Get-Date -Format s) deallocate"
        Invoke-RestMethod -Method Post -UseBasicParsing -Headers @{ Authorization = "Bearer `$arm" } ``
            "https://management.azure.com`$vmId/deallocate?api-version=2024-07-01"
        break
    } catch {
        Add-Content `$log "`$(Get-Date -Format s) deallocate failed: `$_"
        Start-Sleep 60
    }
}
"@
Set-Content "$root\render-task.ps1" $task
$action = New-ScheduledTaskAction -Execute 'powershell.exe' `
    -Argument "-NoProfile -ExecutionPolicy Bypass -File $root\render-task.ps1"
$settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit (New-TimeSpan -Days 2) -AllowStartIfOnBatteries
Register-ScheduledTask prism-render -Action $action -Trigger (New-ScheduledTaskTrigger -AtStartup) `
    -Settings $settings -User SYSTEM -RunLevel Highest -Force | Out-Null
Start-ScheduledTask prism-render
Start-Sleep 20
Get-ScheduledTask prism-render | Select-Object -ExpandProperty State
Get-Content "$root\render.log" -Tail 3 -ErrorAction SilentlyContinue
