[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$releaseDirectory = Join-Path $repositoryRoot 'tools\release'
. (Join-Path $releaseDirectory 'dev-release.ps1')
$fixtureDirectory = Join-Path $PSScriptRoot 'fixtures'
$oldLoadOnly = $env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY
$env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY = '1'
try {
    . (Join-Path $fixtureDirectory 'gh-fixture.ps1')
    . (Join-Path $fixtureDirectory 'git-fixture.ps1')
} finally {
    if ($null -eq $oldLoadOnly) {
        Remove-Item Env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY -ErrorAction SilentlyContinue
    } else {
        $env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY = $oldLoadOnly
    }
}

function gh {
    $global:LASTEXITCODE = 0
    Invoke-MockGh -Arguments @($args)
}
function git {
    $global:LASTEXITCODE = 0
    Invoke-MockGit -Arguments @($args)
}
function Assert-Equal([string] $Expected, [string] $Actual, [string] $Message) {
    if ($Expected -cne $Actual) {
        throw "$Message Expected '$Expected'. Found '$Actual'."
    }
}

$commit = & git.exe -C $repositoryRoot rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $commit -cnotmatch '^[0-9a-f]{40}$') {
    throw 'Cannot read the worktree commit.'
}
$buildRoot = Join-Path $repositoryRoot 'build'
New-Item -ItemType Directory -Path $buildRoot -Force | Out-Null
$testRoot = Join-Path $buildRoot ("release-path-tests-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $testRoot | Out-Null
$mainCheckout = Join-Path $testRoot 'main-checkout'
New-Item -ItemType Directory -Path $mainCheckout | Out-Null
$outputName = 'release'
$relativeTest = Join-Path 'build' (Split-Path -Leaf $testRoot)
$relativeOutput = Join-Path $relativeTest $outputName
$outputDirectory = Join-Path $testRoot $outputName
$decoyOutput = Join-Path $mainCheckout $relativeOutput
New-Item -ItemType Directory -Path $outputDirectory | Out-Null
New-Item -ItemType Directory -Path $decoyOutput -Force | Out-Null
$originalProcessDirectory = [Environment]::CurrentDirectory

try {
    $installerName = 'Solstice-dev-windows-x64-setup.exe'
    $checksumName = "$installerName.sha256"
    $installerPath = Join-Path $outputDirectory $installerName
    [IO.File]::WriteAllText($installerPath, 'selected worktree installer')
    $decoyInstaller = Join-Path $decoyOutput $installerName
    [IO.File]::WriteAllText($decoyInstaller, 'different main checkout installer')
    $digest = "sha256:$(Get-Sha256File -Path $installerPath)"
    $checksumPath = Join-Path $outputDirectory $checksumName
    Set-Content -LiteralPath $checksumPath -Encoding ascii `
        -Value "$($digest.Substring(7))  $installerName"
    $checksumDigest = "sha256:$(Get-Sha256File -Path $checksumPath)"
    $checksumSize = (Get-Item -LiteralPath $checksumPath).Length
    $notesPath = Join-Path $outputDirectory 'Solstice-dev-release-notes.md'
    Set-Content -LiteralPath $notesPath -Value 'Rolling development build from main.'
    foreach ($name in @(
        'Solstice-dev-windows-x64.zip'
        'Solstice-dev-windows-x64.zip.sha256'
        'Solstice-dev-source.zip'
    )) {
        Set-Content -LiteralPath (Join-Path $outputDirectory $name) -Value 'fixture'
    }
    $assets = @(
        [ordered] @{
            id = 1
            name = $installerName
            size = (Get-Item -LiteralPath $installerPath).Length
            digest = $digest
            state = 'uploaded'
        }
        [ordered] @{
            id = 2
            name = $checksumName
            size = $checksumSize
            digest = $checksumDigest
            state = 'uploaded'
        }
    )
    $env:MOCK_GIT_COMMIT = $commit
    $env:MOCK_GIT_DEV_COMMIT = $commit
    $env:MOCK_GH_RELEASE_EXISTS = '1'
    $env:MOCK_GH_RELEASE_JSON = [ordered] @{
        id = 1234
        tag_name = 'dev'
        target_commitish = $commit
        prerelease = $true
        draft = $false
        assets = $assets
    } | ConvertTo-Json -Compress -Depth 5
    $ghLog = Join-Path $testRoot 'gh.log'
    $env:MOCK_GH_LOG = $ghLog

    Assert-Equal $outputDirectory `
        (Resolve-ReleasePath -RepositoryRoot $repositoryRoot -Path $relativeOutput) `
        'A relative path must resolve against the selected worktree.'
    Assert-Equal $outputDirectory `
        (Resolve-ReleasePath -RepositoryRoot $repositoryRoot -Path $outputDirectory) `
        'An absolute output path must stay unchanged.'

    foreach ($context in @(
        @{ PowerShell = $repositoryRoot; Output = $relativeOutput }
        @{ PowerShell = $mainCheckout; Output = $relativeOutput }
        @{ PowerShell = $mainCheckout; Output = $outputDirectory }
    )) {
        Push-Location $context.PowerShell
        try {
            [Environment]::CurrentDirectory = $mainCheckout
            Remove-Item -LiteralPath $ghLog -Force -ErrorAction SilentlyContinue
            Publish-DevRelease -RepositoryRoot $repositoryRoot `
                -OutputDirectory $context.Output -Commit $commit
        } finally {
            Pop-Location
        }
        $log = @(Get-Content -LiteralPath $ghLog)
        $finalNotes = Join-Path $outputDirectory 'Solstice-dev-release-notes-final.md'
        if (-not ($log | Where-Object { $_.Contains("--notes-file $finalNotes") })) {
            throw 'The publisher did not send an absolute selected-worktree notes path to GitHub.'
        }
        if (-not ($log | Where-Object {
            $_.Contains((Join-Path $outputDirectory 'Solstice-dev-windows-x64.zip'))
        })) {
            throw 'The publisher did not send an absolute selected-worktree artifact path to GitHub.'
        }
        if ((Get-Content -Raw -LiteralPath $finalNotes) -notmatch '"assetId":1') {
            throw 'The publisher did not bind the selected-worktree installer.'
        }
    }
    Assert-Equal 'different main checkout installer' `
        ([IO.File]::ReadAllText($decoyInstaller)) `
        'The publisher changed the decoy installer in the process current directory.'

    $relativeBuild = Join-Path $relativeTest 'empty-build'
    $buildDirectory = Join-Path $testRoot 'empty-build'
    $decoyBuild = Join-Path $mainCheckout $relativeBuild
    New-Item -ItemType Directory -Path $buildDirectory | Out-Null
    New-Item -ItemType Directory -Path $decoyBuild -Force | Out-Null
    $relativePackage = Join-Path $relativeTest 'package'
    $decoyPackage = Join-Path $mainCheckout $relativePackage
    New-Item -ItemType Directory -Path $decoyPackage -Force | Out-Null
    $sentinel = Join-Path $decoyPackage 'sentinel.txt'
    [IO.File]::WriteAllText($sentinel, 'preserve decoy')
    Remove-Item Function:\git
    Push-Location $mainCheckout
    try {
        [Environment]::CurrentDirectory = $mainCheckout
        $packageRejected = $false
        try {
            & (Join-Path $releaseDirectory 'package.ps1') -BuildDirectory $relativeBuild `
                -OutputDirectory $relativePackage -RepositoryRoot $repositoryRoot `
                -ReleaseTag dev -DevBuild -SkipInstaller | Out-Null
        } catch {
            $packageRejected = $_.Exception.Message -match 'Expected one Solstice.exe'
        }
        if (-not $packageRejected) {
            throw 'Packaging did not reach the selected worktree build check.'
        }
        if (-not (Test-Path -LiteralPath (Join-Path $testRoot 'package') -PathType Container)) {
            throw 'Packaging did not create the output under the selected worktree.'
        }
        Assert-Equal 'preserve decoy' ([IO.File]::ReadAllText($sentinel)) `
            'Packaging changed output under the process current directory.'
        Remove-Item -LiteralPath (Join-Path $testRoot 'package') -Recurse -Force
        $packageRejected = $false
        try {
            & (Join-Path $releaseDirectory 'test-package.ps1') -BuildDirectory $relativeBuild `
                -OutputDirectory $relativePackage -RepositoryRoot $repositoryRoot `
                -ReleaseTag dev -DevBuild | Out-Null
        } catch {
            $packageRejected = $_.Exception.Message -match 'Expected one Solstice.exe'
        }
        if (-not $packageRejected `
                -or -not (Test-Path -LiteralPath (Join-Path $testRoot 'package') -PathType Container)) {
            throw 'The package test did not resolve paths against the selected worktree.'
        }
        Assert-Equal 'preserve decoy' ([IO.File]::ReadAllText($sentinel)) `
            'The package test changed output under the process current directory.'
    } finally {
        Pop-Location
    }
} finally {
    [Environment]::CurrentDirectory = $originalProcessDirectory
    Remove-Item -LiteralPath $testRoot -Recurse -Force
}

Write-Output 'Release path tests passed.'
