$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($args.Count -ne 2 -or $args[0] -cne 'api' `
        -or $args[1] -cne 'repos/sabbour/solstice/releases/tags/dev') {
    throw "Unexpected gh fixture call: $($args -join ' ')"
}
if ([string]::IsNullOrEmpty($env:MOCK_GH_RELEASE_JSON)) {
    throw 'MOCK_GH_RELEASE_JSON is not set.'
}
Write-Output $env:MOCK_GH_RELEASE_JSON
