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

        # CMake starts the exe. Defender ASR can block Windows PowerShell
        # when it starts a new unsigned exe.
        & $CMake -E env -- $executable --version-file $versionFile
        if ($LASTEXITCODE -ne 0)
        {
            throw "$name returned version exit code $LASTEXITCODE."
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

function Get-TrackedTree
{
    $diff = @(& git -C $SourceDirectory diff --binary --no-ext-diff HEAD --)
    if ($LASTEXITCODE -ne 0)
    {
        throw "Git diff failed with exit code $LASTEXITCODE."
    }

    return [string]::Join("`n", $diff)
}

# XtaCache can hold the copies from a recent run. A later run removes them.
Get-ChildItem -LiteralPath $OutputDirectory -Directory -Filter "run-*" -ErrorAction SilentlyContinue |
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
$runDirectory = Join-Path $OutputDirectory ("run-" + [Guid]::NewGuid().ToString("N"))

$trackedTreeBefore = Get-TrackedTree
$package = Get-Content -Raw -LiteralPath $PackageJson | ConvertFrom-Json
$version = [string] $package.version
$restoreBuild = $false
Remove-Item Env:SOLSTICE_VERSION_OVERRIDE -ErrorAction SilentlyContinue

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
    $restoreBuild = $true

    $env:SOLSTICE_VERSION_OVERRIDE = $refreshVersion
    Invoke-CMake @(
        "-S", $SourceDirectory,
        "-B", $BuildDirectory)
    Invoke-CMake @(
        "--build", $BuildDirectory,
        "--target", "Solstice", "solstice-component-gallery")
    Test-NativeVersion $refreshVersion
}
finally
{
    Remove-Item Env:SOLSTICE_VERSION_OVERRIDE -ErrorAction SilentlyContinue
    if ($restoreBuild)
    {
        Invoke-CMake @("-S", $SourceDirectory, "-B", $BuildDirectory)
        Invoke-CMake @(
            "--build", $BuildDirectory,
            "--target", "Solstice", "solstice-component-gallery")
    }

    $trackedTreeAfter = Get-TrackedTree
    if ($trackedTreeAfter -ne $trackedTreeBefore)
    {
        throw "The native version test changed a tracked file."
    }
}
