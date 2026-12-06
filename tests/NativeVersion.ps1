param(
    [Parameter(Mandatory = $true)]
    [string] $PackageJson,
    [Parameter(Mandatory = $true)]
    [string] $OutputDirectory,
    [Parameter(Mandatory = $true)]
    [string] $Solstice,
    [Parameter(Mandatory = $true)]
    [string] $Gallery
)

$ErrorActionPreference = "Stop"

$package = Get-Content -Raw -LiteralPath $PackageJson | ConvertFrom-Json
$version = [string] $package.version
$versionPattern = '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?(\+[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?$'
if ($version -notmatch $versionPattern)
{
    throw "Invalid package.json version: $version"
}

$numericVersion = "{0}.{1}.{2}.0" -f $Matches[1], $Matches[2], $Matches[3]
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null

foreach ($executable in @($Solstice, $Gallery))
{
    $name = [IO.Path]::GetFileNameWithoutExtension($executable)
    $versionFile = Join-Path $OutputDirectory "$name.txt"
    Remove-Item -LiteralPath $versionFile -Force -ErrorAction SilentlyContinue

    $process = Start-Process -FilePath $executable `
        -ArgumentList @("--version-file", "`"$versionFile`"") -Wait -PassThru
    if ($process.ExitCode -ne 0)
    {
        throw "$name returned version exit code $($process.ExitCode)."
    }

    $reportedVersion = Get-Content -Raw -LiteralPath $versionFile
    if ($reportedVersion -ne $version)
    {
        throw "$name reported '$reportedVersion'. Expected '$version'."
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
