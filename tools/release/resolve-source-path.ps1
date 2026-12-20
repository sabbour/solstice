[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string] $BuildDirectory,

    [Parameter(Mandatory)]
    [ValidateSet('JUCE', 'DOCTEST', 'ONNXRUNTIME')]
    [string] $Dependency
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$fallbackPath = Join-Path $BuildDirectory "_deps\$($Dependency.ToLowerInvariant())-src"
$cachePath = Join-Path $BuildDirectory 'CMakeCache.txt'
if (-not (Test-Path -LiteralPath $cachePath -PathType Leaf)) {
    Write-Output $fallbackPath
    exit
}

$cacheKey = "FETCHCONTENT_SOURCE_DIR_$Dependency"
$cacheLine = Get-Content -LiteralPath $cachePath |
    Where-Object { $_ -match "^$([regex]::Escape($cacheKey))(:[^=]+)?=" } |
    Select-Object -First 1
if ($null -eq $cacheLine) {
    Write-Output $fallbackPath
    exit
}

$configuredPath = $cacheLine.Substring($cacheLine.IndexOf('=') + 1).Trim()
if ([string]::IsNullOrWhiteSpace($configuredPath)) {
    Write-Output $fallbackPath
    exit
}

Write-Output $configuredPath
