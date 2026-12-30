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

$RepositoryRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path
$OutputDirectory = Resolve-ReleasePath -RepositoryRoot $RepositoryRoot -Path $OutputDirectory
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
        Invoke-DevBuild `
            -BuildScript (Join-Path $PSScriptRoot '..\dev.ps1') `
            -RepositoryRoot $RepositoryRoot
    }

    & (Join-Path $PSScriptRoot 'package.ps1') `
        -BuildDirectory $BuildDirectory `
        -ReleaseTag dev `
        -OutputDirectory $OutputDirectory `
        -RepositoryRoot $RepositoryRoot `
        -DevBuild `
        -TestDevBuild:(-not $SkipBuild) `
        -Sign
    if ($LASTEXITCODE -ne 0) {
        throw "The dev package failed with exit code $LASTEXITCODE."
    }

    Publish-DevRelease `
        -RepositoryRoot $RepositoryRoot `
        -OutputDirectory $OutputDirectory `
        -Commit $commit
}
finally {
    Pop-Location
}
