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
    [switch]$Resume,
    [string]$Image = '',
    [switch]$Pilot,
    [string]$JobName = '',
    [string]$StorageAccount = '',
    [int]$MaxSteps = 0,
    [string]$TransferSha256 = '',
    [string]$CodeManifest = '',
    [string]$CodeManifestSha256 = ''
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$allowed = '.npz', '.npy', '.json', '.jsonl'
$scratchFiles = @('tools/prism/scratch-model.json', 'tools/prism/synthesis/scratch_model.py', 'tools/prism/synthesis/scratch_energy.py', 'tools/prism/synthesis/scratch_transfer.py', 'tools/prism/azure/runner.py', 'preset-schema/2.0.11.document.json', 'preset-schema/2.0.11.field-values.json')
function Assert-Hash($value, $name) {
    if ($value -notmatch '^[0-9a-f]{64}$') { throw "$name must be a lowercase SHA256." }
}
function Azure-List($arguments) {
    $result = & az @arguments
    if ($LASTEXITCODE) { throw 'Azure list failed.' }
    if ($null -eq $result) { throw 'Azure list returned no response.' }
    $items = ($result -join "`n") | ConvertFrom-Json -NoEnumerate
    if ($items -isnot [array]) { throw 'Azure list must return an array.' }
    return ,$items
}
function Assert-Empty($storage, $container, $prefix) {
    $items = Azure-List @('storage', 'blob', 'list', '--account-name', $storage, '--auth-mode', 'login',
        '-c', $container, '--prefix', "$prefix/", '--query', '[].name', '-o', 'json')
    if (@($items).Count) { throw "$container/$prefix is not empty." }
}
if (-not $Pilot -and ($JobName -or $StorageAccount -or $MaxSteps -or $TransferSha256 -or $CodeManifest -or $CodeManifestSha256)) { throw 'Bounded launch parameters require -Pilot.' }
if ($Pilot) {
    if (-not $Scratch -or -not $DatasetPrefix -or $Resume) { throw 'Pilot requires Scratch, an immutable DatasetPrefix and no Resume.' }
    if ($JobName -notmatch '^[a-z][a-z0-9-]{1,30}[a-z0-9]$' -or $JobName -in @('job-prism-train', 'job-prism-scratch-200k', 'job-prism-train-200k', 'job-prism-200k')) { throw 'Pilot requires a separately provisioned JobName, not the shared or baseline job.' }
    if ($StorageAccount -notmatch '^[a-z0-9]{3,24}$') { throw 'Pilot requires an explicit valid StorageAccount.' }
    if ($DatasetPrefix -notmatch '^[a-z0-9][a-z0-9-]*$' -or $RunId -notmatch '^[a-z0-9][a-z0-9-]*$' -or $RunId -eq $DatasetPrefix) { throw 'Pilot requires distinct safe immutable dataset and run prefixes.' }
    if ($Image -notmatch '^[^/@\s]+/[^\s@]+@sha256:[0-9a-f]{64}$') { throw 'Pilot requires an immutable image digest (name@sha256:<64 lowercase hex>).' }
    if ($MaxSteps -le 0) { throw 'Pilot requires a positive MaxSteps.' }
    if ($Arguments -match '(?:^|\s)--(?:max-steps|resume)(?:=|\s|$)') { throw 'Pass pilot max steps through -MaxSteps exactly once and do not pass --resume.' }
    Assert-Hash $TransferSha256 'TransferSha256'
    Assert-Hash $CodeManifestSha256 'CodeManifestSha256'
    if (-not $CodeManifest -or -not (Test-Path $CodeManifest -PathType Leaf)) { throw 'Pilot requires a public CodeManifest.' }
    if ((Get-FileHash $CodeManifest -Algorithm SHA256).Hash.ToLowerInvariant() -ne $CodeManifestSha256) { throw 'Public code manifest SHA256 differs.' }
    $manifest = Get-Content $CodeManifest -Raw | ConvertFrom-Json -AsHashtable
    if ($manifest.format -ne 'prism-scratch-code-v1' -or $manifest.files -isnot [System.Collections.IDictionary] -or
        @($manifest.files.Keys | Where-Object { $_ -notin $scratchFiles }).Count -or
        @($scratchFiles | Where-Object { $_ -notin $manifest.files.Keys }).Count) { throw 'Public code manifest must list exactly the public trainer and schema files.' }
    foreach ($file in $scratchFiles) {
        Assert-Hash $manifest.files[$file] "Code hash for $file"
        $path = Join-Path $CodeFolder $file
        if (-not (Test-Path $path -PathType Leaf) -or (Get-FileHash $path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.files[$file]) { throw "Public code hash differs: $file" }
    }
    if (-not $LabelMap -or -not (Test-Path $LabelMap -PathType Leaf)) { throw 'Pilot requires a packaged transfer.json.' }
    if ((Get-FileHash $LabelMap -Algorithm SHA256).Hash.ToLowerInvariant() -ne $TransferSha256) { throw 'Local scratch transfer SHA256 differs.' }
}
if ($Scratch) {
    if ($Entry -ne 'tools/prism/synthesis/scratch_model.py' -or -not $DatasetPrefix) { throw 'Scratch requires a frozen DatasetPrefix and the scratch trainer entry.' }
    $files = @(Get-ChildItem $CodeFolder -Recurse -File | ForEach-Object { $_.FullName.Substring((Resolve-Path $CodeFolder).Path.Length).TrimStart('\', '/') -replace '\\', '/' })
    if (@($files | Where-Object { $_ -notin $scratchFiles }).Count -or @($scratchFiles | Where-Object { $_ -notin $files }).Count) { throw 'Scratch code must contain exactly the public trainer and schema files.' }
}
$codeBlocked = Get-ChildItem $CodeFolder -Recurse -File | Where-Object { '.py', '.json', '.txt' -notcontains $_.Extension.ToLower() -and $_.FullName -notmatch '__pycache__' }
if ($codeBlocked) { $codeBlocked | ForEach-Object { Write-Host "Not allowed: $($_.FullName)" }; throw 'The code folder holds files that are not code.' }
$storage = if ($Pilot) {
    $found = az storage account show -g $ResourceGroup -n $StorageAccount --query name -o tsv
    if ($LASTEXITCODE -or $found -ne $StorageAccount) { throw "Pilot storage account $StorageAccount is not in resource group $ResourceGroup in the selected subscription." }
    $found
} else {
    az storage account list -g $ResourceGroup --query "[0].name" -o tsv
}
$job = if ($Pilot) { $JobName } else { 'job-prism-train' }
if ($Pilot) {
    $definition = az containerapp job show -g $ResourceGroup -n $job -o json | ConvertFrom-Json -AsHashtable
    if ($LASTEXITCODE -or -not $definition -or $definition.name -ne $job -or $definition.properties.provisioningState -ne 'Succeeded' -or $definition.properties.configuration.triggerType -ne 'Manual') { throw 'Pilot requires an existing writable, provisioned Manual job.' }
    $container = $definition.properties.template.containers[0]
    if (-not $container -or -not $container.name -or -not $container.resources.cpu -or -not $container.resources.memory) { throw 'Pilot job has no writable container resources.' }
    $identity = $definition.identity
    $assigned = @($identity.userAssignedIdentities.Keys)
    $client = @($container.env | Where-Object name -eq 'AZURE_CLIENT_ID')
    if ($identity.type -notmatch 'UserAssigned' -or $assigned.Count -ne 1 -or $client.Count -ne 1 -or -not $client[0].value -or $identity.userAssignedIdentities[$assigned[0]].clientId -ne $client[0].value) { throw 'Pilot job must own its configured user-assigned identity.' }
    $configuredStorage = @($container.env | Where-Object name -eq 'PRISM_STORAGE_ACCOUNT')
    if ($configuredStorage.Count -gt 1 -or ($configuredStorage.Count -eq 1 -and $configuredStorage[0].value -ne $StorageAccount)) { throw 'Pilot job storage account differs from the explicit StorageAccount.' }
    $executions = Azure-List @('containerapp', 'job', 'execution', 'list', '-g', $ResourceGroup, '-n', $job, '--query', '[].properties.status', '-o', 'json')
    foreach ($status in $executions) {
        if ($status -notin @('Succeeded', 'Failed', 'Stopped', 'Cancelled', 'Canceled', 'Completed')) { throw "Pilot job has an active or unknown execution: $status" }
    }
    Assert-Empty $storage 'code' $RunId
    Assert-Empty $storage 'models' $RunId
} else {
    $container = az containerapp job show -g $ResourceGroup -n $job --query "properties.template.containers[0]" -o json | ConvertFrom-Json
}
$clientId = ($container.env | Where-Object name -eq 'AZURE_CLIENT_ID').value
$dataPrefix = if ($DatasetPrefix) { $DatasetPrefix } else { $RunId }
$codePrefix = "$RunId"
$python = if (Get-Command python -ErrorAction SilentlyContinue) { 'python' } else { 'py' }
if ($Scratch) {
    if (-not $LabelMap -or -not (Test-Path $LabelMap)) { throw 'Scratch requires -LabelMap pointing to the packaged transfer.json.' }
    $transfer = Get-Content $LabelMap -Raw | ConvertFrom-Json
    if ($transfer.format -ne 'prism-scratch-transfer-v1' -or $transfer.shards.PSObject.Properties.Count -lt 1) { throw 'Invalid frozen scratch transfer.' }
    if ($Pilot -and $RunId -eq $DatasetPrefix) { throw 'Pilot data and code prefixes must differ.' }
    $remote = Join-Path (Split-Path $LabelMap -Parent) ".prism-$RunId-transfer.json"
    az storage blob download --account-name $storage --auth-mode login -c data -n "$DatasetPrefix/transfer.json" -f $remote --overwrite -o none
    try {
        $localHash = (Get-FileHash $LabelMap -Algorithm SHA256).Hash.ToLower()
        $remoteHash = (Get-FileHash $remote -Algorithm SHA256).Hash.ToLower()
        if ($localHash -ne $remoteHash) { throw 'Frozen scratch dataset differs from the local transfer.' }
        if ($Pilot -and $remoteHash -ne $TransferSha256) { throw 'Frozen scratch transfer SHA256 differs.' }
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
        if ($Pilot) {
            az storage blob upload --account-name $storage --auth-mode login -c code -n "$codePrefix/$file" -f (Join-Path $CodeFolder $file) --overwrite false -o none --only-show-errors
        } else {
            az storage blob upload --account-name $storage --auth-mode login -c code -n "$codePrefix/$file" -f (Join-Path $CodeFolder $file) --overwrite -o none --only-show-errors
        }
    }
    if ($Pilot) {
        az storage blob upload --account-name $storage --auth-mode login -c code -n "$codePrefix/manifest.json" -f $CodeManifest --overwrite false -o none --only-show-errors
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
    $startup = @('--command', 'python', '--args', '/opt/prism/scratch_bootstrap.py')
}
$pilotEnv = @()
if ($Pilot) {
    $Arguments += " --max-steps $MaxSteps"
    $pilotEnv = @("PRISM_PILOT=1", "PRISM_TRANSFER_SHA256=$TransferSha256", "PRISM_CODE_MANIFEST_SHA256=$CodeManifestSha256", "PRISM_MAX_STEPS=$MaxSteps")
}
if (-not $Image) { $Image = $container.image }
$execution = az containerapp job start -g $ResourceGroup -n $job --image $Image `
    --cpu $container.resources.cpu --memory $container.resources.memory `
    --env-vars "AZURE_CLIENT_ID=$clientId" "PRISM_STORAGE_ACCOUNT=$storage" "PRISM_RUN_ID=$RunId" `
    "PRISM_DATASET=$dataPrefix" "PRISM_CODE=$codePrefix" "PRISM_ENTRY=$Entry" "PRISM_ARGS=$Arguments" "PRISM_STREAM=$stream" "PRISM_RESUME=$resumeValue" `
    @pilotEnv @startup --query name -o tsv
Write-Host "Started $execution. Outputs go to models/$RunId in $storage."
Write-Host "Follow: az containerapp job logs show -g $ResourceGroup -n $job --execution $execution --container $($container.name) --follow"
Write-Host "Fetch:  az storage blob download-batch --account-name $storage --auth-mode login -s models --pattern '$RunId/*' -d <folder>"
Write-Host "Hydrate: python '$PSScriptRoot\hydrate_labels.py' --labels <folder>\$RunId\labels.json --map '$LabelMap' --preset-root <factory-presets> --asset-root <factory-library>"
