# Renders PRISM training features on one Windows spot VM and then removes it.
# Run the actions in this order: Create, Stage, Prepare, Parity, Render, Status,
# Collect, Delete. The VM has no public IP and no inbound rules. All commands
# go through az vm run-command. The VM reads and writes one storage account
# with its managed identity through a service endpoint. The account accepts
# only Entra tokens, and its firewall opens only while this computer copies
# data. That account holds the factory content copy, so Delete removes the
# account with the VM, its disk, and its network.
param(
    [Parameter(Mandatory)][ValidateSet('Create', 'Stage', 'Prepare', 'Parity', 'Render', 'Status', 'Collect', 'Delete')]
    [string]$Action,
    [string]$ResourceGroup = 'rg-solstice-prism-train',
    [string]$Location = 'westus3',
    [string]$Size = 'Standard_F64als_v6',
    [string]$ImplFolder = (Join-Path $PSScriptRoot '..\..\..'),
    [string]$StageFolder = 'C:\Users\asabbour\SolsticeLocal\prism-vm-stage',
    [string]$OutputFolder = 'C:\Users\asabbour\SolsticeLocal\prism-synthesis\factory-data',
    [int]$ShardStart = 10,
    [int]$ShardEnd = 184,
    [int]$Workers = 60,
    [int]$Processes = 4,
    [int]$ParityShards = 2,
    [int]$Seed = 68,
    # Extra factory_dataset.py generate flags, for example feature bands and hop.
    [string]$GeneratorArgs = '',
    [string[]]$PresetRoot = @(),
    [string]$AssetRoot = '',
    # When set, the VM also sends full and separated features to data/<prefix> in the training account.
    [string]$TrainPrefix = '',
    # Separation processes on the VM after the render. Raw WAV audio stays on the VM.
    # Each process commits about 5 GB. Windows stops new allocations at the commit limit
    # (about 144 GB on Standard_F64als_v6), so 32 processes failed and 20 work.
    [int]$SeparateProcesses = 0,
    # Extra separate.py flags, for example --threads 2.
    [string]$SeparateArgs = '',
    # The render must end within this many hours. Azure deallocates the VM at that time.
    [int]$MaxHours = 4,
    # Stage only the probe, scripts, and tools. Use it after a probe or script change.
    [switch]$CodeOnly
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$vm = 'vm-prism-render'
$vnet = 'vnet-prism-render'
$nsg = 'nsg-prism-render'
$sub = az account show --query id -o tsv
$hash = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash(
    [Text.Encoding]::UTF8.GetBytes("$sub/$ResourceGroup/render"))).Replace('-', '').Substring(0, 8).ToLower()
$storage = "stprismvm$hash"
$blob = "https://$storage.blob.core.windows.net"
# setup.ps1 names the training account from the same subscription and group.
$trainStorage = 'stprism' + [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash(
    [Text.Encoding]::UTF8.GetBytes("$sub/$ResourceGroup"))).Replace('-', '').Substring(0, 8).ToLower()
$trainUrl = if ($TrainPrefix) { "https://$trainStorage.blob.core.windows.net/data/$TrainPrefix" } else { '' }
$roli = 'C:\Users\Public\Documents\ROLI'
$azcopy = Join-Path $StageFolder 'azcopy.exe'
$labelMap = "$OutputFolder-vm-label-map.json"

function Get-OptionValues([string]$name, [string]$value, [string[]]$fallback) {
    $items = @([regex]::Matches($value, '(?:[^\s"'']+|"[^"]*"|''[^'']*'')+') |
        ForEach-Object { $_.Value.Trim('"', "'") })
    $found = @()
    for ($i = 0; $i -lt $items.Count; $i++) {
        if ($items[$i] -eq $name -and $i + 1 -lt $items.Count) {
            $found += $items[$i + 1]
            $i++
        } elseif ($items[$i].StartsWith("$name=")) {
            $found += $items[$i].Substring($name.Length + 1)
        }
    }
    if ($found.Count) { @($found) } else { @($fallback) }
}

