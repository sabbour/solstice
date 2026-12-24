# Runs on the render VM through az vm run-command as SYSTEM. render-vm.ps1 puts
# $Blob in front of this script. It copies the staged factory content to the
# standard ROLI folder, so the probe finds wavetables and samples the same way
# as on the local computer. It also unpacks the probe, the Python scripts, and
# an embedded Python with NumPy into C:\prism.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = 'C:\prism'
$roli = 'C:\Users\Public\Documents\ROLI'
New-Item -ItemType Directory -Force $root, "$root\lab", "$root\out", $roli | Out-Null
Add-MpPreference -ExclusionPath $root, $roli -ErrorAction SilentlyContinue
# The image partition fills only 127 GB of the OS disk. Raw separation clips need the rest.
$max = (Get-PartitionSupportedSize -DriveLetter C).SizeMax
if ((Get-Partition -DriveLetter C).Size -lt $max) { Resize-Partition -DriveLetter C -Size $max }
# The local computer allows long paths too, and some factory sample paths are long.
Set-ItemProperty HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem LongPathsEnabled 1

# azcopy is in the stage container, so the first copy uses a plain managed identity request.
$token = (Invoke-RestMethod -Headers @{ Metadata = 'true' } -UseBasicParsing `
    'http://169.254.169.254/metadata/identity/oauth2/token?api-version=2018-02-01&resource=https://storage.azure.com/').access_token
Invoke-WebRequest "$Blob/stage/tools/azcopy.exe" -UseBasicParsing -OutFile "$root\azcopy.exe" `
    -Headers @{ Authorization = "Bearer $token"; 'x-ms-version' = '2021-08-06' }

$env:AZCOPY_AUTO_LOGIN_TYPE = 'MSI'
function Copy-Down([string]$source, [string]$target) {
    & "$root\azcopy.exe" copy "$Blob/$source" $target --recursive --log-level ERROR --output-level quiet
    if ($LASTEXITCODE) { throw "azcopy download failed: $source" }
}
Copy-Down 'stage/ROLI/*' $roli
Copy-Down 'stage/probe/*' "$root\probe"
Copy-Down 'stage/synthesis/*' "$root\synthesis"
Copy-Down 'stage/tools/*' "$root\tools"

# onnxruntime.dll needs the Visual C++ runtime. The image does not have it.
& "$root\tools\vc_redist.x64.exe" /install /quiet /norestart | Out-Null

$python = "$root\python"
if (-not (Test-Path "$python\python.exe")) {
    Expand-Archive "$root\tools\python-embed.zip" $python -Force
    # Wheels are zip files. NumPy, SciPy, and ONNX Runtime with their dependencies are in tools\wheels.
    foreach ($wheel in Get-ChildItem "$root\tools\wheels" -Filter '*.whl') {
        $zip = Join-Path $env:TEMP ($wheel.BaseName + '.zip')
        Copy-Item $wheel.FullName $zip
        Expand-Archive $zip "$python\Lib\site-packages" -Force
        Remove-Item $zip
    }
    # The embedded Python reads its module path only from the ._pth file.
    $pth = Get-ChildItem $python -Filter 'python*._pth' | Select-Object -First 1
    $zip = (Get-ChildItem $python -Filter 'python3*.zip' | Select-Object -First 1).Name
    Set-Content $pth.FullName "$zip`n.`nLib\site-packages`n$root\synthesis`nimport site" -Encoding ascii
}

$env:PRISM_PROBE = "$root\probe\solstice_prism_synth_probe.exe"
$env:PRISM_LAB_DIR = "$root\lab"
# Windows PowerShell 5.1 drops quotes in native arguments, so the check runs from a file.
Set-Content "$root\check.py" @'
import numpy, scipy, onnxruntime, factory_dataset as d
paths = d.preset_paths(r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library\Presets")
catalog = d.assets(r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library")
print("numpy", numpy.__version__, "scipy", scipy.__version__, "onnxruntime", onnxruntime.__version__, "presets", len(paths), "wavetables", len(catalog["wavetable"]),
      "samples", len(catalog["sampler"]))
renderer = d.lab.Renderer(workers=1)
try:
    print("first preset peak", float(abs(d.render(renderer, paths[0], [[60, .1, 1.0]], 100)).max()))
finally:
    renderer.close()
'@
& "$python\python.exe" "$root\check.py"
if ($LASTEXITCODE) { throw 'Python check failed' }
$files = Get-ChildItem $roli -Recurse -File -ErrorAction SilentlyContinue | Measure-Object Length -Sum
"ROLI files: $($files.Count), $([math]::Round($files.Sum / 1GB, 2)) GB"
"CPUs: $([Environment]::ProcessorCount)"
# The render task calls Azure Resource Manager to deallocate the VM, so it needs outbound access.
try { Invoke-WebRequest https://management.azure.com/ -UseBasicParsing -TimeoutSec 20 | Out-Null; 'ARM reachable' }
catch { if ($_.Exception.Response) { 'ARM reachable' } else { throw "Azure Resource Manager is not reachable: $_" } }
'Prepared.'
