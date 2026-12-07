param(
    [Parameter(Mandatory = $true)]
    [string] $PackageJson,
    [Parameter(Mandatory = $true)]
    [string] $SourceDirectory,
    [Parameter(Mandatory = $true)]
    [string] $BuildDirectory,
    [Parameter(Mandatory = $true)]
    [string] $CMake,
    [Parameter(Mandatory = $true)]
    [string] $OutputDirectory,
    [Parameter(Mandatory = $true)]
    [string] $Solstice,
    [Parameter(Mandatory = $true)]
    [string] $Gallery
)

$ErrorActionPreference = "Stop"

$versionPattern = '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?(\+[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?$'

function Invoke-CMake
{
    param([string[]] $Arguments)

    & $CMake @Arguments
    if ($LASTEXITCODE -ne 0)
    {
        throw "CMake failed with exit code $LASTEXITCODE."
    }
}

function Test-NativeVersion
{
    param([string] $ExpectedVersion)

    if ($ExpectedVersion -notmatch $versionPattern)
    {
        throw "Invalid package.json version: $ExpectedVersion"
    }

    $numericVersion = "{0}.{1}.{2}.0" -f $Matches[1], $Matches[2], $Matches[3]
    $checkDirectory = Join-Path $runDirectory ([Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Force -Path $checkDirectory | Out-Null

    foreach ($builtExecutable in @($Solstice, $Gallery))
    {
        # Run a copy so that the link step can write the built exe.
        # On ARM64 Windows, XtaCache holds a new x64 exe open after its first start.
        $executable = Join-Path $checkDirectory ([IO.Path]::GetFileName($builtExecutable))
        Copy-Item -LiteralPath $builtExecutable -Destination $executable
        $name = [IO.Path]::GetFileNameWithoutExtension($executable)
        $versionFile = Join-Path $checkDirectory "$name.txt"

        $process = Start-Process -FilePath $executable `
            -ArgumentList @("--version-file", "`"$versionFile`"") -Wait -PassThru
        if ($process.ExitCode -ne 0)
        {
            throw "$name returned version exit code $($process.ExitCode)."
        }

        $reportedVersion = Get-Content -Raw -LiteralPath $versionFile
        if ($reportedVersion -ne $ExpectedVersion)
        {
            throw "$name reported '$reportedVersion'. Expected '$ExpectedVersion'."
        }

        $resource = [Diagnostics.FileVersionInfo]::GetVersionInfo($executable)
        $fileVersion = "{0}.{1}.{2}.{3}" -f `
            $resource.FileMajorPart,
            $resource.FileMinorPart,
            $resource.FileBuildPart,
            $resource.FilePrivatePart
        if ($fileVersion -ne $numericVersion)
        {
            throw "$name has file version '$fileVersion'. Expected '$numericVersion'."
        }

        Remove-Item -LiteralPath $versionFile -Force
    }
}

# XtaCache can hold the copies from a recent run. A later run removes them.
Get-ChildItem -LiteralPath $OutputDirectory -Directory -Filter "run-*" -ErrorAction SilentlyContinue |
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
$runDirectory = Join-Path $OutputDirectory ("run-" + [Guid]::NewGuid().ToString("N"))

$originalBytes = [IO.File]::ReadAllBytes($PackageJson)
$originalText = [Text.Encoding]::UTF8.GetString($originalBytes)
$package = $originalText | ConvertFrom-Json
$version = [string] $package.version
$restoreBuild = $false

try
{
    Test-NativeVersion $version

    if ($version -notmatch $versionPattern)
    {
        throw "Invalid package.json version: $version"
    }

    $patch = [int] $Matches[3]
    $patch = if ($patch -lt 65535) { $patch + 1 } else { $patch - 1 }
    $refreshVersion = "{0}.{1}.{2}-resource-refresh.1" -f `
        $Matches[1], $Matches[2], $patch
    $fieldPattern = '("version"\s*:\s*")[^"]+(")'
    $evaluator = [Text.RegularExpressions.MatchEvaluator] {
        param($match)
        $match.Groups[1].Value + $refreshVersion + $match.Groups[2].Value
    }
    $refreshText = ([regex] $fieldPattern).Replace($originalText, $evaluator, 1)
    [IO.File]::WriteAllBytes(
        $PackageJson,
        [Text.Encoding]::UTF8.GetBytes($refreshText))
    $restoreBuild = $true

    Invoke-CMake @("-S", $SourceDirectory, "-B", $BuildDirectory)
    Invoke-CMake @(
        "--build", $BuildDirectory,
        "--target", "Solstice", "solstice-component-gallery")
    Test-NativeVersion $refreshVersion
}
finally
{
    [IO.File]::WriteAllBytes($PackageJson, $originalBytes)
    if ($restoreBuild)
    {
        Invoke-CMake @("-S", $SourceDirectory, "-B", $BuildDirectory)
        Invoke-CMake @(
            "--build", $BuildDirectory,
            "--target", "Solstice", "solstice-component-gallery")
    }
}
