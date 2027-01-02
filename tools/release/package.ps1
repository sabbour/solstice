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

    [switch] $Sign,

    [switch] $SkipInstaller,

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
Assert-ReleaseOutputDirectory -RepositoryRoot $RepositoryRoot -OutputDirectory $OutputDirectory
$version = & (Join-Path $PSScriptRoot 'validate.ps1') `
    -ReleaseTag $ReleaseTag `
    -RepositoryRoot $RepositoryRoot `
    -ChangelogPath $ChangelogPath `
    -DevBuild:$DevBuild
$commit = & git -C $RepositoryRoot rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $commit -cnotmatch '^[0-9a-f]{40}$') {
    throw 'Cannot read the full Solstice commit.'
}
$expectedChannel = if ($DevBuild) { 'Dev' } else { 'Stable' }
$package = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'package.json') |
    ConvertFrom-Json
$nativeVersion = [string] $package.version

$BuildDirectory = (Resolve-Path -LiteralPath $BuildDirectory).Path
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$finalOutputDirectory = $OutputDirectory
$OutputDirectory = Join-Path $finalOutputDirectory ('.solstice-package-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $OutputDirectory | Out-Null
try {

# Prefer src\app so build-tree test or staging copies do not trigger a duplicate match.
$appSearchRoot = Join-Path $BuildDirectory 'src\app'
if (-not (Test-Path -LiteralPath $appSearchRoot -PathType Container)) {
    $appSearchRoot = $BuildDirectory
}
$appMatches = @(Get-ChildItem -LiteralPath $appSearchRoot -Recurse -File `
    -Filter 'Solstice.exe')
if ($appMatches.Count -ne 1) {
    throw "Expected one Solstice.exe under '$BuildDirectory'. Found $($appMatches.Count)."
}
$appPath = $appMatches[0].FullName
$helperPath = Join-Path $appMatches[0].DirectoryName 'solstice-setup-helper.exe'
if (-not (Test-Path -LiteralPath $helperPath -PathType Leaf)) {
    throw "The setup helper is not next to Solstice.exe: $helperPath"
}
$crashHelperPath = Join-Path $appMatches[0].DirectoryName 'solstice-crash-helper.exe'
if (-not (Test-Path -LiteralPath $crashHelperPath -PathType Leaf)) {
    throw "The crash helper is not next to Solstice.exe: $crashHelperPath"
}
$pluginSearchRoot = Join-Path $BuildDirectory 'src\plugin'
if (-not (Test-Path -LiteralPath $pluginSearchRoot -PathType Container)) {
    throw "The plug-in output directory was not found: $pluginSearchRoot"
}
$pluginMatches = @(Get-ChildItem -LiteralPath $pluginSearchRoot -Recurse -Directory `
    -Filter 'Solstice.vst3')
if ($pluginMatches.Count -ne 1) {
    throw "Expected one Solstice.vst3 bundle under '$pluginSearchRoot'. Found $($pluginMatches.Count)."
}
$pluginBundlePath = $pluginMatches[0].FullName
$pluginBinaryPath = Join-Path $pluginBundlePath `
    'Contents\x86_64-win\Solstice.vst3'
if (-not (Test-Path -LiteralPath $pluginBinaryPath -PathType Leaf)) {
    throw "The x64 VST3 binary was not found in the bundle: $pluginBinaryPath"
}

function Assert-X64Pe([string] $Path, [switch] $AllowVcRuntime) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 0x40 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
        throw "File is not a Windows executable: $Path"
    }
    $peOffset = [BitConverter]::ToUInt32($bytes, 0x3C)
    if ($peOffset -gt $bytes.Length - 6 `
            -or $bytes[$peOffset] -ne 0x50 `
            -or $bytes[$peOffset + 1] -ne 0x45) {
        throw "File does not have a valid PE header: $Path"
    }
    $machine = [BitConverter]::ToUInt16($bytes, $peOffset + 4)
    if ($machine -ne 0x8664) {
        throw "File is not x64 (PE machine 0x$($machine.ToString('X4'))): $Path"
    }

    # A new Windows installation has no Visual C++ runtime, so the binaries must not import it.
    $sectionCount = [BitConverter]::ToUInt16($bytes, $peOffset + 6)
    $optionalHeader = $peOffset + 24
    $sectionTable = $optionalHeader + [BitConverter]::ToUInt16($bytes, $peOffset + 20)
    $toOffset = {
        param([uint32] $Rva)
        for ($index = 0; $index -lt $sectionCount; ++$index) {
            $section = $sectionTable + 40 * $index
            $start = [BitConverter]::ToUInt32($bytes, $section + 12)
            $size = [Math]::Max([BitConverter]::ToUInt32($bytes, $section + 8),
                [BitConverter]::ToUInt32($bytes, $section + 16))
            if ($Rva -ge $start -and $Rva -lt $start + $size) {
                return $Rva - $start + [BitConverter]::ToUInt32($bytes, $section + 20)
            }
        }
        throw "An import RVA is outside the sections: $Path"
    }
    $importRva = [BitConverter]::ToUInt32($bytes, $optionalHeader + 120)
    if ($importRva -eq 0) {
        return
    }
    for ($descriptor = & $toOffset $importRva; ; $descriptor += 20) {
        $nameRva = [BitConverter]::ToUInt32($bytes, $descriptor + 12)
        if ($nameRva -eq 0) {
            break
        }
        $nameOffset = & $toOffset $nameRva
        $nameEnd = [Array]::IndexOf($bytes, [byte] 0, [int] $nameOffset)
        $name = [Text.Encoding]::ASCII.GetString($bytes, $nameOffset, $nameEnd - $nameOffset)
        if (-not $AllowVcRuntime `
                -and $name -match '^(msvcp|vcruntime|concrt|vcomp)\d') {
            throw "File needs the Visual C++ runtime ($name): $Path"
        }
    }
}

