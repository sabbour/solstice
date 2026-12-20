[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$resolver = Join-Path $PSScriptRoot 'resolve-source-path.ps1'
$testRoot = Join-Path $PSScriptRoot '.test-source-paths'

function Assert-Equal([string] $Expected, [string] $Actual, [string] $Message) {
    if ($Actual -cne $Expected) {
        throw "$Message Expected '$Expected'. Found '$Actual'."
    }
}

function Resolve-TestPath([string] $BuildDirectory, [string] $Dependency) {
    return & $resolver -BuildDirectory $BuildDirectory -Dependency $Dependency
}

Remove-Item -LiteralPath $testRoot -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $testRoot | Out-Null
try {
    $buildDirectory = Join-Path $testRoot 'build'
    New-Item -ItemType Directory -Path $buildDirectory | Out-Null

    foreach ($dependency in @('JUCE', 'DOCTEST', 'ONNXRUNTIME')) {
        Assert-Equal (Join-Path $buildDirectory `
            "_deps\$($dependency.ToLowerInvariant())-src") `
            (Resolve-TestPath $buildDirectory $dependency) `
            "A missing cache must use the default $dependency source path."
    }

    $configuredPaths = @{
        JUCE = Join-Path $testRoot 'shared\juce'
        DOCTEST = Join-Path $testRoot 'shared\doctest'
        ONNXRUNTIME = Join-Path $testRoot 'shared\onnxruntime'
    }
    $cacheLines = foreach ($dependency in $configuredPaths.Keys) {
        "FETCHCONTENT_SOURCE_DIR_${dependency}:PATH=$($configuredPaths[$dependency])"
    }
    Set-Content -LiteralPath (Join-Path $buildDirectory 'CMakeCache.txt') `
        -Value ($cacheLines | Sort-Object) -Encoding utf8
    foreach ($dependency in $configuredPaths.Keys) {
        Assert-Equal $configuredPaths[$dependency] `
            (Resolve-TestPath $buildDirectory $dependency) `
            "The configured $dependency source path must win."
    }

    $emptyCacheLines = foreach ($dependency in @('JUCE', 'DOCTEST', 'ONNXRUNTIME')) {
        "FETCHCONTENT_SOURCE_DIR_${dependency}:UNINITIALIZED="
    }
    Set-Content -LiteralPath (Join-Path $buildDirectory 'CMakeCache.txt') `
        -Value $emptyCacheLines -Encoding utf8
    foreach ($dependency in @('JUCE', 'DOCTEST', 'ONNXRUNTIME')) {
        Assert-Equal (Join-Path $buildDirectory `
            "_deps\$($dependency.ToLowerInvariant())-src") `
            (Resolve-TestPath $buildDirectory $dependency) `
            "An empty $dependency cache path must use the default source path."
    }

    $missingPath = Join-Path $testRoot 'missing\onnxruntime'
    Set-Content -LiteralPath (Join-Path $buildDirectory 'CMakeCache.txt') `
        -Value "FETCHCONTENT_SOURCE_DIR_ONNXRUNTIME:PATH=$missingPath" -Encoding utf8
    Assert-Equal $missingPath `
        (Resolve-TestPath $buildDirectory 'ONNXRUNTIME') `
        'A missing configured source path must not fall back.'
    if (Test-Path -LiteralPath (Join-Path $missingPath 'ThirdPartyNotices.txt') -PathType Leaf) {
        throw 'The missing-source fixture unexpectedly contains ONNX Runtime notices.'
    }
} finally {
    Remove-Item -LiteralPath $testRoot -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Output 'Dependency source path tests passed.'
