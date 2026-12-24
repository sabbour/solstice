# Runs on the render VM through az vm run-command as SYSTEM. render-vm.ps1 puts
# $Blob, $Seed, $ShardStart, $ShardEnd, $Workers, and $GeneratorArgs in front of this script.
# It renders a few shards with the same code and seed as the full render and
# uploads them to the parity container. render-vm.ps1 then renders the same
# shards on the local computer and compares the two.
$ErrorActionPreference = 'Stop'
$root = 'C:\prism'
$out = "$root\parity"
Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $out | Out-Null
$env:PRISM_PROBE = "$root\probe\solstice_prism_synth_probe.exe"
$env:PRISM_LAB_DIR = "$root\lab"
$started = Get-Date
# Windows PowerShell 5.1 stops on the first stderr line, so the output goes to a file.
$ErrorActionPreference = 'Continue'
& "$root\python\python.exe" "$root\synthesis\factory_dataset.py" generate --output $out `
    --shard-start $ShardStart --shard-end $ShardEnd --workers $Workers --seed $Seed @(-split $GeneratorArgs.Replace('C:\prism\raw', 'C:\prism\parity-raw') | Where-Object { $_ }) *> "$root\parity.log"
$code = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
Get-Content "$root\parity.log" -Tail 12
if ($code) { throw 'Parity render failed' }
"Rendered shards $ShardStart to $($ShardEnd - 1) in $([int]((Get-Date) - $started).TotalSeconds) s"
$env:AZCOPY_AUTO_LOGIN_TYPE = 'MSI'
& "$root\azcopy.exe" copy "$out\*" "$Blob/parity" --log-level ERROR --output-level quiet
if ($LASTEXITCODE) { throw 'azcopy upload failed' }
'Uploaded.'
