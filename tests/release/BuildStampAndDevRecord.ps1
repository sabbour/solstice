param(
    [Parameter(Mandatory)]
    [string] $Executable,

    [Parameter(Mandatory)]
    [ValidateSet('Stable', 'Dev', 'Local')]
    [string] $Channel,

    [Parameter(Mandatory)]
    [string] $PackageJson,

    [Parameter(Mandatory)]
    [string] $SourceDirectory,

    [Parameter(Mandatory)]
    [string] $OutputDirectory,

    [switch] $SkipStamp
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$package = Get-Content -Raw -LiteralPath $PackageJson | ConvertFrom-Json
$commit = & git -C $SourceDirectory rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $commit -cnotmatch '^[0-9a-f]{40}$') {
    throw 'Cannot read the full Solstice commit.'
}

$assertStamp = Join-Path $SourceDirectory 'tools\release\assert-build-stamp.ps1'
if (-not $SkipStamp) {
& $assertStamp `
    -Executable $Executable `
    -Channel $Channel `
    -Version ([string] $package.version) `
    -Commit $commit `
    -OutputDirectory $OutputDirectory

$staleChannel = if ($Channel -ceq 'Stable') { 'Dev' } else { 'Stable' }
$staleRejected = $false
try {
    & $assertStamp `
        -Executable $Executable `
        -Channel $staleChannel `
        -Version ([string] $package.version) `
        -Commit $commit `
        -OutputDirectory $OutputDirectory
} catch {
    $staleRejected = $_.Exception.Message -match 'packaged Solstice stamp has channel'
}
if (-not $staleRejected) {
    throw 'A stale executable stamp was not rejected.'
}

$signScript = Join-Path $SourceDirectory 'tools\release\sign.ps1'
$unsignedRejected = $false
try {
    & $signScript -VerifyOnly -Path $Executable
} catch {
    $unsignedRejected = $true
}
if (-not $unsignedRejected) {
    throw 'The signature check accepted an unsigned executable.'
}
}

. (Join-Path $SourceDirectory 'tools\release\dev-release.ps1')
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$installerPath = Join-Path $OutputDirectory 'Solstice-dev-windows-x64-setup.exe'
[IO.File]::WriteAllText($installerPath, 'mock installer bytes')
$digest = "sha256:$(Get-Sha256File -Path $installerPath)"
$size = (Get-Item -LiteralPath $installerPath).Length
$stagedInstallerName = "Solstice-dev-windows-x64-setup-$commit.exe"
$asset = [ordered] @{
    id = 906588174
    name = $stagedInstallerName
    url = 'https://api.github.com/repos/sabbour/solstice/releases/assets/906588174'
    size = $size
    digest = $digest
    state = 'uploaded'
}
$release = [ordered] @{
    id = 1234
    tag_name = 'dev'
    target_commitish = $commit
    prerelease = $true
    draft = $true
    assets = @($asset)
}

$fixtureDirectory = Join-Path $SourceDirectory 'tests\release\fixtures'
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

