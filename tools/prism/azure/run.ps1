# Uploads one training dataset and one code folder, then starts the training job.
# It refuses a data folder that holds anything other than feature, label, or
# metadata files, so audio, presets, wavetables, and samples stay local.
param(
    [Parameter(Mandatory)][string]$DataFolder,
    [Parameter(Mandatory)][string]$CodeFolder,
    [Parameter(Mandatory)][string]$Entry,
    [string]$Arguments = '',
    [string]$RunId = (Get-Date -Format 'yyyyMMdd-HHmmss'),
    [string]$ResourceGroup = 'rg-solstice-prism-train',
    # Reuse a dataset that an earlier run uploaded, and skip the upload.
    [string]$DatasetPrefix = ''
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$allowed = '.npz', '.npy', '.json', '.jsonl', '.csv', '.txt'
$blocked = Get-ChildItem $DataFolder -Recurse -File | Where-Object { $allowed -notcontains $_.Extension.ToLower() }
if ($blocked) {
    $blocked | Select-Object -First 20 | ForEach-Object { Write-Host "Not allowed: $($_.FullName)" }
    throw 'The data folder holds files that must stay local. Move them out and run again.'
}
$codeBlocked = Get-ChildItem $CodeFolder -Recurse -File | Where-Object { '.py', '.json', '.txt' -notcontains $_.Extension.ToLower() -and $_.FullName -notmatch '__pycache__' }
if ($codeBlocked) { $codeBlocked | ForEach-Object { Write-Host "Not allowed: $($_.FullName)" }; throw 'The code folder holds files that are not code.' }

$storage = az storage account list -g $ResourceGroup --query "[0].name" -o tsv
$job = 'job-prism-train'
$container = az containerapp job show -g $ResourceGroup -n $job --query "properties.template.containers[0]" -o json | ConvertFrom-Json
$clientId = ($container.env | Where-Object name -eq 'AZURE_CLIENT_ID').value

$dataPrefix = if ($DatasetPrefix) { $DatasetPrefix } else { $RunId }
$codePrefix = "$RunId"
if (-not $DatasetPrefix) { az storage blob upload-batch --account-name $storage --auth-mode login -d data --destination-path $dataPrefix -s $DataFolder --overwrite -o none --only-show-errors }
az storage blob upload-batch --account-name $storage --auth-mode login -d code --destination-path $codePrefix -s $CodeFolder --pattern '*.py' --overwrite -o none --only-show-errors
# pipeline.py trains from VM feature folders. Hydrate downloaded labels locally.
az storage blob upload --account-name $storage --auth-mode login -c code -n "$codePrefix/pipeline.py" -f (Join-Path $PSScriptRoot 'pipeline.py') --overwrite -o none --only-show-errors

# A start override replaces the container env, so pass the fixed values too.
$execution = az containerapp job start -g $ResourceGroup -n $job --image $container.image `
    --cpu $container.resources.cpu --memory $container.resources.memory `
    --env-vars "AZURE_CLIENT_ID=$clientId" "PRISM_STORAGE_ACCOUNT=$storage" "PRISM_RUN_ID=$RunId" `
    "PRISM_DATASET=$dataPrefix" "PRISM_CODE=$codePrefix" "PRISM_ENTRY=$Entry" "PRISM_ARGS=$Arguments" `
    --query name -o tsv
Write-Host "Started $execution. Outputs go to models/$RunId in $storage."
Write-Host "Follow: az containerapp job logs show -g $ResourceGroup -n $job --execution $execution --container $($container.name) --follow"
Write-Host "Fetch:  az storage blob download-batch --account-name $storage --auth-mode login -s models --pattern '$RunId/*' -d <folder>"
Write-Host "Hydrate: python '$PSScriptRoot\hydrate_labels.py' --labels <folder>\$RunId\labels.json --preset-root <factory-presets> --asset-root <factory-library>"
