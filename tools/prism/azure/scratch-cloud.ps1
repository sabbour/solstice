param(
    [Parameter(Mandatory)][ValidateSet('code', 'upload', 'launch')][string]$Action,
    [string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path,
    [string]$Package = '',
    [string]$Code = '',
    [string]$Prefix = '',
    [string]$RunId = '',
    [string]$ResourceGroup = 'rg-solstice-prism-train',
    [int]$Epochs = 40,
    [int]$BatchSize = 8,
    [switch]$Resume,
    [string]$Image = '',
    [switch]$Pilot,
    [switch]$FamilyMixed,
    [string]$JobName = '',
    [string]$StorageAccount = '',
    [int]$MaxSteps = 0,
    [string]$TransferSha256 = '',
    [string]$CodeManifest = '',
    [string]$CodeManifestSha256 = ''
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$files = @('tools/prism/scratch-model.json', 'tools/prism/synthesis/scratch_model.py', 'tools/prism/synthesis/scratch_energy.py', 'tools/prism/synthesis/scratch_transfer.py', 'tools/prism/azure/runner.py', 'preset-schema/2.0.11.document.json', 'preset-schema/2.0.11.field-values.json')
if ($FamilyMixed -and (-not $Pilot -or $Action -ne 'launch')) { throw 'FamilyMixed requires -Action launch with -Pilot.' }
if ($Action -eq 'code') {
    if ($Pilot -or $JobName -or $StorageAccount -or $MaxSteps -or $TransferSha256 -or $CodeManifestSha256) { throw 'Pilot parameters require -Action launch.' }
    if (-not $Code) { throw 'code requires -Code.' }
    if (Test-Path $Code) { throw 'Code destination already exists.' }
    if ($CodeManifest -and (Test-Path $CodeManifest)) { throw 'Code manifest destination already exists.' }
    New-Item -ItemType Directory $Code | Out-Null
    $hashes = [ordered]@{}
    foreach ($file in $files) {
        $destination = Join-Path $Code $file
        New-Item -ItemType Directory (Split-Path $destination -Parent) -Force | Out-Null
        Copy-Item (Join-Path $Root $file) $destination
        $hashes[$file] = (Get-FileHash $destination -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    if ($CodeManifest) {
        $manifest = [ordered]@{format = 'prism-scratch-code-v1'; files = $hashes}
        $bytes = [Text.Encoding]::UTF8.GetBytes(($manifest | ConvertTo-Json -Depth 4 -Compress))
        $manifestPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($CodeManifest)
        [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($manifestPath)) | Out-Null
        [IO.File]::WriteAllBytes($manifestPath, $bytes)
    }
    exit
}
if ($Pilot -and $Action -ne 'launch') { throw 'Pilot parameters require -Action launch.' }
if ($StorageAccount -and $Action -ne 'launch') { throw 'StorageAccount requires -Action launch with -Pilot.' }
if (-not $Prefix -or $Prefix -notmatch '^[a-z0-9][a-z0-9-]*$') { throw 'A safe immutable prefix is required.' }
if ($Action -eq 'upload') {
    if (-not $Package) { throw 'upload requires -Package.' }
    $storage = az storage account list -g $ResourceGroup --query "[0].name" -o tsv
    $existing = @(az storage blob list --account-name $storage --auth-mode login -c data --prefix "$Prefix/" --query "[].name" -o tsv)
    if ($existing.Count) { throw "Dataset prefix already exists: $Prefix" }
    $python = if (Get-Command python -ErrorAction SilentlyContinue) { 'python' } else { 'py' }
    & $python (Join-Path $PSScriptRoot '..\synthesis\scratch_transfer.py') validate --dataset $Package
    if ($LASTEXITCODE) { throw 'Package validation failed.' }
    $allowed = @('manifest.json', 'transfer.json', 'contracts/2.0.11.document.json', 'contracts/2.0.11.field-values.json', 'contracts/scratch-model.json')
    $items = @(Get-ChildItem $Package -Recurse -File)
    foreach ($item in $items) {
        $name = $item.FullName.Substring((Resolve-Path $Package).Path.Length).TrimStart('\', '/') -replace '\\', '/'
        if ($name -notin $allowed -and $name -notmatch '^(completion/[0-9]+\.json|[0-9]+\.json\.gz|[0-9]+\.npz)$') { throw "Unknown package file: $name" }
    }
    az storage blob upload-batch --account-name $storage --auth-mode login -d data --destination-path $Prefix -s $Package --pattern '*' --overwrite false -o none --only-show-errors
    exit
}
if (-not $RunId -or -not $Code -or -not $Package) { throw 'launch requires -RunId, -Code and -Package.' }
if (-not $Pilot -and ($JobName -or $StorageAccount -or $MaxSteps -or $TransferSha256 -or $CodeManifest -or $CodeManifestSha256)) { throw 'Bounded launch parameters require -Pilot.' }
$resumeArgs = if ($Resume) { ' --resume' } else { '' }
$familyArgs = if ($FamilyMixed) { ' --family-mixed' } else { '' }
& (Join-Path $PSScriptRoot 'run.ps1') -DataFolder $Package -CodeFolder $Code -Entry 'tools/prism/synthesis/scratch_model.py' `
    -DatasetPrefix $Prefix -LabelMap (Join-Path $Package 'transfer.json') -RunId $RunId -ResourceGroup $ResourceGroup -Scratch -Resume:$Resume -Image $Image `
    -Pilot:$Pilot -JobName $JobName -StorageAccount $StorageAccount -MaxSteps $MaxSteps -TransferSha256 $TransferSha256 -CodeManifest $CodeManifest -CodeManifestSha256 $CodeManifestSha256 `
    -Arguments "--dataset {data} --output {out} --device cuda --stream --epochs $Epochs --batch-size $BatchSize$resumeArgs$familyArgs"
