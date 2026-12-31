<#
Runs the PRISM offline smoke test for spec acceptance 10.

Save a Hugging Face read token in Settings before the first run. The first run downloads HTDemucs and MuScriptor Large.
The script records the remote TCP addresses of the test process and its worker.
The second run copies only the models to a new cache and runs the same test in
Windows Sandbox with networking disabled. The sandbox run separates, analyzes, matches, and plays a local file again.

Build solstice_tests_prism_note_analysis_smoke first. The results stay in -RunFolder, outside Git.
#>
[CmdletBinding()]
param(
    [ValidateSet('x64-debug', 'x64-release')]
    [string] $Preset = 'x64-release',
    [string] $RunFolder = (Join-Path $env:USERPROFILE 'SolsticeLocal\prism-offline')
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$exe = Join-Path $root "build\$Preset\tests\app\solstice_tests_prism_note_analysis_smoke.exe"
if (-not (Test-Path $exe)) {
    throw "Build solstice_tests_prism_note_analysis_smoke for $Preset first: $exe"
}
$sandbox = Join-Path $env:SystemRoot 'System32\WindowsSandbox.exe'
if (-not (Test-Path $sandbox)) {
    throw 'Windows Sandbox is not installed. Turn on the Windows Sandbox feature.'
}
$filter = '-tc=*separates?*finds?notes*'

# Online run. The test downloads missing models to the model cache.
$modelCache = Join-Path $RunFolder 'model-cache'
New-Item -ItemType Directory -Force $modelCache | Out-Null
$env:SOLSTICE_PRISM_OFFLINE_CACHE = $modelCache
$onlineLog = Join-Path $RunFolder 'online.log'
$process = Start-Process $exe -ArgumentList $filter, '-d' -RedirectStandardOutput $onlineLog -PassThru -NoNewWindow
$remotes = @{}
while (-not $process.HasExited) {
    $owners = @($process.Id) + @(Get-CimInstance Win32_Process -Filter "ParentProcessId = $($process.Id)" |
        Select-Object -ExpandProperty ProcessId)
    Get-NetTCPConnection -OwningProcess $owners -ErrorAction SilentlyContinue |
        Where-Object RemoteAddress -notin '0.0.0.0', '::', '127.0.0.1', '::1' |
        ForEach-Object { $remotes["$($_.RemoteAddress):$($_.RemotePort)"] = $true }
    Start-Sleep -Milliseconds 50
}
$process.WaitForExit()
if ($process.ExitCode -ne 0) {
    throw "The online run failed. Read $onlineLog."
}
Write-Host 'Online run passed. Remote TCP addresses of the test process:'
foreach ($remote in $remotes.Keys) {
    $address = $remote.Substring(0, $remote.LastIndexOf(':'))
    $name = try { [Net.Dns]::GetHostEntry($address).HostName } catch { '?' }
    Write-Host "  $remote $name"
}

# Offline run in Windows Sandbox with a new cache that holds only the models.
$offline = Join-Path $RunFolder 'offline'
Remove-Item $offline -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force (Join-Path $offline 'cache') | Out-Null
Copy-Item (Join-Path $modelCache 'models') (Join-Path $offline 'cache\models') -Recurse
$sandboxExe = Join-Path $root "build\$Preset\tests\app\solstice_tests_prism_note_analysis_smoke.exe"
@"
@echo off
curl.exe -sS -m 10 -o NUL https://huggingface.co > C:\run\network.txt 2>&1
echo curl exit %ERRORLEVEL% >> C:\run\network.txt
set SOLSTICE_PRISM_OFFLINE_CACHE=C:\run\cache
"$sandboxExe" $filter -d > C:\run\offline.log 2>&1
echo %ERRORLEVEL% > C:\run\exit.txt
shutdown /s /t 5
"@ | Set-Content (Join-Path $offline 'go.cmd') -Encoding ascii
@"
<Configuration>
  <MemoryInMB>24576</MemoryInMB>
  <Networking>Disable</Networking>
  <vGPU>Disable</vGPU>
  <MappedFolders>
    <MappedFolder><HostFolder>$root</HostFolder><SandboxFolder>$root</SandboxFolder><ReadOnly>true</ReadOnly></MappedFolder>
    <MappedFolder><HostFolder>$offline</HostFolder><SandboxFolder>C:\run</SandboxFolder><ReadOnly>false</ReadOnly></MappedFolder>
  </MappedFolders>
  <LogonCommand><Command>C:\run\go.cmd</Command></LogonCommand>
</Configuration>
"@ | Set-Content (Join-Path $offline 'offline.wsb')
Start-Process (Join-Path $offline 'offline.wsb')
$exitFile = Join-Path $offline 'exit.txt'
$deadline = (Get-Date).AddMinutes(15)
while (-not (Test-Path $exitFile) -and (Get-Date) -lt $deadline) {
    Start-Sleep -Seconds 5
}
if (-not (Test-Path $exitFile)) {
    throw "The sandbox run did not finish in 15 minutes. Read $offline."
}
Get-Content (Join-Path $offline 'network.txt')
if ((Get-Content $exitFile).Trim() -ne '0') {
    throw "The offline run failed. Read $(Join-Path $offline 'offline.log')."
}
Write-Host 'Offline run passed in Windows Sandbox with networking disabled.'
