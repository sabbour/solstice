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
$signScript = Join-Path $SourceDirectory 'tools\release\sign.ps1'
$stampExecutable = $Executable
if ($Channel -ceq 'Dev' -and $env:SOLSTICE_SIGNED_DEV_STAMP) {
    $stampExecutable = $env:SOLSTICE_SIGNED_DEV_STAMP
    & $signScript -VerifyOnly -Path $stampExecutable
}
& $assertStamp `
    -Executable $stampExecutable `
    -Channel $Channel `
    -Version ([string] $package.version) `
    -Commit $commit `
    -OutputDirectory $OutputDirectory

$staleChannel = if ($Channel -ceq 'Stable') { 'Dev' } else { 'Stable' }
$staleRejected = $false
try {
    & $assertStamp `
        -Executable $stampExecutable `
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

# The build tree stays unsigned even when the stamp comes from the signed ZIP.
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
& (Join-Path $SourceDirectory 'tests\release\DevPublication.ps1') `
    -SourceDirectory $SourceDirectory -OutputDirectory (Join-Path $OutputDirectory 'publication')
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$installerPath = Join-Path $OutputDirectory 'Solstice-dev-windows-x64-setup.exe'
[IO.File]::WriteAllText($installerPath, 'mock installer bytes')
$digest = "sha256:$(Get-Sha256File -Path $installerPath)"
$size = (Get-Item -LiteralPath $installerPath).Length
$stagedInstallerName = "Solstice-dev-windows-x64-setup-$commit.exe"
$stagedChecksumName = "$stagedInstallerName.sha256"
$stagedChecksumContent = "$(Get-Sha256File -Path $installerPath)  Solstice-dev-windows-x64-setup.exe"
$asset = [ordered] @{
    id = 906588174
    name = $stagedInstallerName
    url = 'https://api.github.com/repos/sabbour/solstice/releases/assets/906588174'
    size = $size
    digest = $digest
    state = 'uploaded'
}
$mockChecksumPath = Join-Path $OutputDirectory 'mock-staged-checksum.sha256'
Set-Content -LiteralPath $mockChecksumPath `
    -Value $stagedChecksumContent -Encoding ascii
$checksumAsset = [ordered] @{
    id = 906588175
    name = $stagedChecksumName
    size = (Get-Item -LiteralPath $mockChecksumPath).Length
    digest = "sha256:$(Get-Sha256File -Path $mockChecksumPath)"
    state = 'uploaded'
}
$release = [ordered] @{
    id = 1234
    tag_name = 'dev'
    target_commitish = $commit
    prerelease = $true
    draft = $true
    assets = @($asset, $checksumAsset)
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
    Remove-Item -LiteralPath $buildChannelPath -ErrorAction SilentlyContinue
    $env:MOCK_BUILD_CHANNEL_FILE = $buildChannelPath
    $oldChannel = $env:SOLSTICE_BUILD_CHANNEL
    $oldStamp = $env:SOLSTICE_SIGNED_DEV_STAMP
    $env:SOLSTICE_BUILD_CHANNEL = 'Caller'
    Invoke-DevBuild -BuildScript $buildFixture -RepositoryRoot $SourceDirectory
    $signedApp = Join-Path $OutputDirectory 'verified ZIP\Solstice.exe'
    Invoke-DevBuild -BuildScript $buildFixture -RepositoryRoot $SourceDirectory -SignedExecutable $signedApp
    if (((Get-Content -LiteralPath $buildChannelPath) -join '|') -cne "configure|build|test|$signedApp" `
            -or $env:SOLSTICE_SIGNED_DEV_STAMP -cne $oldStamp `
            -or $env:SOLSTICE_BUILD_CHANNEL -cne 'Caller') {
        throw 'The Dev publisher did not test the signed app or restore the caller environment.'
    }
    $env:MOCK_BUILD_FAIL = '1'
    try {
        foreach ($target in @('', $signedApp)) {
            $buildFailed = $false
            try {
                Invoke-DevBuild -BuildScript $buildFixture -RepositoryRoot $SourceDirectory -SignedExecutable $target
            } catch {
                $buildFailed = $_.Exception.Message -eq 'fixture build failure'
            }
            if (-not $buildFailed -or $env:SOLSTICE_BUILD_CHANNEL -cne 'Caller' `
                    -or $env:SOLSTICE_SIGNED_DEV_STAMP -cne $oldStamp) {
                throw 'A failed Dev step did not restore the caller environment.'
            }
        }
    } finally {
        Remove-Item Env:MOCK_BUILD_FAIL -ErrorAction SilentlyContinue
    }
    $env:SOLSTICE_BUILD_CHANNEL = $oldChannel

    $notesPath = Join-Path $OutputDirectory 'Solstice-dev-release-notes.md'
    Set-Content -LiteralPath $notesPath -Value 'Rolling development build from main.'
    foreach ($artifactName in @(
        'Solstice-dev-windows-x64.zip'
        'Solstice-dev-windows-x64.zip.sha256'
        'Solstice-dev-source.zip'
    )) {
        Set-Content -LiteralPath (Join-Path $OutputDirectory $artifactName) `
            -Value 'fixture'
    }
    Set-Content -LiteralPath (Join-Path $OutputDirectory 'Solstice-dev-windows-x64-setup.exe.sha256') `
        -Value $stagedChecksumContent -Encoding ascii
    $env:MOCK_GIT_COMMIT = $commit
    $ghLog = Join-Path $OutputDirectory 'gh.log'
    $gitLog = Join-Path $OutputDirectory 'git.log'
    $env:MOCK_GH_LOG = $ghLog
    $env:MOCK_GIT_LOG = $gitLog
    $env:MOCK_GIT_DEV_COMMIT = $commit
    $env:MOCK_GH_UPLOAD_FAIL = '0'

    $env:MOCK_GH_RELEASE_EXISTS = '0'
    $releaseCreateState = Join-Path $OutputDirectory 'release-created.state'
    Remove-Item -LiteralPath $releaseCreateState -Force -ErrorAction SilentlyContinue
    $env:MOCK_GH_RELEASE_CREATE_STATE = $releaseCreateState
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
    if (@($firstLog | Where-Object {
        $_ -match 'api repos/sabbour/solstice/releases/1234'
    }).Count -eq 0) {
        throw 'The first draft release was not verified by release ID.'
    }

    $env:MOCK_GH_RELEASE_EXISTS = '1'
    $existingRelease = $release | ConvertTo-Json -Compress -Depth 5 |
        ConvertFrom-Json
    $existingRelease.draft = $false
    $existingRelease.assets = @(
        [ordered] @{
            id = 900000001
            name = 'Solstice-dev-windows-x64-setup.exe'
            size = $asset.size
            digest = 'sha256:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb'
            state = 'uploaded'
        }
        [ordered] @{
            id = 900000002
            name = 'Solstice-dev-windows-x64-setup.exe.sha256'
            size = 10
            digest = 'sha256:cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc'
            state = 'uploaded'
        }
        $asset
        $checksumAsset
    )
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
    if (@($existingLog | Where-Object {
        $_ -match '^release edit .*--draft=false'
    }).Count -ne 1) {
        throw 'The published dev release did not confirm --draft=false.'
    }
    $uploadIndex = [Array]::IndexOf($existingLog, (
        $existingLog | Where-Object { $_ -match '^release upload ' } |
            Select-Object -First 1))
    $finalEditIndex = [Array]::FindIndex(
        $existingLog,
        [Predicate[string]] {
            param($Line) $Line -match '^release edit .*--notes-file'
        })
    if ($uploadIndex -lt 0 -or $finalEditIndex -le $uploadIndex) {
        throw 'The existing dev record was not replaced after asset binding.'
    }
    $oldRenameIndex = [Array]::FindIndex(
        $existingLog,
        [Predicate[string]] {
            param($Line) $Line -match 'api --method PATCH .*releases/assets/900000001 .*name=.*previous-900000001'
        })
    $newRenameIndex = [Array]::FindIndex(
        $existingLog,
        [Predicate[string]] {
            param($Line) $Line -match 'api --method PATCH .*releases/assets/906588174 .*name=Solstice-dev-windows-x64-setup\.exe'
        })
    $oldChecksumRenameIndex = [Array]::FindIndex(
        $existingLog,
        [Predicate[string]] {
            param($Line) $Line -match 'api --method PATCH .*releases/assets/900000002 .*previous-900000002'
        })
    $newChecksumRenameIndex = [Array]::FindIndex(
        $existingLog,
        [Predicate[string]] {
            param($Line) $Line -match 'api --method PATCH .*releases/assets/906588175 .*name=Solstice-dev-windows-x64-setup\.exe\.sha256'
        })
    $canonicalEditIndex = [Array]::FindLastIndex(
        $existingLog,
        [Predicate[string]] {
            param($Line) $Line -match '^release edit .*--notes-file'
        })
    $finalEditCount = @($existingLog |
        Where-Object { $_ -match '^release edit .*--notes-file' }).Count
    if ($finalEditCount -ne 1 `
            -or $oldRenameIndex -lt $uploadIndex `
            -or $newRenameIndex -le $oldRenameIndex `
            -or $oldChecksumRenameIndex -le $newRenameIndex `
            -or $newChecksumRenameIndex -le $oldChecksumRenameIndex `
            -or $canonicalEditIndex -le $newChecksumRenameIndex) {
        throw 'The Dev installer transition did not use one final metadata edit.'
    }

    $existingRelease.assets = @(
        [ordered] @{
            id = 900000001
            name = 'Solstice-dev-windows-x64-setup.exe'
            size = $asset.size
            digest = 'sha256:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb'
            state = 'uploaded'
        }
        [ordered] @{
            id = 900000002
            name = 'Solstice-dev-windows-x64-setup.exe.sha256'
            size = 10
            digest = 'sha256:cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc'
            state = 'uploaded'
        }
    )
    $env:MOCK_GH_RELEASE_JSON = $existingRelease |
        ConvertTo-Json -Compress -Depth 5
    $env:MOCK_GH_INSTALLER_UPLOAD_FAIL = '1'
    $env:MOCK_GIT_DEV_COMMIT = 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'
    Remove-Item -LiteralPath $ghLog -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $gitLog -Force -ErrorAction SilentlyContinue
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
    $failureGitLog = if (Test-Path -LiteralPath $gitLog) {
        @(Get-Content -LiteralPath $gitLog)
    } else {
        @()
    }
    if (-not $uploadFailed `
            -or @($failureLog | Where-Object {
                $_ -match '^release edit .*Solstice-dev-release-notes-final\.md'
            }).Count -ne 0 `
            -or @($failureGitLog | Where-Object {
                $_ -match '\spush\s'
            }).Count -ne 0) {
        throw 'A failed upload published a final dev record.'
    }
    if (@($failureLog | Where-Object {
        $_ -match 'release upload dev .*Solstice-dev-windows-x64-setup\.exe(?:\s|$)'
    }).Count -ne 0 `
            -or @($failureLog | Where-Object {
                $_ -match 'release upload dev .*Solstice-dev-windows-x64-setup-' `
                    -and $_ -match '--clobber'
            }).Count -ne 0) {
        throw 'The staged dev installer replaced the current installer.'
    }

    $existingRelease.draft = $true
    $env:MOCK_GH_RELEASE_JSON = $existingRelease |
        ConvertTo-Json -Compress -Depth 5
    $env:MOCK_GH_INSTALLER_UPLOAD_FAIL = '0'
    $env:MOCK_GH_VERIFY_AFTER_UPLOAD_FAIL = '1'
    $stagedState = Join-Path $OutputDirectory 'staged-upload.state'
    Remove-Item -LiteralPath $stagedState -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath "$stagedState.verify-failed" `
        -Force -ErrorAction SilentlyContinue
    $env:MOCK_GH_STAGED_STATE_FILE = $stagedState
    $env:MOCK_GH_STAGED_NAME = $stagedInstallerName
    $env:MOCK_GH_STAGED_SIZE = [string] $size
    $env:MOCK_GH_STAGED_DIGEST = $digest
    $env:MOCK_GH_STAGED_CHECKSUM_SIZE = [string] $checksumAsset.size
    $env:MOCK_GH_STAGED_CHECKSUM_DIGEST = $checksumAsset.digest
    Remove-Item -LiteralPath $ghLog -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $gitLog -Force -ErrorAction SilentlyContinue
    $interrupted = $false
    try {
        Publish-DevRelease `
            -RepositoryRoot $SourceDirectory `
            -OutputDirectory $OutputDirectory `
            -Commit $commit
    } catch {
        $interrupted = $_.Exception.Message -match 'Cannot read dev release|uploaded dev release'
    }
    $interruptedLog = @(Get-Content -LiteralPath $ghLog)
    $interruptedGitLog = if (Test-Path -LiteralPath $gitLog) {
        @(Get-Content -LiteralPath $gitLog)
    } else {
        @()
    }
    if (-not $interrupted `
            -or @($interruptedLog |
                Where-Object { $_ -match '^release edit ' }).Count -ne 0 `
            -or @($interruptedGitLog |
                Where-Object { $_ -match '\spush\s' }).Count -ne 0) {
        throw 'A failure after staged upload mutated release metadata.'
    }

    Remove-Item -LiteralPath $ghLog -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $gitLog -Force -ErrorAction SilentlyContinue
    Publish-DevRelease `
        -RepositoryRoot $SourceDirectory `
        -OutputDirectory $OutputDirectory `
        -Commit $commit
    $retryLog = @(Get-Content -LiteralPath $ghLog)
    $retryStagedUploads = @($retryLog |
        Where-Object {
            $_ -match 'release upload dev .*Solstice-dev-windows-x64-setup-' `
                -and $_ -notmatch '--clobber'
        })
    if ($retryStagedUploads.Count -ne 0 `
            -or @($retryLog |
                Where-Object { $_ -match '^release edit .*--draft=false' }).Count -ne 1) {
        throw 'A retry did not reuse the staged Dev installer.'
    }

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
            -or $devWorkflow -match 'contents:\s*write|publish-dev\.ps1' `
            -or $stableWorkflow -match 'gh release (create|edit|upload)') {
        throw 'Hosted workflows can publish unsigned release artifacts.'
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
    Remove-Item Env:MOCK_GH_LOG -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_LOG -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_RELEASE_EXISTS -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_RELEASE_CREATE_STATE -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_UPLOAD_FAIL -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_INSTALLER_UPLOAD_FAIL -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_VERIFY_AFTER_UPLOAD_FAIL -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_STAGED_STATE_FILE -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_STAGED_NAME -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_STAGED_SIZE -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_STAGED_DIGEST -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_STAGED_CHECKSUM_SIZE -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GH_STAGED_CHECKSUM_DIGEST -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_COMMIT -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_DEV_COMMIT -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_STABLE_TAG -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_STABLE_TAG_COMMIT -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_STABLE_TAG_ANNOTATED -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_GIT_STABLE_TAG_PEELED -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_BUILD_CHANNEL_FILE -ErrorAction SilentlyContinue
    Remove-Item Env:MOCK_BUILD_FAIL -ErrorAction SilentlyContinue
}
