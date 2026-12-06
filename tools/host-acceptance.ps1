[CmdletBinding()]
param(
    [ValidateSet('x64-debug', 'x64-release')]
    [string] $Preset = 'x64-debug',

    [ValidateSet('pass', 'fail')]
    [string] $Equator2Result,

    [ValidateSet('pass', 'fail')]
    [string] $StudioPlayerResult,

    [switch] $NonInteractive
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$reportDirectory = Join-Path $root "build\$Preset\host-acceptance"
$reportPath = Join-Path $reportDirectory 'report.json'
$logPath = Join-Path $reportDirectory 'ctest.log'
$junitPath = Join-Path $reportDirectory 'ctest-junit.xml'
$evidencePath = Join-Path $reportDirectory 'host-vst3.json'
New-Item -ItemType Directory -Force -Path $reportDirectory | Out-Null
Remove-Item -LiteralPath $reportPath, $logPath, $junitPath, $evidencePath `
    -Force -ErrorAction SilentlyContinue

$report = [ordered]@{
    status = 'incomplete'
    date = (Get-Date).ToUniversalTime().ToString('o')
    gitCommit = $null
    workingTree = [ordered]@{
        before = @()
        after = @()
        clean = $false
    }
    appVersion = $null
    preset = $Preset
    architecture = 'x64'
    hostVersions = [ordered]@{}
    prerequisites = @()
    build = [ordered]@{
        result = 'incomplete'
        exitCode = $null
    }
    tests = @()
    testRun = [ordered]@{
        exitCode = $null
        result = 'incomplete'
        log = [System.IO.Path]::GetFullPath($logPath)
        junit = [System.IO.Path]::GetFullPath($junitPath)
        scalarEvidence = [System.IO.Path]::GetFullPath($evidencePath)
    }
    desktopApps = @(
        [ordered]@{
            name = 'Equator2'
            result = 'incomplete'
            checks = @(
                'The app loads and plays the edited preset.'
                'The app saves every owned value.'
                'The app keeps every required opaque section.'
            )
        },
        [ordered]@{
            name = 'Patched ROLI Studio Player'
            result = 'incomplete'
            checks = @(
                'The app lists the edited preset.'
                'The app loads the edited preset.'
                'The app plays the edited preset.'
            )
        }
    )
    measurements = @()
    errors = @()
}

function Save-Report {
    $report | ConvertTo-Json -Depth 8 |
        Set-Content -LiteralPath $reportPath -Encoding UTF8
}

function Add-Error([string] $Message) {
    $report.errors += $Message
}

function Get-TrackedStatus {
    $status = & git -C $root status --porcelain=v1 --untracked-files=no
    if ($LASTEXITCODE -ne 0) {
        throw 'Solstice could not read the tracked working tree status.'
    }
    return @($status | Where-Object { $_ })
}

function Get-FileState(
    [string] $Name,
    [string] $Path,
    [string] $ExpectedHash,
    [string] $ExpectedVersion)
{
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return [ordered]@{
            name = $Name
            path = $Path
            result = 'missing'
            sha256 = $null
            expectedSha256 = $ExpectedHash
            expectedVersion = $ExpectedVersion
            version = $null
        }
    }

    $item = Get-Item -LiteralPath $Path
    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
    $version = $item.VersionInfo.ProductVersion
    if (-not $version) {
        $version = $item.VersionInfo.FileVersion
    }
    $result = if (
        ($ExpectedHash -and $hash -ne $ExpectedHash) -or
        ($ExpectedVersion -and -not $version.StartsWith($ExpectedVersion))
    ) {
        'unsupported'
    } else {
        'pass'
    }
    return [ordered]@{
        name = $Name
        path = $Path
        result = $result
        sha256 = $hash
        expectedSha256 = $ExpectedHash
        expectedVersion = $ExpectedVersion
        version = $version
    }
}

function Wait-ForHostCapacity {
    while ($true) {
        $probe = Get-Process -Name 'solstice-vst3-probe' -ErrorAction SilentlyContinue
        $memory = Get-CimInstance -ClassName Win32_OperatingSystem
        $usedPercent = 100.0 * (
            1.0 - ([double]$memory.FreePhysicalMemory /
                   [double]$memory.TotalVisibleMemorySize))

        if (-not $probe -and $usedPercent -le 85.0) {
            return
        }

        Write-Output 'Host acceptance is waiting for the VST3 probe and available memory.'
        Start-Sleep -Seconds 120
    }
}

function Read-DesktopResult([string] $Name, [string] $Existing) {
    if ($Existing) {
        return $Existing
    }
    if ($NonInteractive) {
        return 'incomplete'
    }
    if ($Name -eq 'Equator2') {
        Write-Output 'Equator2: load and play the edited preset. Save it. Make sure that every owned value and opaque section stays intact.'
    } else {
        Write-Output 'Patched ROLI Studio Player: list, load, and play the edited preset.'
    }
    return (Read-Host "$Name result: pass or fail").Trim().ToLowerInvariant()
}

function Invoke-HostAcceptance {
    Save-Report
    try {
    Push-Location $root
    try {
        $report.gitCommit = (& git rev-parse HEAD).Trim()
        $report.appVersion = (Get-Content -Raw (Join-Path $root 'package.json') |
            ConvertFrom-Json).version
        $report.workingTree.before = @(Get-TrackedStatus)

        if ($report.workingTree.before.Count -ne 0) {
            $report.status = 'fail'
            Add-Error 'The tracked working tree is not clean.'
            return
        }

        $exePath = Join-Path ${env:ProgramFiles} 'ROLI\ROLI Studio Player\ROLI Studio Player.exe'
        $vst3BinaryPath = Join-Path ${env:ProgramFiles} 'Common Files\VST3\ROLI Studio Player.vst3\Contents\x86_64-win\ROLI Studio Player.vst3'
        $equator2ExePath = Join-Path ${env:ProgramFiles} 'ROLI\Equator2\Equator2.exe'
        $equator2Vst3Path = Join-Path ${env:ProgramFiles} 'Common Files\VST3\Equator2.vst3'

        $report.prerequisites = @(
            Get-FileState 'ROLI Studio Player 1.4.1 (EXE)' $exePath '3A79708CFA8F44FA8F12C2C3E081FB32A6C58660DC307F059A1B515E5CDBA928' '1.4.1'
            Get-FileState 'ROLI Studio Player 1.4.1 (VST3)' $vst3BinaryPath '3A8E62F879649039870902CAB4196ACC39F0C61A7E8E86F066C51AF6111B7EA5' '1.4.1'
            Get-FileState 'ROLI Studio Player original EXE backup' "$exePath.before-equator2-presets.bak" 'E777EE1565C54781D2AD234942171CB31A6BE868E8205290AABF10336318F0C5' $null
            Get-FileState 'ROLI Studio Player original VST3 backup' "$vst3BinaryPath.before-equator2-presets.bak" '6F380C1D473B4AF8007F13CF380DAD5B190896390B06E0DE985FEFAC2C95917A' $null
            Get-FileState 'Equator2 2.0.11 (EXE)' $equator2ExePath $null '2.0.11'
            Get-FileState 'Equator2 2.0.11 (VST3)' $equator2Vst3Path $null '2.0.11'
        )

        foreach ($item in $report.prerequisites) {
            if ($item.version) {
                $report.hostVersions[$item.name] = $item.version
            }
            if ($item.result -ne 'pass') {
                Add-Error "$($item.name): $($item.result)."
            }
        }

        if (@($report.prerequisites | Where-Object { $_.result -ne 'pass' }).Count -ne 0) {
            return
        }

        try {
            & (Join-Path $root 'tools\dev.ps1') configure -Preset $Preset
            & (Join-Path $root 'tools\dev.ps1') build -Preset $Preset
            $report.build.exitCode = $LASTEXITCODE
            $report.build.result = 'pass'
        } catch {
            $report.build.exitCode = $LASTEXITCODE
            $report.build.result = 'fail'
            Add-Error $_.Exception.Message
        }
        if ($report.build.result -ne 'pass') {
            $report.status = 'fail'
            return
        }

        $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
        $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        $ctest = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
        if (-not (Test-Path -LiteralPath $ctest)) {
            Add-Error 'CTest was not found in the Visual Studio installation.'
            return
        }

        Wait-ForHostCapacity
        $oldRealHost = $env:SOLSTICE_REAL_HOST
        $oldEvidenceOutput = $env:SOLSTICE_HOST_EVIDENCE_OUTPUT
        try {
            $env:SOLSTICE_REAL_HOST = '1'
            $env:SOLSTICE_HOST_EVIDENCE_OUTPUT = [System.IO.Path]::GetFullPath($evidencePath)
            $testOutput = & $ctest --test-dir (Join-Path $root "build\$Preset") `
                -L '^realhost$' --no-tests=error `
                --output-junit $junitPath --output-on-failure 2>&1
            $testExitCode = $LASTEXITCODE
        }
        finally {
            $env:SOLSTICE_REAL_HOST = $oldRealHost
            $env:SOLSTICE_HOST_EVIDENCE_OUTPUT = $oldEvidenceOutput
        }

        $testOutput | ForEach-Object { $_.ToString() } |
            Set-Content -LiteralPath $logPath -Encoding UTF8
        $testOutput | ForEach-Object { Write-Output $_ }
        $report.testRun.exitCode = $testExitCode

        if (Test-Path -LiteralPath $junitPath) {
            try {
                $junit = [xml](Get-Content -Raw -LiteralPath $junitPath)
                foreach ($case in $junit.SelectNodes('//testcase')) {
                    $result = 'pass'
                    if ($case.SelectSingleNode('failure') -or $case.SelectSingleNode('error')) {
                        $result = 'fail'
                    } elseif (
                        $case.SelectSingleNode('skipped') -or
                        $case.status -in @('notrun', 'skip', 'skipped')
                    ) {
                        $result = 'skip'
                    }
                    $report.tests += [ordered]@{
                        name = $case.name
                        result = $result
                        timeSeconds = $case.time
                        details = @(
                            $case.SelectNodes('failure | error | skipped') |
                                ForEach-Object { $_.InnerText.Trim() } |
                                Where-Object { $_ }
                        )
                    }
                }
            } catch {
                Add-Error 'Solstice could not read the CTest JUnit report.'
            }
        }

        $failedTests = @($report.tests | Where-Object { $_.result -eq 'fail' }).Count
        $skippedTests = @($report.tests | Where-Object { $_.result -eq 'skip' }).Count
        $report.testRun.result = if ($testExitCode -ne 0 -or $failedTests -ne 0) {
            'fail'
        } elseif (
            $report.tests.Count -ne 2 -or
            $skippedTests -ne 0
        ) {
            'incomplete'
        } else {
            'pass'
        }
        if (-not (Test-Path -LiteralPath $evidencePath -PathType Leaf)) {
            Add-Error 'The scalar host evidence file is missing.'
            $report.testRun.result = 'incomplete'
        }

        if (Test-Path -LiteralPath $logPath) {
            $report.measurements = @(
                Get-Content -LiteralPath $logPath |
                    Where-Object { $_ -match 'RMS=|RMS init=|MPE bend|Close release' }
            )
        }

        if ($report.testRun.result -eq 'fail') {
            $report.status = 'fail'
            Add-Error 'A real-host test failed.'
            return
        }
        if ($report.testRun.result -eq 'incomplete') {
            return
        }

        $equator2 = Read-DesktopResult 'Equator2' $Equator2Result
        $studioPlayer = Read-DesktopResult 'Patched ROLI Studio Player' $StudioPlayerResult
        $report.desktopApps[0].result = if ($equator2 -in @('pass', 'fail')) { $equator2 } else { 'incomplete' }
        $report.desktopApps[1].result = if ($studioPlayer -in @('pass', 'fail')) { $studioPlayer } else { 'incomplete' }

        if ($equator2 -eq 'fail' -or $studioPlayer -eq 'fail') {
            $report.status = 'fail'
            Add-Error 'A desktop app check failed.'
        } elseif ($equator2 -ne 'pass' -or $studioPlayer -ne 'pass') {
            Add-Error 'A desktop app result is not recorded.'
        } else {
            $report.status = 'pass'
        }
    } finally {
        $report.workingTree.after = @(Get-TrackedStatus)
        $report.workingTree.clean =
            $report.workingTree.before.Count -eq 0 -and
            $report.workingTree.after.Count -eq 0
        if ($report.workingTree.after.Count -ne 0) {
            $report.status = 'fail'
            Add-Error 'Acceptance changed a tracked file.'
        }
        Save-Report
        Pop-Location
    }
    } catch {
        $report.status = 'fail'
        Add-Error $_.Exception.Message
        Save-Report
    }
}

Invoke-HostAcceptance
Write-Output "Host acceptance: $($report.status)"
Write-Output "Report: $reportPath"
if ($report.status -eq 'fail') {
    exit 1
}
