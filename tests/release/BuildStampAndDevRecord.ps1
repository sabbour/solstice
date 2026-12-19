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
    [string] $OutputDirectory
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$package = Get-Content -Raw -LiteralPath $PackageJson | ConvertFrom-Json
$commit = & git -C $SourceDirectory rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $commit -cnotmatch '^[0-9a-f]{40}$') {
    throw 'Cannot read the full Solstice commit.'
}

$assertStamp = Join-Path $SourceDirectory 'tools\release\assert-build-stamp.ps1'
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

. (Join-Path $SourceDirectory 'tools\release\dev-release.ps1')
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$installerPath = Join-Path $OutputDirectory 'Solstice-dev-windows-x64-setup.exe'
[IO.File]::WriteAllText($installerPath, 'mock installer bytes')
$digest = "sha256:$(Get-Sha256File -Path $installerPath)"
$size = (Get-Item -LiteralPath $installerPath).Length
$asset = [ordered] @{
    id = 906588174
    name = 'Solstice-dev-windows-x64-setup.exe'
    url = 'https://api.github.com/repos/sabbour/solstice/releases/assets/906588174'
    size = $size
    digest = $digest
    state = 'uploaded'
}
$release = [ordered] @{
    tag_name = 'dev'
    target_commitish = $commit
    prerelease = $true
    draft = $true
    assets = @($asset)
}

$fixtureDirectory = Join-Path $SourceDirectory 'tests\release\fixtures'
$oldPath = $env:PATH
$oldResponse = $env:MOCK_GH_RELEASE_JSON
$env:PATH = "$fixtureDirectory;$oldPath"
try {
    $env:MOCK_GH_RELEASE_JSON = $release | ConvertTo-Json -Compress -Depth 5
    $installer = Get-DevInstallerRecord `
        -Commit $commit -InstallerPath $installerPath -Draft $true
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
        $env:MOCK_GH_RELEASE_JSON = $case.release | ConvertTo-Json -Compress -Depth 5
        $rejected = $false
        try {
            Get-DevInstallerRecord `
                -Commit $commit `
                -InstallerPath $installerPath `
                -Draft $true | Out-Null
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

    $notesPath = Join-Path $OutputDirectory 'Solstice-dev-release-notes.md'
    Set-Content -LiteralPath $notesPath -Value 'Rolling development build from main.'
    foreach ($artifactName in @(
        'Solstice-dev-windows-x64.zip'
        'Solstice-dev-windows-x64.zip.sha256'
        'Solstice-dev-windows-x64-setup.exe.sha256'
        'Solstice-dev-source.zip'
    )) {
        Set-Content -LiteralPath (Join-Path $OutputDirectory $artifactName) `
            -Value 'fixture'
    }
    $env:MOCK_GIT_COMMIT = $commit
    $ghLog = Join-Path $OutputDirectory 'gh.log'
    $env:MOCK_GH_LOG = $ghLog
    $env:MOCK_GH_UPLOAD_FAIL = '0'

    $env:MOCK_GH_RELEASE_EXISTS = '0'
    $firstRelease = $release | ConvertTo-Json -Compress -Depth 5 |
        ConvertFrom-Json
    $firstRelease.draft = $true
    $env:MOCK_GH_RELEASE_JSON = $firstRelease | ConvertTo-Json -Compress -Depth 5
    Remove-Item -LiteralPath $ghLog -Force -ErrorAction SilentlyContinue
    Publish-DevRelease `
        -RepositoryRoot $SourceDirectory `
        -OutputDirectory $OutputDirectory `
        -Commit $commit
    $firstLog = @(Get-Content -LiteralPath $ghLog)
    $createIndex = [Array]::FindIndex(
        $firstLog, [Predicate[string]] {
            param($Line) $Line -match '^release create .* --draft$'
        })
    $uploadIndex = [Array]::IndexOf($firstLog, (
        $firstLog | Where-Object { $_ -match '^release upload ' } |
            Select-Object -First 1))
    $publishIndex = [Array]::FindIndex(
        $firstLog, [Predicate[string]] {
            param($Line) $Line -match '^release edit .* --draft=false$'
        })
    if ($createIndex -lt 0 -or $uploadIndex -le $createIndex `
            -or $publishIndex -le $uploadIndex) {
        throw 'The first dev release was not bound as a draft before publication.'
    }

    $env:MOCK_GH_RELEASE_EXISTS = '1'
    $existingRelease = $release | ConvertTo-Json -Compress -Depth 5 |
        ConvertFrom-Json
    $existingRelease.draft = $false
    $env:MOCK_GH_RELEASE_JSON = $existingRelease |
        ConvertTo-Json -Compress -Depth 5
    Remove-Item -LiteralPath $ghLog -Force -ErrorAction SilentlyContinue
    Publish-DevRelease `
        -RepositoryRoot $SourceDirectory `
        -OutputDirectory $OutputDirectory `
        -Commit $commit
    $existingLog = @(Get-Content -LiteralPath $ghLog)
    if (@($existingLog | Where-Object {
        $_ -match '(?<![=])--draft(?![=])'
    }).Count -ne 0) {
        throw 'The existing dev release was made into a draft.'
    }
    $preUploadEdits = @($existingLog |
        Where-Object { $_ -match '^release edit ' } |
        Select-Object -First 1)
    if ($preUploadEdits.Count -ne 1 `
            -or $preUploadEdits[0] -match '--notes-file') {
        throw 'The existing dev record was replaced before asset binding.'
    }

    $env:MOCK_GH_UPLOAD_FAIL = '1'
    Remove-Item -LiteralPath $ghLog -Force -ErrorAction SilentlyContinue
    $uploadFailed = $false
    try {
        Publish-DevRelease `
            -RepositoryRoot $SourceDirectory `
            -OutputDirectory $OutputDirectory `
            -Commit $commit
    } catch {
        $uploadFailed = $_.Exception.Message -match 'Cannot upload'
    }
    $failureLog = @(Get-Content -LiteralPath $ghLog)
    if (-not $uploadFailed `
            -or @($failureLog | Where-Object {
                $_ -match '^release edit .*Solstice-dev-release-notes-final\.md'
            }).Count -ne 0) {
        throw 'A failed upload published a final dev record.'
    }
} finally {
    $env:PATH = $oldPath
    if ($null -eq $oldResponse) {
        Remove-Item Env:MOCK_GH_RELEASE_JSON -ErrorAction SilentlyContinue
    } else {
        $env:MOCK_GH_RELEASE_JSON = $oldResponse
    }
    Remove-Item Env:MOCK_GH_LOG -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_RELEASE_EXISTS -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_UPLOAD_FAIL -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_COMMIT -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_BUILD_CHANNEL_FILE -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_BUILD_FAIL -ErrorAction SilentlyContinue
}
