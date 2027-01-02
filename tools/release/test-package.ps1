[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string] $BuildDirectory,

    [Parameter(Mandatory)]
    [string] $ReleaseTag,

    [Parameter(Mandatory)]
    [string] $OutputDirectory,

    [string] $RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,

    [string] $ChangelogPath = (Join-Path $RepositoryRoot 'CHANGELOG.md'),

    [switch] $InjectExtraFile,

    [switch] $DevBuild
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

. (Join-Path $PSScriptRoot 'dev-release.ps1')

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$RepositoryRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path
$BuildDirectory = Resolve-ReleasePath -RepositoryRoot $RepositoryRoot -Path $BuildDirectory
$OutputDirectory = Resolve-ReleasePath -RepositoryRoot $RepositoryRoot -Path $OutputDirectory
$packageArguments = @{
    BuildDirectory = $BuildDirectory
    ReleaseTag = $ReleaseTag
    OutputDirectory = $OutputDirectory
    RepositoryRoot = $RepositoryRoot
    ChangelogPath = $ChangelogPath
    DevBuild = $DevBuild
}
if ($InjectExtraFile) {
    $packageArguments.InjectExtraFile = $true
}

$artifacts = @(& (Join-Path $PSScriptRoot 'package.ps1') @packageArguments)
$version = & (Join-Path $PSScriptRoot 'validate.ps1') `
    -ReleaseTag $ReleaseTag `
    -RepositoryRoot $RepositoryRoot `
    -ChangelogPath $ChangelogPath `
    -DevBuild:$DevBuild

$expectedArtifacts = @(Get-ReleaseNames $version) + "Solstice-$version-release-notes.md"
foreach ($artifact in $expectedArtifacts) {
    if (-not (Test-Path -LiteralPath (Join-Path $OutputDirectory $artifact) -PathType Leaf)) {
        throw "Expected release artifact was not produced: $artifact"
    }
}

