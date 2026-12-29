[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string] $Directory
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$manifest = Get-Content -Raw -LiteralPath (Join-Path $Directory 'factory-match-model.json') |
    ConvertFrom-Json
$labelsPath = Join-Path $Directory $manifest.labels
$modelPath = Join-Path $Directory $manifest.fileName
if ($manifest.delivery -cne 'bundled' -or $manifest.labels -cne 'factory-match-labels.json' `
        -or $manifest.fileName -cne 'model.onnx' -or $manifest.labels_sha256 -cnotmatch '^[0-9a-f]{64}$' `
        -or $manifest.sha256 -cnotmatch '^[0-9a-f]{64}$') {
    throw 'The bundled PRISM factory model pins are invalid.'
}

$labelBytes = [IO.File]::ReadAllBytes($labelsPath)
if ([Array]::IndexOf($labelBytes, [byte] 13) -ge 0) {
    throw 'The bundled PRISM factory model labels must use LF line endings.'
}
$labelHash = (Get-FileHash -LiteralPath $labelsPath -Algorithm SHA256).Hash.ToLowerInvariant()
if ($labelHash -cne $manifest.labels_sha256) {
    throw 'The bundled PRISM factory model labels checksum does not match its pin.'
}
$labels = [Text.Encoding]::UTF8.GetString($labelBytes) | ConvertFrom-Json
if ($labels.model_sha256 -cne $manifest.sha256 -or $labels.model_size -ne $manifest.sizeBytes `
        -or $labels.model_version -cne $manifest.version) {
    throw 'The bundled PRISM factory model and labels do not match.'
}
if ((Get-Item -LiteralPath $modelPath).Length -ne $manifest.sizeBytes) {
    throw 'The bundled PRISM factory model size does not match its pin.'
}
if ((Get-FileHash -LiteralPath $modelPath -Algorithm SHA256).Hash.ToLowerInvariant() -cne $manifest.sha256) {
    throw 'The bundled PRISM factory model checksum does not match its pin.'
}
