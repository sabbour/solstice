[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string] $ReleaseTag,

    [string] $RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,

    [string] $ChangelogPath = (Join-Path $RepositoryRoot 'CHANGELOG.md'),

    [switch] $DevBuild
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($DevBuild) {
    if ($ReleaseTag -cne 'dev') {
        throw "Dev builds must use the 'dev' release tag, not '$ReleaseTag'."
    }
    Write-Output 'dev'
    return
}

$packagePath = Join-Path $RepositoryRoot 'package.json'
$package = Get-Content -Raw -Path $packagePath | ConvertFrom-Json
$version = [string] $package.version

if ($version -notmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$') {
    throw "Package version '$version' is not a stable release version."
}
if ($ReleaseTag -cne "v$version") {
    throw "Release tag '$ReleaseTag' does not match package version '$version'."
}
if (-not (Test-Path -LiteralPath $ChangelogPath -PathType Leaf)) {
    throw "Changelog file was not found: $ChangelogPath"
}

$changelog = Get-Content -Raw -LiteralPath $ChangelogPath
$headingPattern = '(?m)^##\s+' + [regex]::Escape($version) + '\s*$'
if ($changelog -notmatch $headingPattern) {
    throw "CHANGELOG.md does not contain a '$version' section."
}

Write-Output $version
