[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string] $Executable,

    [Parameter(Mandatory)]
    [ValidateSet('Stable', 'Dev', 'Local')]
    [string] $Channel,

    [Parameter(Mandatory)]
    [string] $Version,

    [Parameter(Mandatory)]
    [string] $Commit,

    [Parameter(Mandatory)]
    [string] $OutputDirectory
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($Commit -cnotmatch '^[0-9a-f]{40}$') {
    throw "The expected build commit is not a full Git SHA: $Commit"
}

New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$stampPath = Join-Path $OutputDirectory `
    (".build-stamp-" + [Guid]::NewGuid().ToString('N') + ".json")
try {
    $process = Start-Process -FilePath $Executable `
        -ArgumentList @('--build-stamp-file', "`"$stampPath`"") `
        -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        throw "The packaged Solstice executable returned stamp exit code $($process.ExitCode)."
    }

    $stamp = Get-Content -Raw -LiteralPath $stampPath | ConvertFrom-Json
    $actual = [ordered] @{
        channel = [string] $stamp.channel
        version = [string] $stamp.version
        commit = [string] $stamp.commit
    }
    $expected = [ordered] @{
        channel = $Channel
        version = $Version
        commit = $Commit
    }
    foreach ($key in $expected.Keys) {
        if ($actual[$key] -cne $expected[$key]) {
            throw "The packaged Solstice stamp has $key '$($actual[$key])'. Expected '$($expected[$key])'."
        }
    }
}
finally {
    Remove-Item -LiteralPath $stampPath -Force -ErrorAction SilentlyContinue
}