function Add-GeneratorRootArgs(
    [string]$arguments, [string[]]$presetRoots, [string]$assetRoot) {
    $rootArgs = [Collections.Generic.List[string]]::new()
    foreach ($root in $presetRoots) {
        $rootArgs.Add('--preset-root')
        $rootArgs.Add($root)
    }
    if ($assetRoot) {
        $rootArgs.Add('--asset-root')
        $rootArgs.Add($assetRoot)
    }
    $encoded = $rootArgs | ForEach-Object {
        if ($_ -match '\s') { '"' + $_ + '"' } else { $_ }
    }
    return ((@($arguments) + @($encoded)) -join ' ').Trim()
}

function Test-PathInside([string]$path, [string]$parent) {
    $path = [IO.Path]::GetFullPath($path).TrimEnd('\')
    $parent = [IO.Path]::GetFullPath($parent).TrimEnd('\')
    return $path.Equals($parent, [StringComparison]::OrdinalIgnoreCase) -or
        $path.StartsWith($parent + '\', [StringComparison]::OrdinalIgnoreCase)
}

$renderPresetRoots = if ($PresetRoot.Count) {
    @($PresetRoot)
} else {
    Get-OptionValues '--preset-root' $GeneratorArgs @("$roli\Equator2\Factory Library\Presets")
}
$renderAssetRoot = if ($AssetRoot) {
    $AssetRoot
} else {
    @(Get-OptionValues '--asset-root' $GeneratorArgs @("$roli\Equator2\Factory Library"))[0]
}
$configuredPresetRoots = @(Get-OptionValues '--preset-root' $GeneratorArgs @())
$configuredAssetRoot = @(Get-OptionValues '--asset-root' $GeneratorArgs @())
if (($PresetRoot.Count -or $AssetRoot) -and
        ($configuredPresetRoots.Count -or $configuredAssetRoot.Count)) {
    throw 'Pass preset roots and asset root either in GeneratorArgs or as script parameters, not both.'
}
if ($PresetRoot.Count -or $AssetRoot) {
    $GeneratorArgs = Add-GeneratorRootArgs $GeneratorArgs $PresetRoot $AssetRoot
}

function Invoke-Vm([string]$script, [hashtable]$parameters = @{}) {
    $file = Join-Path $StageFolder "run-$([guid]::NewGuid()).ps1"
    $header = ($parameters.GetEnumerator() | ForEach-Object { "`$$($_.Key) = '$($_.Value)'" }) -join "`n"
    Set-Content $file "$header`n$script"
    try {
        $result = az vm run-command invoke -g $ResourceGroup -n $vm --command-id RunPowerShellScript `
            --scripts "@$file" -o json | ConvertFrom-Json
        $result.value | ForEach-Object { if ($_.message) { Write-Host $_.message } }
        # A run command succeeds even when its script throws, so check the error stream.
        if (($result.value | Where-Object code -match 'StdErr').message -match 'FullyQualifiedErrorId') {
            throw 'The VM script failed.'
        }
    } finally { Remove-Item $file }
}

# azcopy times out when it asks az for a token, so it gets a user delegation SAS
# instead. Entra signs the SAS. It lives for 12 hours and stays in memory only.
$sasCache = @{}
function Get-Url([string]$path) {
    $container, $rest = $path -split '/', 2
    if (-not $sasCache[$container]) {
        $expiry = (Get-Date).ToUniversalTime().AddHours(12).ToString('yyyy-MM-ddTHH:mmZ')
        $sasCache[$container] = az storage container generate-sas --account-name $storage -n $container `
            --as-user --auth-mode login --permissions racwl --expiry $expiry -o tsv
        # The key starts now by this computer's clock. Storage can be a second behind.
        Start-Sleep 5
    }
    "$blob/$container/$rest`?$($sasCache[$container])"
}

function Copy-Up([string]$source, [string]$target) {
    & $azcopy copy $source (Get-Url $target) --recursive --log-level ERROR --output-level essential
    if ($LASTEXITCODE) { throw "azcopy upload failed: $source" }
}

# Global Secure Access sends this computer's storage traffic from addresses that
# change, so an IP rule does not work. The firewall opens only while this
# computer copies data. Every request still needs an Entra token with a data
# role, because the account has no shared keys and no public containers.
function Use-OpenStorage([scriptblock]$work) {
    az storage account update -g $ResourceGroup -n $storage --default-action Allow -o none
    try {
        Start-Sleep 30
        & $work
    } finally {
        az storage account update -g $ResourceGroup -n $storage --default-action Deny -o none
    }
}

switch ($Action) {
    'Create' {
        if (-not (az group exists -n $ResourceGroup | ConvertFrom-Json)) {
            az group create -n $ResourceGroup -l eastus --tags project=solstice issue=68 -o none
        }
        az storage account create -g $ResourceGroup -n $storage -l $Location --sku Standard_LRS --kind StorageV2 `
            --allow-shared-key-access false --allow-blob-public-access false --min-tls-version TLS1_2 `
            --default-action Deny --bypass AzureServices -o none
        az network nsg create -g $ResourceGroup -n $nsg -l $Location -o none
        az network vnet create -g $ResourceGroup -n $vnet -l $Location --address-prefixes 10.50.0.0/16 `
            --subnet-name render --subnet-prefixes 10.50.0.0/24 -o none
        az network vnet subnet update -g $ResourceGroup --vnet-name $vnet -n render `
            --service-endpoints Microsoft.Storage --network-security-group $nsg --default-outbound-access true -o none
        $subnetId = az network vnet subnet show -g $ResourceGroup --vnet-name $vnet -n render --query id -o tsv
        az storage account network-rule add -g $ResourceGroup --account-name $storage --subnet $subnetId -o none
        # Nobody signs in to the VM. The password exists only because Windows needs one.
        $password = 'P' + [guid]::NewGuid().ToString('N') + '!a'
        az vm create -g $ResourceGroup -n $vm -l $Location --size $Size `
            --image MicrosoftWindowsServer:WindowsServer:2022-datacenter-azure-edition:latest `
            --priority Spot --eviction-policy Deallocate --max-price -1 `
            --subnet $subnetId --public-ip-address= --nsg= `
            --os-disk-size-gb 256 --storage-sku Premium_LRS --os-disk-delete-option Delete --nic-delete-option Delete `
            --admin-username prismadmin --admin-password $password --assign-identity '[system]' -o none
        $principal = az vm show -g $ResourceGroup -n $vm --query identity.principalId -o tsv
        $storageId = az storage account show -g $ResourceGroup -n $storage --query id -o tsv
        $me = az ad signed-in-user show --query id -o tsv
        az role assignment create --assignee-object-id $principal --assignee-principal-type ServicePrincipal `
            --role 'Storage Blob Data Contributor' --scope $storageId -o none
        az role assignment create --assignee-object-id $me --assignee-principal-type User `
            --role 'Storage Blob Data Contributor' --scope $storageId -o none
        # The VM deallocates itself when the render ends.
        $vmId = az vm show -g $ResourceGroup -n $vm --query id -o tsv
        az role assignment create --assignee-object-id $principal --assignee-principal-type ServicePrincipal `
            --role 'Virtual Machine Contributor' --scope $vmId -o none
        $trainId = az storage account list -g $ResourceGroup --query "[?name=='$trainStorage'].id" -o tsv
        if ($trainId) {
            az role assignment create --assignee-object-id $principal --assignee-principal-type ServicePrincipal `
                --role 'Storage Blob Data Contributor' --scope $trainId -o none
        }
        Write-Host "Created $vm ($Size spot) and $storage. Wait a few minutes for the roles, then run Stage."
    }
    'Stage' {
        $generatorSource = Join-Path $ImplFolder 'tools\prism\synthesis\factory_dataset.py'
        if (-not (Test-Path $generatorSource)) {
            throw "PRISM generator source is missing: $generatorSource"
        }
        $roliPresetRoot = "$roli\Equator2\Factory Library\Presets"
        $roliAssetRoot = "$roli\Equator2\Factory Library"
        foreach ($root in $renderPresetRoots) {
            if (-not (Test-PathInside (Resolve-Path $root).Path
                    (Resolve-Path $roliPresetRoot).Path)) {
                throw "Preset root is outside the staged ROLI preset folder: $root"
            }
        }
        if (-not (Test-PathInside (Resolve-Path $renderAssetRoot).Path
                (Resolve-Path $roliAssetRoot).Path)) {
            throw "Asset root is outside the staged ROLI library: $renderAssetRoot"
        }
        New-Item -ItemType Directory -Force (Split-Path $labelMap) | Out-Null
        if ($CodeOnly) {
            python (Join-Path $PSScriptRoot 'local_label_map.py') validate --map $labelMap `
                @($renderPresetRoots | ForEach-Object { '--preset-root', $_ }) `
                --asset-root $renderAssetRoot
            if ($LASTEXITCODE) { throw 'CodeOnly requires the unchanged render label map.' }
        } else {
            python (Join-Path $PSScriptRoot 'local_label_map.py') snapshot `
                --output $labelMap `
                @($renderPresetRoots | ForEach-Object { '--preset-root', $_ }) `
                --asset-root $renderAssetRoot
            if ($LASTEXITCODE) { throw 'Could not save the local render label map.' }
        }
        # The data container gets factory content and tools. It never goes to Git or to the training account.
        Use-OpenStorage {
            az storage container create --account-name $storage -n stage --auth-mode login -o none
            az storage container create --account-name $storage -n out --auth-mode login -o none
            az storage container create --account-name $storage -n parity --auth-mode login -o none
            if (-not $CodeOnly) {
                Copy-Up "$roli\Equator2" 'stage/ROLI'
                Copy-Up "$roli\Soundpacks" 'stage/ROLI'
            }
            $probe = Join-Path $ImplFolder 'build\prism-vm-probe'
            foreach ($f in 'solstice_prism_synth_probe.exe', 'onnxruntime.dll') { Copy-Up (Join-Path $probe $f) "stage/probe/$f" }
            Copy-Up (Join-Path $ImplFolder 'tools\prism\synthesis\*.py') 'stage/synthesis'
            Copy-Up (Join-Path $StageFolder 'wheels') 'stage/tools'
            Copy-Up (Join-Path $PSScriptRoot 'sanitize_dataset.py') 'stage/tools/sanitize_dataset.py'
            Copy-Up (Join-Path $PSScriptRoot 'local_label_map.py') 'stage/tools/local_label_map.py'
            # The separation model is the app model. The note patterns hold note lists only, no audio.
            foreach ($f in 'python-embed.zip', 'vc_redist.x64.exe', 'azcopy.exe', 'htdemucs_6s_fp16weights.onnx', 'round2-note-patterns.json') {
                Copy-Up (Join-Path $StageFolder $f) "stage/tools/$f"
            }
        }
        python (Join-Path $PSScriptRoot 'local_label_map.py') validate --map $labelMap `
            @($renderPresetRoots | ForEach-Object { '--preset-root', $_ }) `
            --asset-root $renderAssetRoot
        if ($LASTEXITCODE) { throw 'Factory inputs changed while Stage was running.' }
    }
    'Prepare' {
        Invoke-Vm (Get-Content (Join-Path $PSScriptRoot 'vm-prepare.ps1') -Raw) @{ Blob = $blob }
    }
    'Parity' {
        # The VM and this computer render the same first shards. The labels must match
        # exactly, and the features must match to float16 rounding.
        Invoke-Vm (Get-Content (Join-Path $PSScriptRoot 'vm-parity.ps1') -Raw) @{
            Blob = $blob; Seed = $Seed; ShardStart = 0; ShardEnd = $ParityShards; Workers = $Workers
            GeneratorArgs = $GeneratorArgs }
        $vmFolder = Join-Path $StageFolder 'parity-vm'
        $localFolder = Join-Path $StageFolder 'parity-local'
        Use-OpenStorage {
            & $azcopy copy (Get-Url 'parity/*') $vmFolder --log-level ERROR --output-level essential
            if ($LASTEXITCODE) { throw 'azcopy parity download failed' }
        }
        $env:PRISM_PROBE = Join-Path $ImplFolder 'build\prism-vm-probe\solstice_prism_synth_probe.exe'
        python (Join-Path $ImplFolder 'tools\prism\synthesis\factory_dataset.py') generate --output $localFolder `
            --shard-start 0 --shard-end $ParityShards --workers 8 --seed $Seed `
            @(-split $GeneratorArgs.Replace('C:\prism\tools\', "$StageFolder\").Replace('C:\prism\raw', "$StageFolder\parity-local-raw") | Where-Object { $_ })
        @'
import json, sys
from pathlib import Path
import numpy as np
vm, local = Path(sys.argv[1]), Path(sys.argv[2])
# NumPy versions differ in the last bit of float labels. The preset text uses 7 digits.
def norm(x):
    if isinstance(x, float):
        return round(x, 9)
    if isinstance(x, dict):
        return {k: norm(v) for k, v in x.items()}
    if isinstance(x, list):
        return [norm(v) for v in x]
    return x
worst = 0.0
for shard in sorted(vm.glob("*.npz")):
    a, b = np.load(shard), np.load(local / shard.name)
    rows_a = json.loads(shard.with_suffix(".json").read_text())
    rows_b = json.loads((local / shard.name).with_suffix(".json").read_text())
    # A local ARM64 build can differ from the AMD64 build in the last bits of raw audio,
    # and a local --verify run marks rows as replayed. Training reads only the features.
    audio = sum(x.get("audio_sha256") != y.get("audio_sha256") for x, y in zip(rows_a, rows_b))
    for row in rows_a + rows_b:
        row.pop("audio_sha256", None)
        row.pop("replayed", None)
    assert norm(rows_a) == norm(rows_b), shard.name + ": labels differ"
    assert (a["grids"] == b["grids"]).all(), shard.name + ": note grids differ"
    diff = np.abs(a["features"].astype(np.float32) - b["features"].astype(np.float32))
    worst = max(worst, float(diff.max()))
    print(shard.name, "clips", len(rows_a), "raw audio differs", audio, "feature max", float(diff.max()),
          "mean", float(diff.mean()))
assert worst <= 0.1, "features differ by %.3f" % worst
print("parity pass")
'@ | python - $vmFolder $localFolder
        if ($LASTEXITCODE) { throw 'Parity failed. Do not run Render.' }
    }
    'Render' {
        if (-not (Test-Path $labelMap)) { throw 'Stage must create the render label map.' }
        python (Join-Path $PSScriptRoot 'local_label_map.py') validate --map $labelMap `
            @($renderPresetRoots | ForEach-Object { '--preset-root', $_ }) `
            --asset-root $renderAssetRoot
        if ($LASTEXITCODE) { throw 'The factory library no longer matches the render label map.' }
        $binding = (Get-Content $labelMap -Raw | ConvertFrom-Json).binding
        # Azure deallocates the VM at this UTC time even if the render task cannot.
        $stop = (Get-Date).ToUniversalTime().AddHours($MaxHours).ToString('HHmm')
        az vm auto-shutdown -g $ResourceGroup -n $vm --time $stop --location $Location -o none
        Write-Host "Backstop: Azure deallocates $vm at $stop UTC."
        Invoke-Vm (Get-Content (Join-Path $PSScriptRoot 'vm-render.ps1') -Raw) @{
            Blob = $blob; ShardStart = $ShardStart; ShardEnd = $ShardEnd; Workers = $Workers
            Processes = $Processes; Seed = $Seed; GeneratorArgs = $GeneratorArgs; TrainUrl = $trainUrl
            SeparateProcesses = $SeparateProcesses; SeparateArgs = $SeparateArgs
            Binding = $binding; PresetRoots = ($renderPresetRoots -join ';'); AssetRoot = $renderAssetRoot }
    }
    'Status' {
        $power = az vm get-instance-view -g $ResourceGroup -n $vm --query "instanceView.statuses[1].code" -o tsv
        Write-Host $power
        if ($power -ne 'PowerState/running') {
            Write-Host "VM state: $power. After Render finishes, run Collect."
            return
        }
        Invoke-Vm @'
Get-ScheduledTask prism-render | Select-Object -ExpandProperty State
Get-Content C:\prism\render.log -Tail 3 -ErrorAction SilentlyContinue
Get-ChildItem C:\prism\render-*.log | ForEach-Object { Get-Content $_ -Tail 1 }
Get-ChildItem C:\prism\render-*.err | Where-Object Length | ForEach-Object { Get-Content $_ -Tail 2 }
'@
    }
    'Collect' {
        # Only features, labels, and the skip lists come back. They go to a separate
        # folder first, because the local shards share manifest.json and skipped.jsonl.
        $vmOut = "$OutputFolder-vm"
        New-Item -ItemType Directory -Force $vmOut, $OutputFolder | Out-Null
        Use-OpenStorage {
            & $azcopy copy (Get-Url 'out/*') $vmOut --recursive --include-pattern '*.npz;*.json;*.jsonl' --log-level ERROR
            if ($LASTEXITCODE) { throw 'azcopy download failed' }
        }
        Copy-Item $labelMap (Join-Path $vmOut 'render-label-map.json')
        # A render with -TrainPrefix sends fine transfer folders here and to
        # training storage. Collect does not merge them with local fine features.
        if (Test-Path "$vmOut\factory-data") {
            Write-Host "Fine transfer folders are in $vmOut and in the training account."
            Write-Host "Local render label map: $labelMap"
            return
        }
        @'
import json, shutil, sys
from pathlib import Path
vm, out = Path(sys.argv[1]), Path(sys.argv[2])
copied = 0
for f in sorted(vm.glob("[0-9]*.np*")) + sorted(vm.glob("[0-9]*.json")):
    if not (out / f.name).exists():
        shutil.copy2(f, out / f.name)
        copied += 1
shutil.copy2(vm / "manifest.json", out / "manifest-vm.json")
rows = {}
for source in (out / "skipped.jsonl", vm / "skipped.jsonl"):
    if source.exists():
        for line in source.read_text().splitlines():
            if line:
                rows[json.loads(line)["preset"]] = line
lines = [rows[k] for k in sorted(rows)]
(out / "skipped.jsonl").write_text("".join(l + "\n" for l in lines))
(out / "skipped.json").write_text(json.dumps(dict(count=len(lines), presets=[json.loads(l) for l in lines])))
print("copied", copied, "files; skipped presets", len(lines))
'@ | python - $vmOut $OutputFolder
        if ($LASTEXITCODE) { throw 'Merge failed' }
    }
    'Delete' {
        $schedule = "shutdown-computevm-$vm"
        if (az resource list -g $ResourceGroup --query "[?name=='$schedule'].id" -o tsv) {
            az resource delete -g $ResourceGroup -n $schedule --resource-type Microsoft.DevTestLab/schedules -o none
        }
        az vm delete -g $ResourceGroup -n $vm --yes -o none
        az storage account delete -g $ResourceGroup -n $storage --yes -o none
        az network vnet delete -g $ResourceGroup -n $vnet -o none
        az network nsg delete -g $ResourceGroup -n $nsg -o none
        # A subscription policy adds an NRMS network security group for each new network.
        az network nsg list -g $ResourceGroup --query "[?contains(name, '$vnet')].name" -o tsv |
            ForEach-Object { az network nsg delete -g $ResourceGroup -n $_ -o none }
        $left = az resource list -g $ResourceGroup --query "[].name" -o tsv | Where-Object { $_ -match "prism-render|$storage" }
        if ($left) { throw "Still present: $left" }
        Write-Host 'Deleted the VM, its OS disk and NIC, the network, and the storage account with the factory copy.'
    }
}
