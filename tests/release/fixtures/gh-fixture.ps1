$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($env:MOCK_GH_LOG) {
    Add-Content -LiteralPath $env:MOCK_GH_LOG -Value ($args -join ' ')
}

if ($args.Count -eq 2 -and $args[0] -ceq 'api' `
        -and $args[1] -ceq 'repos/sabbour/solstice/releases/tags/dev') {
    if ([string]::IsNullOrEmpty($env:MOCK_GH_RELEASE_JSON)) {
        throw 'MOCK_GH_RELEASE_JSON is not set.'
    }
    Write-Output $env:MOCK_GH_RELEASE_JSON
    exit 0
}

if ($args.Count -ge 3 -and $args[0] -ceq 'release' `
        -and $args[1] -ceq 'view' -and $args[2] -ceq 'dev') {
    if ($env:MOCK_GH_RELEASE_EXISTS -ceq '0') {
        Write-Output 'release not found'
        exit 1
    }
    Write-Output '{"tagName":"dev"}'
    exit 0
}

if ($args.Count -ge 3 -and $args[0] -ceq 'release' `
        -and $args[1] -ceq 'upload' -and $args[2] -ceq 'dev') {
    if ($env:MOCK_GH_UPLOAD_FAIL -ceq '1') {
        Write-Output 'upload failed'
        exit 9
    }
    exit 0
}

if ($args.Count -ge 3 -and $args[0] -ceq 'release' `
        -and ($args[1] -ceq 'create' -or $args[1] -ceq 'edit')) {
    exit 0
}

throw "Unexpected gh fixture call: $($args -join ' ')"