Assert-X64Pe $appPath
Assert-X64Pe $helperPath
Assert-X64Pe $crashHelperPath
Assert-X64Pe $pluginBinaryPath
$onnxRuntimePath = Join-Path (Split-Path -Parent $appPath) 'onnxruntime.dll'
if (-not (Test-Path -LiteralPath $onnxRuntimePath -PathType Leaf)) {
    throw "The ONNX Runtime DLL is not next to Solstice.exe: $onnxRuntimePath"
}
Assert-X64Pe $onnxRuntimePath -AllowVcRuntime
$vcRuntimeNames = @(
    'msvcp140.dll'
    'msvcp140_1.dll'
    'vcruntime140.dll'
    'vcruntime140_1.dll'
)
foreach ($runtimeName in $vcRuntimeNames) {
    $runtimePath = Join-Path (Split-Path -Parent $appPath) $runtimeName
    if (-not (Test-Path -LiteralPath $runtimePath -PathType Leaf)) {
        throw "A Visual C++ runtime DLL is not next to Solstice.exe: $runtimePath"
    }
    Assert-X64Pe $runtimePath -AllowVcRuntime
}

$stagePath = Join-Path $OutputDirectory '.binary-stage'
New-Item -ItemType Directory -Path $stagePath | Out-Null

Copy-Item -LiteralPath $appPath -Destination (Join-Path $stagePath 'Solstice.exe')
Copy-Item -LiteralPath $helperPath -Destination (Join-Path $stagePath 'solstice-setup-helper.exe')
Copy-Item -LiteralPath $crashHelperPath -Destination (Join-Path $stagePath 'solstice-crash-helper.exe')
Copy-Item -LiteralPath $onnxRuntimePath -Destination (Join-Path $stagePath 'onnxruntime.dll')
foreach ($runtimeName in $vcRuntimeNames) {
    Copy-Item -LiteralPath (Join-Path (Split-Path -Parent $appPath) $runtimeName) `
        -Destination (Join-Path $stagePath $runtimeName)
}
Copy-Item -LiteralPath $pluginBundlePath `
    -Destination (Join-Path $stagePath 'Solstice.vst3') -Recurse
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'LICENSE') `
    -Destination (Join-Path $stagePath 'LICENSE')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'THIRD_PARTY_NOTICES.md') `
    -Destination (Join-Path $stagePath 'THIRD_PARTY_NOTICES.md')
