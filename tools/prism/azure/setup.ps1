# Creates the PRISM training resources in one resource group. Run it again to
# update them. It uses the current az subscription and never changes it.
# The job reads data and writes models with a user-assigned managed identity.
# The storage account does not accept account keys.
param(
    [string]$ResourceGroup = 'rg-solstice-prism-train',
    [string]$Location = 'eastus',
    # Eight hours on one T4 replica costs $12.47 at East US rates. This is the first-run cap.
    [int]$ReplicaTimeoutSeconds = 28800,
    [string]$ImageTag = 'v1'
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$sub = az account show --query id -o tsv
$groupExists = az group exists -n $ResourceGroup | ConvertFrom-Json
if (-not $groupExists) {
    az group create -n $ResourceGroup -l $Location --tags project=solstice issue=68 purpose=prism-training -o none
}
# A stable short suffix makes the global names unique and repeatable.
$hash = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash(
    [Text.Encoding]::UTF8.GetBytes("$sub/$ResourceGroup"))).Replace('-', '').Substring(0, 8).ToLower()
$storage = "stprism$hash"
$registry = "crprism$hash"
$identity = 'id-prism-train'
$workspace = 'log-prism-train'
$environment = 'cae-prism-train'
$job = 'job-prism-train'
$profile = 'gpu-t4'
$profileType = 'Consumption-GPU-NC8as-T4'
$cpu = '8'
$memory = '56Gi'

Write-Host "storage=$storage registry=$registry"

az storage account create -g $ResourceGroup -n $storage -l $Location --sku Standard_LRS --kind StorageV2 `
    --allow-shared-key-access false --allow-blob-public-access false --min-tls-version TLS1_2 -o none
$storageId = az storage account show -g $ResourceGroup -n $storage --query id -o tsv

az acr create -g $ResourceGroup -n $registry -l $Location --sku Basic --admin-enabled false -o none
$registryId = az acr show -n $registry --query id -o tsv

az identity create -g $ResourceGroup -n $identity -l $Location -o none
$principal = az identity show -g $ResourceGroup -n $identity --query principalId -o tsv
$identityId = az identity show -g $ResourceGroup -n $identity --query id -o tsv
$clientId = az identity show -g $ResourceGroup -n $identity --query clientId -o tsv
$me = az ad signed-in-user show --query id -o tsv

function Grant($assignee, $type, $role, $scope) {
    $found = @(az role assignment list --assignee $assignee --role $role --scope $scope --query "[].id" -o tsv)
    if ($found.Count -eq 0) {
        az role assignment create --assignee-object-id $assignee --assignee-principal-type $type --role $role --scope $scope -o none
    }
}
Grant $principal 'ServicePrincipal' 'Storage Blob Data Contributor' $storageId
Grant $principal 'ServicePrincipal' 'AcrPull' $registryId
Grant $me 'User' 'Storage Blob Data Contributor' $storageId

$PSNativeCommandUseErrorActionPreference = $false
foreach ($c in 'data', 'code', 'models') {
    # A new role assignment can take a few minutes to apply.
    for ($i = 0; $i -lt 10; $i++) {
        az storage container create --account-name $storage -n $c --auth-mode login -o none 2>$null
        if (-not $LASTEXITCODE) { break }
        Write-Host "Waiting for the storage role before container $c"; Start-Sleep 30
    }
    if ($LASTEXITCODE) { throw "Could not create container $c" }
}
$PSNativeCommandUseErrorActionPreference = $true

$wsExists = @(az monitor log-analytics workspace list -g $ResourceGroup --query "[].name" -o tsv) -contains $workspace
if (-not $wsExists) {
    az monitor log-analytics workspace create -g $ResourceGroup -n $workspace -l $Location --retention-time 30 -o none
}
$wsCustomer = az monitor log-analytics workspace show -g $ResourceGroup -n $workspace --query customerId -o tsv

$envExists = @(az containerapp env list -g $ResourceGroup --query "[].name" -o tsv) -contains $environment
if (-not $envExists) {
    # The workspace key goes straight from Azure to Azure. It is not stored here.
    $wsKey = az monitor log-analytics workspace get-shared-keys -g $ResourceGroup -n $workspace --query primarySharedKey -o tsv
    az containerapp env create -g $ResourceGroup -n $environment -l $Location --enable-workload-profiles `
        --logs-workspace-id $wsCustomer --logs-workspace-key $wsKey -o none
}
$profiles = az containerapp env workload-profile list -g $ResourceGroup -n $environment --query "[].name" -o tsv
if ($profiles -notcontains $profile) {
    az containerapp env workload-profile add -g $ResourceGroup -n $environment `
        --workload-profile-name $profile --workload-profile-type $profileType -o none
}

$image = "$registry.azurecr.io/prism-train:$ImageTag"
$PSNativeCommandUseErrorActionPreference = $false
$haveImage = @(az acr repository show-tags -n $registry --repository prism-train -o tsv 2>$null) -contains $ImageTag
$PSNativeCommandUseErrorActionPreference = $true
if (-not $haveImage) {
    az acr build -r $registry -t "prism-train:$ImageTag" --no-logs $PSScriptRoot
}

$jobExists = @(az containerapp job list -g $ResourceGroup --query "[].name" -o tsv) -contains $job
$envVars = @("AZURE_CLIENT_ID=$clientId", "PRISM_STORAGE_ACCOUNT=$storage")
if (-not $jobExists) {
    az containerapp job create -g $ResourceGroup -n $job --environment $environment `
        --trigger-type Manual --replica-timeout $ReplicaTimeoutSeconds --replica-retry-limit 0 `
        --parallelism 1 --replica-completion-count 1 `
        --workload-profile-name $profile --cpu $cpu --memory $memory `
        --image $image --registry-server "$registry.azurecr.io" --registry-identity $identityId `
        --mi-user-assigned $identityId --env-vars @envVars -o none
} else {
    az containerapp job update -g $ResourceGroup -n $job --workload-profile-name $profile `
        --cpu $cpu --memory $memory --image $image --replica-timeout $ReplicaTimeoutSeconds `
        --set-env-vars @envVars -o none
}
Write-Host "Ready: job=$job profile=$profile image=$image storage=$storage"
