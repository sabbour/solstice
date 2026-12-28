# Renders and separates PRISM features locally, then uploads only sanitized data.
param(
    [Parameter(Mandatory)][string]$DataFolder,
    [Parameter(Mandatory)][string[]]$PresetRoot,
    [Parameter(Mandatory)][string]$AssetRoot,
    [string]$ImplFolder = (Join-Path $PSScriptRoot '..\..\..'),
    [string]$GeneratorArgs = '',
    [switch]$Separate,
    [string]$SeparationModel = '',
    [string]$SeparateArgs = '',
    [switch]$Upload,
    [string]$CodeFolder = '',
    [ValidateSet('pipeline.py')][string]$Entry = 'pipeline.py',
    [string]$TrainingArguments = '',
    [string]$RunId = (Get-Date -Format 'yyyyMMdd-HHmmss'),
    [string]$ResourceGroup = 'rg-solstice-prism-train'
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

function Split-Arguments([string]$value) {
    @([regex]::Matches($value, '(?:[^\s"'']+|"[^"]*"|''[^'']*'')+') |
        ForEach-Object { $_.Value.Trim('"', "'") })
}

function Invoke-Map([string]$action, [string]$output = '') {
    $arguments = @(
        (Join-Path $PSScriptRoot 'local_label_map.py'), $action,
        '--map', $map
    )
    if ($output) { $arguments += @('--output', $output) }
    else {
        foreach ($root in $PresetRoot) {
            $arguments += @('--preset-root', $root)
        }
        $arguments += @('--asset-root', $AssetRoot)
    }
    & $python @arguments
    if ($LASTEXITCODE) { throw "Local label map action failed: $action" }
}

$python = if (Get-Command python -ErrorAction SilentlyContinue) { 'python' } else { 'py' }
$generator = Join-Path $ImplFolder 'tools\prism\synthesis\factory_dataset.py'
$separator = Join-Path $ImplFolder 'tools\prism\synthesis\separate.py'
if (-not (Test-Path $generator)) {
    throw "PRISM generator source is missing: $generator"
}
if ($Separate -and -not (Test-Path $separator)) {
    throw "PRISM separator source is missing: $separator"
}
if ($Separate -and -not $SeparationModel) {
    throw 'Local separation requires -SeparationModel.'
}
if ($Upload -and -not $CodeFolder) {
    throw 'Upload requires -CodeFolder.'
}

New-Item -ItemType Directory -Force $DataFolder | Out-Null
$DataFolder = (Resolve-Path $DataFolder).Path
$factoryData = Join-Path $DataFolder 'factory-data'
$factorySeparated = Join-Path $DataFolder 'factory-separated'
$raw = Join-Path $DataFolder 'raw'
$map = Join-Path $DataFolder 'render-label-map.json'
function Test-HasShards([string]$folder) {
    return @(Get-ChildItem $folder -File -ErrorAction SilentlyContinue |
        Where-Object Name -match '^\d{4}\.(npz|json)$').Count -gt 0
}
function Test-HasRawClips([string]$folder) {
    return @(Get-ChildItem $folder -Recurse -File -Filter '*.wav' `
        -ErrorAction SilentlyContinue).Count -gt 0
}
foreach ($folder in @($factoryData, $factorySeparated)) {
    if ((Test-HasShards $folder) -and
            -not (Test-Path (Join-Path $folder 'render-binding.json'))) {
        throw "Existing shards have no render binding: $folder"
    }
}
if (Test-Path $map) {
    Invoke-Map 'validate'
    if ((Test-HasRawClips $raw) -and
            -not (Test-Path (Join-Path $factoryData 'render-binding.json'))) {
        throw 'Existing raw clips have no factory render binding.'
    }
} else {
    if ((Test-HasShards $factoryData) -or
            (Test-HasShards $factorySeparated) -or (Test-HasRawClips $raw)) {
        throw 'Existing render artifacts have no local render label map.'
    }
    $temporaryMap = "$map.new"
    $snapshot = @(
        (Join-Path $PSScriptRoot 'local_label_map.py'), 'snapshot',
        '--output', $temporaryMap
    )
    foreach ($root in $PresetRoot) {
        $snapshot += @('--preset-root', $root)
    }
    $snapshot += @('--asset-root', $AssetRoot)
    & $python @snapshot
    if ($LASTEXITCODE) { throw 'Could not snapshot the local render inputs.' }
    Move-Item $temporaryMap $map
}

New-Item -ItemType Directory -Force $factoryData, $raw | Out-Null
if (Test-Path (Join-Path $factoryData 'render-binding.json')) {
    Invoke-Map 'validate-record' $factoryData
} else {
    Invoke-Map 'record' $factoryData
}

$rootArguments = @()
foreach ($root in $PresetRoot) {
    $rootArguments += @('--preset-root', $root)
}
& $python $generator 'generate' '--output' $factoryData '--raw-output' $raw `
    @rootArguments '--asset-root' $AssetRoot `
    @(Split-Arguments $GeneratorArgs)
if ($LASTEXITCODE) { throw 'Local factory feature generation failed.' }
Invoke-Map 'validate'
Invoke-Map 'validate-record' $factoryData

if ($Separate) {
    New-Item -ItemType Directory -Force $factorySeparated | Out-Null
    if (Test-Path (Join-Path $factorySeparated 'render-binding.json')) {
        Invoke-Map 'validate-record' $factorySeparated
    } else {
        Invoke-Map 'record' $factorySeparated
    }
    & $python $separator '--input' $factoryData '--raw' $raw `
        '--output' $factorySeparated '--model' $SeparationModel `
        '--device' 'cpu' @(Split-Arguments $SeparateArgs)
    if ($LASTEXITCODE) { throw 'Local feature separation failed.' }
    Invoke-Map 'validate-record' $factorySeparated
}

if ($Upload) {
    & (Join-Path $PSScriptRoot 'run.ps1') `
        -DataFolder $DataFolder -CodeFolder $CodeFolder -Entry $Entry `
        -Arguments $TrainingArguments -RunId $RunId `
        -ResourceGroup $ResourceGroup -LabelMap $map
    if ($LASTEXITCODE) { throw 'Sanitized training upload failed.' }
}
