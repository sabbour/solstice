# Uploads one training dataset and one code folder, then starts the training job.
# It sanitizes the data and keeps the local preset map beside the source.
# Audio, presets, wavetables, samples, names, and hashes stay local.
param(
    [Parameter(Mandatory)][string]$DataFolder,
    [Parameter(Mandatory)][string]$CodeFolder,
    [Parameter(Mandatory)][string]$Entry,
    [string]$Arguments = '',
    [string]$RunId = (Get-Date -Format 'yyyyMMdd-HHmmss'),
    [string]$ResourceGroup = 'rg-solstice-prism-train',
    # Reuse a marked sanitized dataset that an earlier run uploaded.
    [string]$DatasetPrefix = '',
    [string]$LabelMap = '',
    [switch]$Scratch,
    [switch]$Resume
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$allowed = '.npz', '.npy', '.json', '.jsonl'
$scratchFiles = @('tools/prism/scratch-model.json', 'tools/prism/synthesis/scratch_model.py', 'tools/prism/synthesis/scratch_energy.py', 'tools/prism/synthesis/scratch_transfer.py', 'tools/prism/azure/runner.py', 'preset-schema/2.0.11.document.json', 'preset-schema/2.0.11.field-values.json')
if ($Scratch) {
    if ($Entry -ne 'tools/prism/synthesis/scratch_model.py' -or -not $DatasetPrefix) { throw 'Scratch requires a frozen DatasetPrefix and the scratch trainer entry.' }
    $files = @(Get-ChildItem $CodeFolder -Recurse -File | ForEach-Object { $_.FullName.Substring((Resolve-Path $CodeFolder).Path.Length).TrimStart('\', '/') -replace '\\', '/' })
    if (@($files | Where-Object { $_ -notin $scratchFiles }).Count -or @($scratchFiles | Where-Object { $_ -notin $files }).Count) { throw 'Scratch code must contain exactly the public trainer and schema files.' }
}
$codeBlocked = Get-ChildItem $CodeFolder -Recurse -File | Where-Object { '.py', '.json', '.txt' -notcontains $_.Extension.ToLower() -and $_.FullName -notmatch '__pycache__' }
if ($codeBlocked) { $codeBlocked | ForEach-Object { Write-Host "Not allowed: $($_.FullName)" }; throw 'The code folder holds files that are not code.' }
$storage = az storage account list -g $ResourceGroup --query "[0].name" -o tsv
$job = 'job-prism-train'
$container = az containerapp job show -g $ResourceGroup -n $job --query "properties.template.containers[0]" -o json | ConvertFrom-Json
$clientId = ($container.env | Where-Object name -eq 'AZURE_CLIENT_ID').value
$dataPrefix = if ($DatasetPrefix) { $DatasetPrefix } else { $RunId }
$codePrefix = "$RunId"
$python = if (Get-Command python -ErrorAction SilentlyContinue) { 'python' } else { 'py' }
if ($Scratch) {
    if (-not $LabelMap -or -not (Test-Path $LabelMap)) { throw 'Scratch requires -LabelMap pointing to the packaged transfer.json.' }
    $transfer = Get-Content $LabelMap -Raw | ConvertFrom-Json
    if ($transfer.format -ne 'prism-scratch-transfer-v1' -or $transfer.shards.PSObject.Properties.Count -lt 1) { throw 'Invalid frozen scratch transfer.' }
    $remote = Join-Path (Split-Path $LabelMap -Parent) ".prism-$RunId-transfer.json"
    az storage blob download --account-name $storage --auth-mode login -c data -n "$DatasetPrefix/transfer.json" -f $remote --overwrite -o none
    try {
        $localHash = (Get-FileHash $LabelMap -Algorithm SHA256).Hash.ToLower()
        $remoteHash = (Get-FileHash $remote -Algorithm SHA256).Hash.ToLower()
        if ($localHash -ne $remoteHash) { throw 'Frozen scratch dataset differs from the local transfer.' }
    } finally { Remove-Item $remote -Force -ErrorAction SilentlyContinue }
} elseif ($DatasetPrefix) {
    if (-not $LabelMap -or -not (Test-Path $LabelMap)) {
        throw 'DatasetPrefix requires the local -LabelMap from the sanitized upload.'
    }
    $marked = az storage blob exists --account-name $storage --auth-mode login `
        -c data -n "$DatasetPrefix/privacy.json" --query exists -o tsv
    $nested = az storage blob exists --account-name $storage --auth-mode login `
        -c data -n "$DatasetPrefix/factory-data/privacy.json" --query exists -o tsv
    if ($marked -ne 'true' -and $nested -ne 'true') {
        throw "Dataset $DatasetPrefix is not a sanitized upload."
    }
    $privacyPath = if ($marked -eq 'true') {
        "$DatasetPrefix/privacy.json"
    } else {
        "$DatasetPrefix/factory-data/privacy.json"
    }
    $privacyFile = Join-Path (Split-Path $LabelMap -Parent) ".prism-$RunId-privacy.json"
    az storage blob download --account-name $storage --auth-mode login `
        -c data -n $privacyPath -f $privacyFile --overwrite -o none
    try {
        & $python (Join-Path $PSScriptRoot 'local_label_map.py') verify-dataset `
            --map $LabelMap --privacy $privacyFile
        if ($LASTEXITCODE) { throw "Dataset $DatasetPrefix does not match -LabelMap." }
    } finally {
        Remove-Item $privacyFile -Force -ErrorAction SilentlyContinue
    }
} else {
    if (Join-Path $DataFolder 'factory-data\privacy.json' | Test-Path) {
        $candidate = Join-Path $DataFolder 'render-label-map.json'
        if (-not (Test-Path $candidate)) {
            throw 'Collected sanitized data requires render-label-map.json beside it.'
        }
        $LabelMap = $candidate
    } elseif (-not $LabelMap) {
        $LabelMap = Join-Path $DataFolder 'render-label-map.json'
    }
    if (-not $LabelMap -or -not (Test-Path $LabelMap)) {
        throw 'A render-time -LabelMap is required for a new dataset upload.'
    }
    $sources = if (Test-Path (Join-Path $DataFolder 'factory-data')) {
        @('factory-data', 'factory-separated') |
            ForEach-Object { Join-Path $DataFolder $_ } |
            Where-Object { Test-Path $_ }
    } else {
        @($DataFolder)
    }
    $blocked = Get-ChildItem $sources -Recurse -File |
        Where-Object { $allowed -notcontains $_.Extension.ToLower() }
    if ($blocked) {
        $blocked | Select-Object -First 20 |
            ForEach-Object { Write-Host "Not allowed: $($_.FullName)" }
        throw 'The selected feature folders hold files that must stay local.'
    }
    foreach ($source in $sources) {
        & $python -c "import sys; sys.path.insert(0, r'$PSScriptRoot'); import local_label_map as m; m.validate_record(r'$LabelMap', r'$source')"
        if ($LASTEXITCODE) { throw "Dataset $source has no matching render-time label map record." }
    }
    $transfer = Join-Path (Split-Path $DataFolder -Parent) ".prism-cloud-$RunId"
    $map = $LabelMap
    $binding = (Get-Content $map -Raw | ConvertFrom-Json).binding
    if (Test-Path $transfer) { throw "Transfer folder already exists: $transfer" }
    try {
        if (Test-Path (Join-Path $DataFolder 'factory-data\privacy.json')) {
            foreach ($folder in 'factory-data', 'factory-separated') {
                $collected = Join-Path $DataFolder $folder
                if (Test-Path $collected) {
                    & $python (Join-Path $PSScriptRoot 'sanitize_dataset.py') `
                        --source $collected --target (Join-Path $transfer $folder) `
                        --map $map --binding $binding --copy-sanitized
                    if ($LASTEXITCODE) {
                        throw "Collected folder $folder failed privacy validation."
                    }
                }
            }
            $uploadSource = $transfer
        } elseif (Test-Path (Join-Path $DataFolder 'factory-data')) {
            New-Item -ItemType Directory $transfer | Out-Null
            & $python (Join-Path $PSScriptRoot 'sanitize_dataset.py') `
                --source (Join-Path $DataFolder 'factory-data') `
                --target (Join-Path $transfer 'factory-data') --map $map --binding $binding
            if ($LASTEXITCODE) { throw 'Factory data sanitization failed.' }
            if (Test-Path (Join-Path $DataFolder 'factory-separated')) {
                & $python (Join-Path $PSScriptRoot 'sanitize_dataset.py') `
                    --source (Join-Path $DataFolder 'factory-separated') `
                    --target (Join-Path $transfer 'factory-separated') `
                    --manifest (Join-Path $DataFolder 'factory-data\manifest.json') --map $map `
                    --binding $binding
                if ($LASTEXITCODE) { throw 'Separated data sanitization failed.' }
            }
            $uploadSource = $transfer
        } else {
            New-Item -ItemType Directory $transfer | Out-Null
            & $python (Join-Path $PSScriptRoot 'sanitize_dataset.py') `
                --source $DataFolder --target (Join-Path $transfer 'factory-data') --map $map `
                --binding $binding
            $uploadSource = $transfer
        }
        if ($LASTEXITCODE) { throw 'Dataset sanitization failed.' }
        $LabelMap = $map
        $uploadArgs = @()
        if ($pattern) { $uploadArgs += @('--pattern', $pattern) }
        az storage blob upload-batch --account-name $storage --auth-mode login `
            -d data --destination-path $dataPrefix -s $uploadSource --overwrite `
            @uploadArgs -o none --only-show-errors
    } finally {
        Remove-Item $transfer -Recurse -Force -ErrorAction SilentlyContinue
    }
}
if ($Scratch) {
    foreach ($file in $scratchFiles) {
        az storage blob upload --account-name $storage --auth-mode login -c code -n "$codePrefix/$file" -f (Join-Path $CodeFolder $file) --overwrite -o none --only-show-errors
    }
} else {
    az storage blob upload-batch --account-name $storage --auth-mode login -d code --destination-path $codePrefix -s $CodeFolder --pattern '*.py' --overwrite -o none --only-show-errors
# pipeline.py trains from local-render feature folders. Hydrate labels locally.
az storage blob upload --account-name $storage --auth-mode login -c code -n "$codePrefix/pipeline.py" -f (Join-Path $PSScriptRoot 'pipeline.py') --overwrite -o none --only-show-errors
az storage blob upload --account-name $storage --auth-mode login -c code -n "$codePrefix/export_checkpoint.py" -f (Join-Path $PSScriptRoot 'export_checkpoint.py') --overwrite -o none --only-show-errors
az storage blob upload --account-name $storage --auth-mode login -c code -n "$codePrefix/train_and_export.py" -f (Join-Path $PSScriptRoot 'train_and_export.py') --overwrite -o none --only-show-errors
}
# A start override replaces the container env, so pass the fixed values too.
$stream = if ($Scratch) { '1' } else { '0' }
$resumeValue = if ($Scratch -and $Resume) { '1' } else { '0' }
$startup = @()
if ($Scratch) {
    $bootstrap = 'import os,runpy; from pathlib import Path; from azure.identity import ManagedIdentityCredential; from azure.storage.blob import BlobServiceClient; c=BlobServiceClient("https://"+os.environ["PRISM_STORAGE_ACCOUNT"]+".blob.core.windows.net",credential=ManagedIdentityCredential(client_id=os.environ["AZURE_CLIENT_ID"])); p=Path("/work/runner.py"); p.parent.mkdir(parents=True,exist_ok=True); p.write_bytes(c.get_blob_client("code",os.environ["PRISM_CODE"]+"/tools/prism/azure/runner.py").download_blob().readall()); runpy.run_path(str(p),run_name="__main__")'
    $startup = @('--command', 'python', '--args', '-c', $bootstrap)
}
$execution = az containerapp job start -g $ResourceGroup -n $job --image $container.image `
    --cpu $container.resources.cpu --memory $container.resources.memory `
    --env-vars "AZURE_CLIENT_ID=$clientId" "PRISM_STORAGE_ACCOUNT=$storage" "PRISM_RUN_ID=$RunId" `
    "PRISM_DATASET=$dataPrefix" "PRISM_CODE=$codePrefix" "PRISM_ENTRY=$Entry" "PRISM_ARGS=$Arguments" "PRISM_STREAM=$stream" "PRISM_RESUME=$resumeValue" `
    @startup --query name -o tsv
Write-Host "Started $execution. Outputs go to models/$RunId in $storage."
Write-Host "Follow: az containerapp job logs show -g $ResourceGroup -n $job --execution $execution --container $($container.name) --follow"
Write-Host "Fetch:  az storage blob download-batch --account-name $storage --auth-mode login -s models --pattern '$RunId/*' -d <folder>"
Write-Host "Hydrate: python '$PSScriptRoot\hydrate_labels.py' --labels <folder>\$RunId\labels.json --map '$LabelMap' --preset-root <factory-presets> --asset-root <factory-library>"
