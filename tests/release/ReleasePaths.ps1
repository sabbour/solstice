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
    if ($args -contains 'rev-parse') {
        return $env:MOCK_GIT_COMMIT
    }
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

    $fixtureCheckout = Join-Path $testRoot 'fixture-checkout'
    New-Item -ItemType Directory -Path $fixtureCheckout | Out-Null
    $checkoutSentinel = Join-Path $fixtureCheckout 'checkout-sentinel.txt'
    $parentSentinel = Join-Path $testRoot 'parent-sentinel.txt'
    [IO.File]::WriteAllText($checkoutSentinel, 'checkout data')
    [IO.File]::WriteAllText($parentSentinel, 'parent data')
    Set-Content -LiteralPath (Join-Path $fixtureCheckout 'package.json') `
        -Value '{"version":"0.1.0"}'
    $fixtureBuild = Join-Path $fixtureCheckout 'empty-build'
    New-Item -ItemType Directory -Path $fixtureBuild | Out-Null
    foreach ($unsafe in @('.', '..', $fixtureCheckout, $testRoot)) {
        $rejected = $false
        try {
            & (Join-Path $releaseDirectory 'package.ps1') -BuildDirectory $fixtureBuild `
                -OutputDirectory $unsafe -RepositoryRoot $fixtureCheckout `
                -ReleaseTag dev -DevBuild -SkipInstaller | Out-Null
        } catch {
            $rejected = $_.Exception.Message -match 'cannot be the checkout, an ancestor, or a filesystem root'
        }
        if (-not $rejected) {
            throw "The package accepted unsafe output: $unsafe"
        }
        Assert-Equal 'checkout data' ([IO.File]::ReadAllText($checkoutSentinel)) `
            'Packaging changed the checkout sentinel.'
        Assert-Equal 'parent data' ([IO.File]::ReadAllText($parentSentinel)) `
            'Packaging changed the ancestor sentinel.'
    }
    $rootRejected = $false
    try {
        Assert-ReleaseOutputDirectory -RepositoryRoot $fixtureCheckout `
            -OutputDirectory ([IO.Path]::GetPathRoot($fixtureCheckout))
    } catch {
        $rootRejected = $_.Exception.Message -match 'filesystem root'
    }
    if (-not $rootRejected) {
        throw 'A filesystem root was accepted as output.'
    }

    $ownedOutput = Join-Path $fixtureCheckout 'output'
    New-Item -ItemType Directory -Path $ownedOutput | Out-Null
    $outputSentinel = Join-Path $ownedOutput 'sentinel.txt'
    $nestedSentinel = Join-Path $ownedOutput 'nested\sentinel.txt'
    $oldStageSentinel = Join-Path $ownedOutput '.binary-stage\sentinel.txt'
    New-Item -ItemType Directory -Path (Split-Path -Parent $nestedSentinel) | Out-Null
    New-Item -ItemType Directory -Path (Split-Path -Parent $oldStageSentinel) | Out-Null
    [IO.File]::WriteAllText($outputSentinel, 'output data')
    [IO.File]::WriteAllText($nestedSentinel, 'nested data')
    [IO.File]::WriteAllText($oldStageSentinel, 'old staging data')
    $artifactName = 'Solstice-dev-windows-x64.zip'
    $artifactPath = Join-Path $ownedOutput $artifactName
    [IO.File]::WriteAllText($artifactPath, 'previous release')
    $packageRejected = $false
    try {
        & (Join-Path $releaseDirectory 'package.ps1') -BuildDirectory $fixtureBuild `
            -OutputDirectory $ownedOutput -RepositoryRoot $fixtureCheckout `
            -ReleaseTag dev -DevBuild -SkipInstaller | Out-Null
    } catch {
        $packageRejected = $_.Exception.Message -match 'Expected one Solstice.exe'
    }
    if (-not $packageRejected) {
        throw 'The sentinel output test did not reach the build check.'
    }
    Assert-Equal 'output data' ([IO.File]::ReadAllText($outputSentinel)) `
        'Packaging deleted an unrelated output file.'
    Assert-Equal 'nested data' ([IO.File]::ReadAllText($nestedSentinel)) `
        'Packaging deleted an unrelated nested file.'
    Assert-Equal 'old staging data' ([IO.File]::ReadAllText($oldStageSentinel)) `
        'Packaging deleted a pre-existing staging-like directory.'
    Assert-Equal 'previous release' ([IO.File]::ReadAllText($artifactPath)) `
        'A failed package replaced an existing release artifact.'
    if (@(Get-ChildItem -LiteralPath $ownedOutput -Directory -Filter '.solstice-package-*').Count -ne 0) {
        throw 'A failed package left its owned staging directory behind.'
    }

    $staging = Join-Path $ownedOutput '.test-staging'
    New-Item -ItemType Directory -Path $staging | Out-Null
    $notesName = 'Solstice-dev-release-notes.md'
    $notesPath = Join-Path $ownedOutput $notesName
    foreach ($generation in @('first', 'second')) {
        [IO.File]::WriteAllText((Join-Path $staging $artifactName), $generation)
        [IO.File]::WriteAllText((Join-Path $staging $notesName), "$generation notes")
        Publish-ReleaseArtifacts -StageDirectory $staging -OutputDirectory $ownedOutput `
            -Names @($artifactName, $notesName)
        Assert-Equal $generation ([IO.File]::ReadAllText($artifactPath)) `
            'A repeated package did not replace its intended artifact.'
        Assert-Equal "$generation notes" ([IO.File]::ReadAllText($notesPath)) `
            'A repeated package did not replace its release notes.'
        Assert-Equal 'output data' ([IO.File]::ReadAllText($outputSentinel)) `
            'A repeated package changed unrelated output.'
    }
    $collision = Join-Path $ownedOutput 'Solstice-dev-source.zip'
    New-Item -ItemType Directory -Path $collision | Out-Null
    [IO.File]::WriteAllText((Join-Path $staging $artifactName), 'must not publish')
    [IO.File]::WriteAllText((Join-Path $staging 'Solstice-dev-source.zip'), 'collision')
    $collisionRejected = $false
    try {
        Publish-ReleaseArtifacts -StageDirectory $staging -OutputDirectory $ownedOutput `
            -Names @($artifactName, 'Solstice-dev-source.zip')
    } catch {
        $collisionRejected = $_.Exception.Message -match 'destination is not a file'
    }
    if (-not $collisionRejected) {
        throw 'A directory named like an artifact was not rejected.'
    }
    Assert-Equal 'second' ([IO.File]::ReadAllText($artifactPath)) `
        'A collision changed an earlier artifact before preflight completed.'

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
    Remove-Item -LiteralPath $testRoot -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Output 'Release path tests passed.'
