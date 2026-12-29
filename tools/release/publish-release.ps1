[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string] $ReleaseTag,

    [string] $RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,

    [string] $BuildDirectory = 'build/x64-release',

    [string] $OutputDirectory = 'release',

    [switch] $SkipBuild
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

. (Join-Path $PSScriptRoot 'dev-release.ps1')

$RepositoryRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path
$OutputDirectory = Resolve-ReleasePath -RepositoryRoot $RepositoryRoot -Path $OutputDirectory
Push-Location $RepositoryRoot
try {
    & git diff --quiet HEAD --
    if ($LASTEXITCODE -ne 0) {
        throw 'The stable release requires a clean tracked checkout.'
    }

    $commit = & git rev-parse HEAD
    $tagCommit = & git rev-parse "$ReleaseTag^{commit}" 2>$null
    if ($LASTEXITCODE -ne 0 -or $tagCommit -cne $commit) {
        throw "The release tag '$ReleaseTag' must name the current commit."
    }

    if (-not $SkipBuild) {
        $oldChannel = $env:SOLSTICE_BUILD_CHANNEL
        $hadChannel = Test-Path Env:SOLSTICE_BUILD_CHANNEL
        $env:SOLSTICE_BUILD_CHANNEL = 'Stable'
        try {
            & (Join-Path $PSScriptRoot '..\dev.ps1') all -Preset x64-release
            if ($LASTEXITCODE -ne 0) {
                throw "The x64 release build failed with exit code $LASTEXITCODE."
            }
        } finally {
            if ($hadChannel) {
                $env:SOLSTICE_BUILD_CHANNEL = $oldChannel
            } else {
                Remove-Item Env:SOLSTICE_BUILD_CHANNEL -ErrorAction SilentlyContinue
            }
        }
    }

    & (Join-Path $PSScriptRoot 'package.ps1') `
        -BuildDirectory $BuildDirectory `
        -ReleaseTag $ReleaseTag `
        -OutputDirectory $OutputDirectory `
        -RepositoryRoot $RepositoryRoot `
        -Sign
    if ($LASTEXITCODE -ne 0) {
        throw "The signed stable package failed with exit code $LASTEXITCODE."
    }

    $version = & (Join-Path $PSScriptRoot 'validate.ps1') `
        -ReleaseTag $ReleaseTag -RepositoryRoot $RepositoryRoot
    $notesPath = Join-Path $OutputDirectory `
        "Solstice-$version-release-notes.md"
    $artifacts = @(
        "Solstice-$version-windows-x64.zip"
        "Solstice-$version-windows-x64.zip.sha256"
        "Solstice-$version-windows-x64-setup.exe"
        "Solstice-$version-windows-x64-setup.exe.sha256"
        "Solstice-$version-source.zip"
    ) | ForEach-Object { Join-Path $OutputDirectory $_ }

    & gh auth status
    if ($LASTEXITCODE -ne 0) {
        throw 'GitHub CLI is not authenticated.'
    }

    Assert-RemoteTagCommit `
        -RepositoryRoot $RepositoryRoot `
        -ReleaseTag $ReleaseTag `
        -Commit $commit

    & gh release create $ReleaseTag --repo sabbour/solstice --verify-tag `
        --title "Solstice $version" --notes-file $notesPath --draft
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot create the draft stable release (exit code $LASTEXITCODE)."
    }
    & gh release upload $ReleaseTag @artifacts --repo sabbour/solstice
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot upload the stable release assets (exit code $LASTEXITCODE)."
    }
    & gh release edit $ReleaseTag --repo sabbour/solstice --draft=false
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot publish the stable release (exit code $LASTEXITCODE)."
    }
} finally {
    Pop-Location
}