# PRISM reads the tool and model lists from the prism folder next to Solstice.exe.
$prismStagePath = Join-Path $stagePath 'prism'
New-Item -ItemType Directory -Path $prismStagePath | Out-Null
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\youtube-tools.json') `
    -Destination (Join-Path $prismStagePath 'youtube-tools.json')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\separation-model.json') `
    -Destination (Join-Path $prismStagePath 'separation-model.json')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\note-model.json') `
    -Destination (Join-Path $prismStagePath 'note-model.json')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\muscriptor_worker.py') `
    -Destination (Join-Path $prismStagePath 'muscriptor_worker.py')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\factory-match-model.json') `
    -Destination (Join-Path $prismStagePath 'factory-match-model.json')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\factory-match-labels.json') `
    -Destination (Join-Path $prismStagePath 'factory-match-labels.json')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\model.onnx') `
    -Destination (Join-Path $prismStagePath 'model.onnx')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\deformer-runtime.json') `
    -Destination (Join-Path $prismStagePath 'deformer-runtime.json')
Copy-Item -LiteralPath (Join-Path $RepositoryRoot 'tools\prism\deformer_worker.py') `
    -Destination (Join-Path $prismStagePath 'deformer_worker.py')
& (Join-Path $PSScriptRoot 'verify-prism-factory-model.ps1') -Directory $prismStagePath
$scratchNames = @('scratch-match-model.json', 'scratch-match-manifest.json', 'scratch-model.onnx')
$scratchSource = Join-Path $RepositoryRoot 'tools\prism'
$scratchPin = Join-Path $scratchSource $scratchNames[0]
$scratchBundled = Test-Path -LiteralPath $scratchPin -PathType Leaf
if ($scratchBundled) {
    foreach ($name in $scratchNames) {
        Copy-Item -LiteralPath (Join-Path $scratchSource $name) -Destination (Join-Path $prismStagePath $name)
    }
    & python (Join-Path $RepositoryRoot 'tools\prism\scratch_delivery.py') verify --directory $prismStagePath
    if ($LASTEXITCODE -ne 0) {
        throw 'The bundled PRISM From scratch model failed verification.'
    }
} elseif (@($scratchNames | Where-Object { Test-Path -LiteralPath (Join-Path $scratchSource $_) -PathType Leaf }).Count -ne 0) {
    throw 'The PRISM From scratch model files exist without their delivery pin.'
}

$sourcePathResolver = Join-Path $PSScriptRoot 'resolve-source-path.ps1'
$juceSourcePath = & $sourcePathResolver `
    -BuildDirectory $BuildDirectory -Dependency JUCE
