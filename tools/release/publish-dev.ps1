[CmdletBinding()]
param(
    [string] $RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,

    [string] $BuildDirectory = 'build/x64-release',

    [string] $OutputDirectory = 'release',

    [switch] $SkipBuild
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

. (Join-Path $PSScriptRoot 'dev-release.ps1')

Push-Location $RepositoryRoot
try {
    $commit = & git rev-parse HEAD
    if ($LASTEXITCODE -ne 0) {
        throw 'Cannot read the Solstice commit.'
    }
    & git diff --quiet HEAD --
    if ($LASTEXITCODE -ne 0) {
        throw 'The dev release requires a clean tracked checkout.'
    }

    if (-not $SkipBuild) {
        & (Join-Path $PSScriptRoot '..\dev.ps1') all -Preset x64-release
        if ($LASTEXITCODE -ne 0) {
            throw "The x64 release build failed with exit code $LASTEXITCODE."
        }
    }

    & (Join-Path $PSScriptRoot 'package.ps1') `
        -BuildDirectory $BuildDirectory `
        -ReleaseTag dev `
        -OutputDirectory $OutputDirectory `
        -RepositoryRoot $RepositoryRoot `
        -DevBuild
    if ($LASTEXITCODE -ne 0) {
        throw "The dev package failed with exit code $LASTEXITCODE."
    }

    $remoteRefs = @(& git ls-remote origin refs/heads/main refs/tags/dev)
    if ($LASTEXITCODE -ne 0) {
        throw 'Cannot read the remote main branch and dev tag.'
    }
    $mainRef = @($remoteRefs | Where-Object { $_ -match '\srefs/heads/main$' })
    if ($mainRef.Count -ne 1 -or ($mainRef[0] -split '\s+')[0] -cne $commit) {
        throw 'The dev release must use the latest commit on origin/main.'
    }
    $release = @(& gh release view dev --json tagName 2>&1)
    $releaseExists = $LASTEXITCODE -eq 0
    if (-not $releaseExists -and ($release -join "`n") -notmatch 'release not found|HTTP 404') {
        throw "Cannot read the dev release: $($release -join "`n")"
    }

    $devRef = @($remoteRefs | Where-Object { $_ -match '\srefs/tags/dev$' })
    if ($devRef.Count -eq 0 -or ($devRef[0] -split '\s+')[0] -cne $commit) {
        & git push --force origin "${commit}:refs/tags/dev"
        if ($LASTEXITCODE -ne 0) {
            throw "Cannot update the dev tag (exit code $LASTEXITCODE)."
        }
    }

    $notes = Join-Path $OutputDirectory 'Solstice-dev-release-notes.md'
    $artifacts = @(
        'Solstice-dev-windows-x64.zip'
        'Solstice-dev-windows-x64.zip.sha256'
        'Solstice-dev-windows-x64-setup.exe'
        'Solstice-dev-windows-x64-setup.exe.sha256'
        'Solstice-dev-source.zip'
    ) | ForEach-Object { Join-Path $OutputDirectory $_ }

    if (-not $releaseExists) {
        & gh release create dev --target $commit --prerelease --title 'Solstice dev' `
            --notes-file $notes --draft
    } else {
        & gh release edit dev --target $commit --prerelease --title 'Solstice dev' `
            --notes-file $notes --draft
    }
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot create or update the dev draft (exit code $LASTEXITCODE)."
    }

    & gh release upload dev @artifacts --clobber
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot upload the dev release assets (exit code $LASTEXITCODE)."
    }

    $installerPath = Join-Path $OutputDirectory `
        'Solstice-dev-windows-x64-setup.exe'
    $installer = Get-DevInstallerRecord `
        -Commit $commit `
        -InstallerPath $installerPath
    $package = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'package.json') |
        ConvertFrom-Json
    $finalNotes = Add-FinalDevRecord `
        -Notes (Get-Content -Raw -LiteralPath $notes) `
        -Version ([string] $package.version) `
        -Commit $commit `
        -Installer $installer
    $finalNotesPath = Join-Path $OutputDirectory `
        'Solstice-dev-release-notes-final.md'
    Set-Content -LiteralPath $finalNotesPath -Value $finalNotes -Encoding utf8

    & gh release edit dev --target $commit --prerelease --title 'Solstice dev' `
        --notes-file $finalNotesPath --draft=false
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot publish the final dev release record (exit code $LASTEXITCODE)."
    }
}
finally {
    Pop-Location
}