if ($DevBuild) {
    $commit = & git -C $RepositoryRoot rev-parse HEAD
    if ($LASTEXITCODE -ne 0) {
        throw 'Cannot read the Solstice commit.'
    }
    $notes = Get-Content -Raw -LiteralPath (Join-Path $OutputDirectory 'Solstice-dev-release-notes.md')
    if ($notes -notmatch "Commit: $commit") {
        throw 'The dev release notes do not identify the packaged commit.'
    }
    if (-not $notes.Contains('[Download the source code (ZIP)](https://github.com/sabbour/solstice/archive/refs/tags/dev.zip)')) {
        throw 'The dev release notes do not link to the GitHub tag archive.'
    }
    if (-not $notes.Contains("https://github.com/sabbour/solstice/archive/$commit.zip") `
            -or $notes -cnotmatch 'https://github\.com/juce-framework/JUCE/archive/[0-9a-f]{40}\.zip' `
            -or $notes -cnotmatch 'https://github\.com/doctest/doctest/archive/[0-9a-f]{40}\.zip' `
            -or $notes.Contains('Solstice-dev-source.zip')) {
        throw 'The dev release notes do not identify the exact installer source and dependency revisions.'
    }
}

foreach ($checksum in ($expectedArtifacts | Where-Object { $_.EndsWith('.sha256') })) {
    $file = $checksum.Replace('.sha256','')
    $path = Join-Path $OutputDirectory $file
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ((Get-Content -Raw -LiteralPath "$path.sha256").Trim() -cne "$hash  $file") {
        throw "The release checksum does not match: $file"
    }
}

$installerScript = Get-Content -Raw -LiteralPath `
    (Join-Path $PSScriptRoot 'solstice.iss')
$installerRequirements = @(
    'PrivilegesRequired=lowest'
    'PrivilegesRequiredOverridesAllowed=dialog'
    'Name: "installvst3"'
    'DestDir: "{commoncf64}\VST3\Solstice.vst3"'
    'Tasks: installvst3; Check: IsAdminInstallMode'
    'Source: "{#StageDir}\onnxruntime.dll"; DestDir: "{app}"'
    'Source: "{#StageDir}\msvcp140.dll"; DestDir: "{app}"'
    'Source: "{#StageDir}\msvcp140_1.dll"; DestDir: "{app}"'
    'Source: "{#StageDir}\vcruntime140.dll"; DestDir: "{app}"'
    'Source: "{#StageDir}\vcruntime140_1.dll"; DestDir: "{app}"'
    'Source: "{#StageDir}\prism\note-model.json"; DestDir: "{app}\prism"'
    'Source: "{#StageDir}\prism\muscriptor_worker.py"; DestDir: "{app}\prism"'
    'Source: "{#StageDir}\prism\factory-match-model.json"; DestDir: "{app}\prism"'
    'Source: "{#StageDir}\prism\factory-match-labels.json"; DestDir: "{app}\prism"'
    'Source: "{#StageDir}\prism\model.onnx"; DestDir: "{app}\prism"'
    'Source: "{#StageDir}\prism\separation-model.json"; DestDir: "{app}\prism"'
    'ChangesAssociations=yes'
    'Subkey: "Software\Classes\.equatorpreset"; ValueType: string; ValueName: ""; ValueData: "Solstice.EquatorPreset"'
    'Subkey: "Software\Classes\Solstice.EquatorPreset\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\Solstice.exe"" ""%1"""'
)
foreach ($requirement in $installerRequirements) {
    if (-not $installerScript.Contains($requirement)) {
        throw "The installer does not include a required rule: $requirement"
    }
    $scratchNames = @('scratch-match-model.json', 'scratch-match-manifest.json', 'scratch-model.onnx')
    if (Test-Path -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\scratch-match-model.json') -PathType Leaf) {
        foreach ($name in $scratchNames) {
            if (-not $installerScript.Contains("Source: `"{#StageDir}\prism\$name`"; DestDir: `"{app}\prism`"")) {
                throw "The installer does not include the bundled PRISM From scratch file: $name"
            }
        }
    }
}

if ($DevBuild) {
    # Dev ships the checked VST3 bundle through the installer only.
    Write-Output $artifacts
    return
}

$pluginSourceRoot = Join-Path $BuildDirectory 'src\plugin'
$pluginMatches = @(Get-ChildItem -LiteralPath $pluginSourceRoot -Recurse -Directory `
    -Filter 'Solstice.vst3')
if ($pluginMatches.Count -ne 1) {
    throw "Expected one source plug-in bundle. Found $($pluginMatches.Count)."
}
$pluginRelativeFiles = @(Get-ChildItem -LiteralPath $pluginMatches[0].FullName `
    -Recurse -File | ForEach-Object {
        $relativePath = [IO.Path]::GetRelativePath(
            $pluginMatches[0].FullName,
            $_.FullName).Replace('\', '/')
        "Solstice.vst3/$relativePath"
    } | Sort-Object)

$binaryArchivePath = Join-Path $OutputDirectory `
    "Solstice-$version-windows-x64.zip"
$archive = [IO.Compression.ZipFile]::OpenRead($binaryArchivePath)
try {
    foreach ($name in $scratchNames) {
        $present = $null -ne $archive.GetEntry("prism/$name")
        if ($present -ne (Test-Path -LiteralPath (Join-Path $RepositoryRoot "tools\prism\$name") -PathType Leaf)) {
            throw "The release ZIP does not match the PRISM From scratch delivery: $name"
        }
    }
    $archivePluginFiles = @($archive.Entries |
        Where-Object {
            -not [string]::IsNullOrEmpty($_.Name) `
                -and $_.FullName.StartsWith('Solstice.vst3/')
        } |
        Select-Object -ExpandProperty FullName |
        Sort-Object)
    $pluginDifference = Compare-Object -ReferenceObject $pluginRelativeFiles `
        -DifferenceObject $archivePluginFiles
    if ($pluginDifference) {
        throw 'The release ZIP does not contain the complete Solstice.vst3 bundle.'
    }

    $pluginEntry = $archive.GetEntry(
        'Solstice.vst3/Contents/x86_64-win/Solstice.vst3')
    if ($null -eq $pluginEntry) {
        throw 'The release ZIP does not contain the x64 VST3 binary.'
    }
    $stream = $pluginEntry.Open()
    try {
        $copy = New-Object IO.MemoryStream
        try {
            $stream.CopyTo($copy)
            $bytes = $copy.ToArray()
        } finally {
            $copy.Dispose()
        }
        if ($bytes.Length -lt 0x40 `
                -or $bytes[0] -ne 0x4D `
                -or $bytes[1] -ne 0x5A) {
            throw 'The VST3 binary in the release ZIP is not a Windows executable.'
        }
        $peOffset = [BitConverter]::ToUInt32($bytes, 0x3C)
        if ($peOffset -gt $bytes.Length - 6 `
                -or $bytes[$peOffset] -ne 0x50 `
                -or $bytes[$peOffset + 1] -ne 0x45) {
            throw 'The VST3 binary in the release ZIP has no valid PE header.'
        }
        $machine = [BitConverter]::ToUInt16($bytes, $peOffset + 4)
        if ($machine -ne 0x8664) {
            throw "The VST3 binary is not x64 (PE machine 0x$($machine.ToString('X4')))."
        }
    } finally {
        $stream.Dispose()
    }
} finally {
    $archive.Dispose()
}

Write-Output $artifacts