$doctestSourcePath = & $sourcePathResolver `
    -BuildDirectory $BuildDirectory -Dependency DOCTEST
if ($DevBuild) {
    $sourceCommits = @(
        foreach ($path in @($juceSourcePath, $doctestSourcePath)) {
            if (-not (Test-Path -LiteralPath (Join-Path $path '.git'))) {
                throw "Cannot identify the Git revision of the pinned source at '$path'."
            }
            $revision = & git -C $path rev-parse HEAD
            if ($LASTEXITCODE -ne 0) {
                throw "Cannot read the pinned source at '$path'."
            }
            $revision
        }
    )
    $devSourceNotes = Get-DevSourceNotes $commit $sourceCommits[0] $sourceCommits[1]
    Add-Content -LiteralPath (Join-Path $stagePath 'THIRD_PARTY_NOTICES.md') `
        -Value "`n## Source for this Dev installer`n`n$devSourceNotes" -Encoding utf8
}
$onnxRuntimeSourcePath = & $sourcePathResolver `
    -BuildDirectory $BuildDirectory -Dependency ONNXRUNTIME
$licensesPath = Join-Path $stagePath 'licenses'
New-Item -ItemType Directory -Path $licensesPath | Out-Null

$licenseCopies = @(
    @{
        Source = Join-Path $RepositoryRoot 'licenses\AGPL-3.0.txt'
        Name = 'AGPL-3.0.txt'
    }
    @{
        Source = Join-Path $RepositoryRoot 'licenses\GPL-3.0.txt'
        Name = 'GPL-3.0.txt'
    }
    @{
        Source = Join-Path $RepositoryRoot 'assets\fonts\RedHatDisplay\OFL.txt'
        Name = 'Red-Hat-Display-OFL.txt'
    }
    @{
        Source = Join-Path $RepositoryRoot 'licenses\ONNX-RUNTIME-MIT.txt'
        Name = 'ONNX-RUNTIME-MIT.txt'
    }
    @{
        Source = Join-Path $onnxRuntimeSourcePath 'ThirdPartyNotices.txt'
        Name = 'ONNX-RUNTIME-ThirdPartyNotices.txt'
    }
    @{
        Source = Join-Path $RepositoryRoot 'licenses\HTDEMUCS-6S-MIT.txt'
        Name = 'HTDEMUCS-6S-MIT.txt'
    }
    @{
        Source = Join-Path $RepositoryRoot 'licenses\VISUAL-CPP-2022-REDIST.txt'
        Name = 'VISUAL-CPP-2022-REDIST.txt'
    }
    @{
        Source = Join-Path $juceSourcePath 'LICENSE.md'
        Name = 'JUCE-LICENSE.md'
    }
    @{
        Source = Join-Path $juceSourcePath 'modules\juce_audio_processors\format_types\VST3_SDK\LICENSE.txt'
        Name = 'JUCE-VST3-SDK-LICENSE.txt'
    }
    @{
        Source = Join-Path $juceSourcePath 'modules\juce_graphics\image_formats\jpglib\README'
        Name = 'JUCE-IJG-README.txt'
    }
    @{
        Source = Join-Path $juceSourcePath 'modules\juce_graphics\image_formats\pnglib\LICENSE'
        Name = 'JUCE-libpng-LICENSE.txt'
    }
    @{
        Source = Join-Path $juceSourcePath 'modules\juce_core\zip\zlib\LICENSE'
        Name = 'JUCE-zlib-LICENSE.txt'
    }
    @{
        Source = Join-Path $juceSourcePath 'modules\juce_graphics\fonts\harfbuzz\COPYING'
        Name = 'JUCE-HarfBuzz-COPYING.txt'
    }
    @{
        Source = Join-Path $juceSourcePath 'modules\juce_graphics\unicode\sheenbidi\LICENSE'
        Name = 'JUCE-SheenBidi-LICENSE.txt'
    }
)
foreach ($licenseCopy in $licenseCopies) {
    if (-not (Test-Path -LiteralPath $licenseCopy.Source -PathType Leaf)) {
        throw "Required license text was not found: $($licenseCopy.Source)"
    }
    Copy-Item -LiteralPath $licenseCopy.Source `
        -Destination (Join-Path $licensesPath $licenseCopy.Name)
}

$startGuide = @'
Extract the files to one folder.
Keep Solstice.exe, both helper executables, the DLL files, and the prism folder
in the same folder.
To install the VST3 manually, copy the complete Solstice.vst3 bundle to the
64-bit Common Files\VST3 folder.
Start Solstice.exe.

Solstice opens SYNTH with the built-in init MPE preset. ROLI software is optional.
'@
Set-Content -LiteralPath (Join-Path $stagePath 'START-HERE.txt') `
    -Value $startGuide -Encoding utf8

$pluginFiles = @(Get-ChildItem -LiteralPath $pluginBundlePath -Recurse -File |
    ForEach-Object {
        $relativePath = [IO.Path]::GetRelativePath(
            $pluginBundlePath,
            $_.FullName).Replace('\', '/')
        "Solstice.vst3/$relativePath"
    })
$expectedFiles = @(
    'LICENSE'
    'Solstice.exe'
    'START-HERE.txt'
    'THIRD_PARTY_NOTICES.md'
    'licenses/HTDEMUCS-6S-MIT.txt'
    'licenses/ONNX-RUNTIME-MIT.txt'
    'licenses/ONNX-RUNTIME-ThirdPartyNotices.txt'
    'licenses/VISUAL-CPP-2022-REDIST.txt'
    'licenses/AGPL-3.0.txt'
    'licenses/GPL-3.0.txt'
    'licenses/JUCE-HarfBuzz-COPYING.txt'
    'licenses/JUCE-IJG-README.txt'
    'licenses/JUCE-LICENSE.md'
    'licenses/JUCE-SheenBidi-LICENSE.txt'
    'licenses/JUCE-VST3-SDK-LICENSE.txt'
    'licenses/JUCE-libpng-LICENSE.txt'
    'licenses/JUCE-zlib-LICENSE.txt'
    'licenses/Red-Hat-Display-OFL.txt'
    'onnxruntime.dll'
    'msvcp140.dll'
    'msvcp140_1.dll'
    'prism/deformer-runtime.json'
    'prism/deformer_worker.py'
    'prism/note-model.json'
    'prism/muscriptor_worker.py'
    'prism/factory-match-model.json'
    'prism/factory-match-labels.json'
    'prism/model.onnx'
    'prism/separation-model.json'
    'prism/youtube-tools.json'
    'solstice-crash-helper.exe'
    'solstice-setup-helper.exe'
    'vcruntime140.dll'
    'vcruntime140_1.dll'
) + $pluginFiles
if ($scratchBundled) {
    $expectedFiles += @($scratchNames | ForEach-Object { "prism/$_" })
}
$expectedFiles = @($expectedFiles | Sort-Object)
$actualFiles = @((Get-ChildItem -LiteralPath $stagePath -Recurse -File |
    ForEach-Object {
        [IO.Path]::GetRelativePath($stagePath, $_.FullName).Replace('\', '/')
    }) | Sort-Object)
$fileDifference = Compare-Object -ReferenceObject $expectedFiles `
    -DifferenceObject $actualFiles