$oldResponse = $env:MOCK_GH_RELEASE_JSON
try {
    $env:MOCK_GH_RELEASE_JSON = $release | ConvertTo-Json -Compress -Depth 5
    $installer = Get-DevInstallerRecord `
        -Commit $commit -InstallerPath $installerPath `
        -InstallerName $stagedInstallerName -Release $release `
        -RequireTargetCommit
    $notes = Add-FinalDevRecord `
        -Notes 'Rolling development build from main.' `
        -Version ([string] $package.version) `
        -Commit $commit `
        -Installer $installer
    if ($notes -notmatch '"assetId":906588174' `
            -or $notes -notmatch "`"digest`":`"$([regex]::Escape($digest))`"") {
        throw 'The final dev record is not bound to the uploaded installer.'
    }

    $badCases = @(
        @{
            name = 'old target'
            release = [ordered] @{
                tag_name = 'dev'
                target_commitish = 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'
                prerelease = $true
                draft = $true
                assets = @($asset)
            }
        }
        @{
            name = 'mixed duplicate assets'
            release = [ordered] @{
                tag_name = 'dev'
                target_commitish = $commit
                prerelease = $true
                draft = $true
                assets = @($asset, $asset)
            }
        }
        @{
            name = 'old digest'
            release = [ordered] @{
                tag_name = 'dev'
                target_commitish = $commit
                prerelease = $true
                draft = $true
                assets = @([ordered] @{
                    id = $asset.id
                    name = $asset.name
                    url = $asset.url
                    size = $asset.size
                    digest = 'sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'
                    state = 'uploaded'
                })
            }
        }
    )
    foreach ($case in $badCases) {
        $case.release.id = 1234
        $env:MOCK_GH_RELEASE_JSON = $case.release | ConvertTo-Json -Compress -Depth 5
        $rejected = $false
        try {
            Get-DevInstallerRecord `
                -Commit $commit `
                -InstallerPath $installerPath `
                -InstallerName $stagedInstallerName `
                -Release $case.release `
                -RequireTargetCommit | Out-Null
        } catch {
            $rejected = $true
        }
        if (-not $rejected) {
            throw "The dev metadata fixture '$($case.name)' was not rejected."
        }
    }

    $buildFixture = Join-Path $fixtureDirectory 'dev-build.ps1'
    $buildChannelPath = Join-Path $OutputDirectory 'build-channel.txt'
    $env:MOCK_BUILD_CHANNEL_FILE = $buildChannelPath
    $oldChannel = $env:SOLSTICE_BUILD_CHANNEL
    $env:SOLSTICE_BUILD_CHANNEL = 'Caller'
    Invoke-DevBuild -BuildScript $buildFixture -RepositoryRoot $SourceDirectory
    if ((Get-Content -Raw -LiteralPath $buildChannelPath).Trim() -cne 'Dev' `
            -or $env:SOLSTICE_BUILD_CHANNEL -cne 'Caller') {
        throw 'The dev build did not dispatch with Dev or restore the caller channel.'
    }
    $buildFailed = $false
    $env:MOCK_BUILD_FAIL = '1'
    try {
        Invoke-DevBuild -BuildScript $buildFixture -RepositoryRoot $SourceDirectory
    } catch {
        $buildFailed = $true
    } finally {
        Remove-Item Env:MOCK_BUILD_FAIL -ErrorAction SilentlyContinue
    }
    if (-not $buildFailed -or $env:SOLSTICE_BUILD_CHANNEL -cne 'Caller') {
        throw 'A failed dev build did not restore the caller channel.'
    }
    $env:SOLSTICE_BUILD_CHANNEL = $oldChannel

    $publishDev = Get-Content -Raw -LiteralPath (
        Join-Path $SourceDirectory 'tools\release\publish-dev.ps1')
    $publishStable = Get-Content -Raw -LiteralPath (
        Join-Path $SourceDirectory 'tools\release\publish-release.ps1')
    $devWorkflow = Get-Content -Raw -LiteralPath (
        Join-Path $SourceDirectory '.github\workflows\dev-release.yml')
    $stableWorkflow = Get-Content -Raw -LiteralPath (
        Join-Path $SourceDirectory '.github\workflows\release.yml')
    if ($publishDev -notmatch '(?m)^\s*-Sign\s*$' `
            -or $publishStable -notmatch '(?m)^\s*-Sign\s*$' `
            -or $devWorkflow -match 'publish-dev\.ps1' `
            -or $stableWorkflow -match 'publish-release\.ps1') {
        throw 'Keep the signed local publishers separate from hosted promotion.'
    }
    foreach ($workflow in @($devWorkflow, $stableWorkflow)) {
        if ($workflow -match 'pull_request|release:\s*\n\s*types:' `
                -or [regex]::Matches($workflow, 'contents:\s*write').Count -ne 1 `
                -or $workflow -notmatch '(?s)  publish-(dev|stable):.*?needs: \[build-\w+, attest-\1\].*?github.repository == ''sabbour/solstice'' && github.event_name == ''push''.*?vars.SOLSTICE_WINDOWS_PUBLISH == ''enabled''.*?environment: windows-\1.*?contents: write' `
                -or $workflow -notmatch 'SOLSTICE_SIGNING: unsigned' `
                -or $workflow -notmatch 'actions/attest-build-provenance@') {
            throw 'Unexpected Windows publication trigger, signing policy or permissions.'
        }
    }

    $env:MOCK_GIT_STABLE_TAG = 'v9.8.7'
    $env:MOCK_GIT_STABLE_TAG_COMMIT = '1111111111111111111111111111111111111111'
    Assert-RemoteTagCommit `
        -RepositoryRoot $SourceDirectory `
        -ReleaseTag 'v9.8.7' `
        -Commit $env:MOCK_GIT_STABLE_TAG_COMMIT
    $env:MOCK_GIT_STABLE_TAG_ANNOTATED = '1'
    $env:MOCK_GIT_STABLE_TAG_PEELED = $env:MOCK_GIT_STABLE_TAG_COMMIT
    $env:MOCK_GIT_STABLE_TAG_COMMIT = '2222222222222222222222222222222222222222'
    Assert-RemoteTagCommit `
        -RepositoryRoot $SourceDirectory `
        -ReleaseTag 'v9.8.7' `
        -Commit $env:MOCK_GIT_STABLE_TAG_PEELED
    $env:MOCK_GIT_STABLE_TAG_PEELED = $commit
    $wrongTagRejected = $false
    try {
        Assert-RemoteTagCommit `
            -RepositoryRoot $SourceDirectory `
            -ReleaseTag 'v9.8.7' `
            -Commit $env:MOCK_GIT_STABLE_TAG_COMMIT
    } catch {
        $wrongTagRejected = $_.Exception.Message -match 'does not identify the packaged commit'
    }
    if (-not $wrongTagRejected) {
        throw 'A remote stable tag with a different commit was accepted.'
    }
} finally {
    if ($null -eq $oldResponse) {
        Remove-Item Env:MOCK_GH_RELEASE_JSON -ErrorAction SilentlyContinue
    } else {
        $env:MOCK_GH_RELEASE_JSON = $oldResponse
    }
    Remove-Item Env:MOCK_GIT_STABLE_TAG -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_STABLE_TAG_COMMIT -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_STABLE_TAG_ANNOTATED -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_STABLE_TAG_PEELED -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_BUILD_CHANNEL_FILE -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_BUILD_FAIL -ErrorAction SilentlyContinue
}