if ($fileDifference) {
    $differenceText = $fileDifference |
        ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" }
    throw "Package file list changed:`n$($differenceText -join "`n")"
}

# Sign the staged binaries before creating either package.
if ($Sign) {
    $signScript = Join-Path $PSScriptRoot 'sign.ps1'
    & $signScript -Path @(
        (Join-Path $stagePath 'Solstice.exe')
        (Join-Path $stagePath 'solstice-setup-helper.exe')
        (Join-Path $stagePath 'solstice-crash-helper.exe')
        (Join-Path $stagePath 'Solstice.vst3\Contents\x86_64-win\Solstice.vst3')
    )
}

& (Join-Path $PSScriptRoot 'assert-build-stamp.ps1') `
    -Executable (Join-Path $stagePath 'Solstice.exe') `
    -Channel $expectedChannel `
    -Version $nativeVersion `
    -Commit $commit `
    -OutputDirectory $OutputDirectory

if (-not $DevBuild) {
$binaryArchiveName = "Solstice-$version-windows-x64.zip"
$binaryArchivePath = Join-Path $OutputDirectory $binaryArchiveName
[IO.Compression.ZipFile]::CreateFromDirectory(
    $stagePath,
    $binaryArchivePath,
    [IO.Compression.CompressionLevel]::Optimal,
    $false)

if ($InjectExtraFile) {
    $archive = [IO.Compression.ZipFile]::Open(
        $binaryArchivePath,
        [IO.Compression.ZipArchiveMode]::Update)
    try {
        $entry = $archive.CreateEntry('unexpected.txt')
        $writer = New-Object IO.StreamWriter($entry.Open())
        try {
            $writer.Write('This file proves the ZIP allowlist check.')
        } finally {
            $writer.Dispose()
        }
    } finally {
        $archive.Dispose()
    }
}

Assert-ReleaseZip $binaryArchivePath $expectedFiles

$hash = (Get-FileHash -LiteralPath $binaryArchivePath `
    -Algorithm SHA256).Hash.ToLowerInvariant()
$checksumPath = "$binaryArchivePath.sha256"
Set-Content -LiteralPath $checksumPath `
    -Value "$hash  $binaryArchiveName" -Encoding ascii
}

$installerName = $null
$installerChecksumPath = $null
if (-not $SkipInstaller) {
    $isccCmd = Get-Command iscc -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
    if (-not $isccCmd) {
        $isccCandidates = @(
            "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
            "${env:ProgramFiles}\Inno Setup 6\ISCC.exe"
            "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
        )
        $isccCmd = $isccCandidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    }
    if (-not $isccCmd) {
        throw 'Inno Setup 6 (ISCC.exe) was not found. Install JRSoftware.InnoSetup or pass -SkipInstaller.'
    }
    $iconMatches = @(Get-ChildItem -LiteralPath $BuildDirectory -Recurse -File -Filter 'solstice.ico')
    if ($iconMatches.Count -lt 1) {
        throw "solstice.ico was not found under '$BuildDirectory'."
    }
    $iconPath = $iconMatches[0].FullName
    $issPath = Join-Path $PSScriptRoot 'solstice.iss'
    $scratchDefinition = @()
    if ($scratchBundled) {
        $scratchDefinition = @('/DPrismScratchBundled=1')
    }
    & $isccCmd `
        "/DMyAppVersion=$version" `
        "/DStageDir=$stagePath" `
        "/DOutputDir=$OutputDirectory" `
        "/DIconFile=$iconPath" `
        @scratchDefinition `
        $issPath
    if ($LASTEXITCODE -ne 0) {
        throw "Inno Setup compiler failed with exit code $LASTEXITCODE."
    }
    $installerName = "Solstice-$version-windows-x64-setup.exe"
    $installerPath = Join-Path $OutputDirectory $installerName
    if (-not (Test-Path -LiteralPath $installerPath -PathType Leaf)) {
        throw "Expected installer was not produced: $installerPath"
    }
    if ($Sign) {
        $signScript = Join-Path $PSScriptRoot 'sign.ps1'
        & $signScript -Path @($installerPath)
    }
    if (-not $DevBuild) {
        $installerHash = (Get-FileHash -LiteralPath $installerPath -Algorithm SHA256).Hash.ToLowerInvariant()
        $installerChecksumPath = "$installerPath.sha256"
        Set-Content -LiteralPath $installerChecksumPath `
            -Value "$installerHash  $installerName" -Encoding ascii
    }

    if ($Sign -and -not $DevBuild) {
        $verificationStagePath = Join-Path $OutputDirectory '.signature-verification'
        Remove-Item -LiteralPath $verificationStagePath -Recurse -Force `
            -ErrorAction SilentlyContinue
        New-Item -ItemType Directory -Path $verificationStagePath | Out-Null
        try {
            Expand-Archive -LiteralPath $binaryArchivePath `
                -DestinationPath $verificationStagePath
            & (Join-Path $PSScriptRoot 'sign.ps1') -VerifyOnly -Path @(
                (Join-Path $verificationStagePath 'Solstice.exe')
                (Join-Path $verificationStagePath 'solstice-setup-helper.exe')
                (Join-Path $verificationStagePath 'solstice-crash-helper.exe')
                (Join-Path $verificationStagePath `
                    'Solstice.vst3\Contents\x86_64-win\Solstice.vst3')
                $installerPath
            )
        } finally {
            Remove-Item -LiteralPath $verificationStagePath -Recurse -Force `
                -ErrorAction SilentlyContinue
        }
    }
}

function Add-GitSource([string] $SourcePath, [string] $DestinationPath) {
    $commit = & git -C $SourcePath rev-parse HEAD
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot read the pinned source at '$SourcePath'."
    }
    $archivePath = Join-Path $OutputDirectory "$([IO.Path]::GetFileName($DestinationPath))-source.zip"
    & git -C $SourcePath archive --format=zip --output="$archivePath" HEAD
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot archive the pinned source at '$SourcePath'."
    }
    New-Item -ItemType Directory -Path $DestinationPath | Out-Null
    Expand-Archive -LiteralPath $archivePath -DestinationPath $DestinationPath
    Remove-Item -LiteralPath $archivePath -Force
    return [string] $commit
}

if (-not $DevBuild) {
    $sourceStagePath = Join-Path $OutputDirectory '.source-stage'
    New-Item -ItemType Directory -Path $sourceStagePath | Out-Null

    $trackedFiles = & git -C $RepositoryRoot ls-files
    if ($LASTEXITCODE -ne 0) {
        throw 'Cannot list the tracked Solstice source files.'
    }
    foreach ($relativePath in $trackedFiles) {
        $sourcePath = Join-Path $RepositoryRoot $relativePath
        if (-not (Test-Path -LiteralPath $sourcePath -PathType Leaf)) {
            continue
        }
        $destinationPath = Join-Path $sourceStagePath $relativePath
        $destinationParent = Split-Path -Parent $destinationPath
        New-Item -ItemType Directory -Path $destinationParent -Force | Out-Null
        Copy-Item -LiteralPath $sourcePath -Destination $destinationPath -Force
    }
    $juceCommit = Add-GitSource $juceSourcePath `
        (Join-Path $sourceStagePath '_deps\juce-src')
    $doctestCommit = Add-GitSource $doctestSourcePath `
        (Join-Path $sourceStagePath '_deps\doctest-src')
    $sourceGuide = @"
This archive contains the Solstice source for version $version.
It includes the pinned JUCE source at $juceCommit and doctest source at $doctestCommit.
The base Solstice commit is $commit.

Install Visual Studio 2022 Build Tools with the C++ workload, Node.js 22, and Python 3.
Put Python 3 on PATH.
Run these commands from the archive root:

npm ci --registry=https://registry.npmjs.org
`$root = (Get-Location).Path
./tools/dev.ps1 configure -Preset x64-release -ConfigureArgs @(
    "-DFETCHCONTENT_SOURCE_DIR_JUCE=`$root\_deps\juce-src",
    "-DFETCHCONTENT_SOURCE_DIR_DOCTEST=`$root\_deps\doctest-src"
)
./tools/dev.ps1 build -Preset x64-release
./tools/dev.ps1 test -Preset x64-release
"@
    Set-Content -LiteralPath (Join-Path $sourceStagePath 'SOURCE-BUILD.txt') `
        -Value $sourceGuide -Encoding utf8

    $sourceArchiveName = "Solstice-$version-source.zip"
    $sourceArchivePath = Join-Path $OutputDirectory $sourceArchiveName
    [IO.Compression.ZipFile]::CreateFromDirectory(
        $sourceStagePath,
        $sourceArchivePath,
        [IO.Compression.CompressionLevel]::Optimal,
        $false)
    Remove-Item -LiteralPath $sourceStagePath -Recurse -Force
}

if ($DevBuild) {
    $releaseNotes = @"
Rolling development build from main.

Commit: $commit

[Download the source code (ZIP)](https://github.com/sabbour/solstice/archive/refs/tags/dev.zip).

$devSourceNotes
"@
} else {
    $changelogLines = (Get-Content -LiteralPath $ChangelogPath) -as [string[]]
    $sectionStart = [Array]::FindIndex(
        $changelogLines,
        [Predicate[string]] { param($Line) $Line -match "^##\s+$([regex]::Escape($version))\s*$" })
    if ($sectionStart -lt 0) {
        throw "CHANGELOG.md does not contain a '$version' section."
    }
    $sectionEnd = $changelogLines.Length
    for ($index = $sectionStart + 1; $index -lt $changelogLines.Length; $index++) {
        if ($changelogLines[$index] -match '^##\s+') {
            $sectionEnd = $index
            break
        }
    }
    $releaseNotes = $changelogLines[$sectionStart..($sectionEnd - 1)] -join "`n"
}
if (-not $Sign) {
    $releaseNotes = "**Unsigned Windows build.** SmartScreen can warn you. Verify the GitHub asset digest and build provenance before installation.`n`n$releaseNotes"
}
$releaseNotesPath = Join-Path $OutputDirectory `
    "Solstice-$version-release-notes.md"
Set-Content -LiteralPath $releaseNotesPath -Value $releaseNotes -Encoding utf8

$artifactNames = @()
if (-not $DevBuild) {
    $artifactNames += @($sourceArchiveName, $binaryArchiveName, (Split-Path -Leaf $checksumPath))
}
if ($installerName) {
    $artifactNames += $installerName
    if (-not $DevBuild) { $artifactNames += (Split-Path -Leaf $installerChecksumPath) }
}
$artifactNames += (Split-Path -Leaf $releaseNotesPath)
Publish-ReleaseArtifacts -StageDirectory $OutputDirectory `
    -OutputDirectory $finalOutputDirectory -Names $artifactNames

if (-not $DevBuild) {
    Write-Output $binaryArchiveName
    Write-Output (Split-Path -Leaf $checksumPath)
}
if ($installerName) {
    Write-Output $installerName
    if (-not $DevBuild) { Write-Output (Split-Path -Leaf $installerChecksumPath) }
}
if (-not $DevBuild) { Write-Output $sourceArchiveName }
} finally {
    try {
        Remove-Item -LiteralPath $OutputDirectory -Recurse -Force
    } catch {
        Write-Warning "Windows could not remove the release staging folder '$OutputDirectory': $($_.Exception.Message)"
    }
}
