$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($env:MOCK_GH_LOG) {
    Add-Content -LiteralPath $env:MOCK_GH_LOG -Value ($args -join ' ')
}

function Write-MockRelease {
    if ($env:MOCK_GH_RELEASE_EXISTS -ceq '0' `
            -and (-not $env:MOCK_GH_RELEASE_CREATE_STATE `
                -or -not (Test-Path -LiteralPath $env:MOCK_GH_RELEASE_CREATE_STATE))) {
        return
    }
    if ([string]::IsNullOrEmpty($env:MOCK_GH_RELEASE_JSON)) {
        throw 'MOCK_GH_RELEASE_JSON is not set.'
    }
    $release = $env:MOCK_GH_RELEASE_JSON | ConvertFrom-Json
    if ($env:MOCK_GH_STAGED_STATE_FILE `
            -and (Test-Path -LiteralPath $env:MOCK_GH_STAGED_STATE_FILE)) {
        $failureMarker = "$env:MOCK_GH_STAGED_STATE_FILE.verify-failed"
        if ($env:MOCK_GH_VERIFY_AFTER_UPLOAD_FAIL -ceq '1' `
                -and -not (Test-Path -LiteralPath $failureMarker)) {
            Set-Content -LiteralPath $failureMarker -Value 'failed' -Encoding ascii
            Write-Output 'verification lookup failed'
            exit 13
        }
        $staged = [ordered] @{
            id = 906588174
            name = $env:MOCK_GH_STAGED_NAME
            size = [int64] $env:MOCK_GH_STAGED_SIZE
            digest = $env:MOCK_GH_STAGED_DIGEST
            state = 'uploaded'
        }
        $stagedChecksum = [ordered] @{
            id = 906588175
            name = "$env:MOCK_GH_STAGED_NAME.sha256"
            size = [int64] $env:MOCK_GH_STAGED_CHECKSUM_SIZE
            digest = $env:MOCK_GH_STAGED_CHECKSUM_DIGEST
            state = 'uploaded'
        }
        $release.assets = @($release.assets) + @($staged) + @($stagedChecksum)
    }
    Write-Output ($release | ConvertTo-Json -Compress -Depth 7)
}

if ($args.Count -eq 2 -and $args[0] -ceq 'api' `
        -and $args[1] -ceq 'repos/sabbour/solstice/releases?per_page=100') {
    "[$(& Write-MockRelease)]"
    exit 0
}

if ($args.Count -eq 2 -and $args[0] -ceq 'api' `
        -and $args[1] -match 'repos/sabbour/solstice/releases/\d+$') {
    Write-MockRelease
    exit 0
}

if ($args.Count -ge 3 -and $args[0] -ceq 'api' `
        -and $args[1] -ceq '--method' -and $args[2] -ceq 'PATCH' `
        -and $args[3] -match 'releases/assets/\d+$') {
    $nameArgument = @($args | Where-Object { $_ -like 'name=*' }) |
        Select-Object -First 1
    $name = if ($nameArgument) {
        [string] $nameArgument -replace '^name=', ''
    } else {
        ''
    }
    Write-Output ([ordered] @{
        id = [int64] (($args[3] -split '/')[-1])
        name = $name
    } | ConvertTo-Json -Compress)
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
    $installerUpload = @($args | Where-Object {
        $_ -match 'Solstice-dev-windows-x64-setup-[0-9a-f]{40}\.exe$'
    }).Count -gt 0
    if ($env:MOCK_GH_UPLOAD_FAIL -ceq '1' `
            -or ($env:MOCK_GH_INSTALLER_UPLOAD_FAIL -ceq '1' -and $installerUpload)) {
        Write-Output 'upload failed'
        exit 9
    }
    if ($installerUpload -and $env:MOCK_GH_STAGED_STATE_FILE) {
        Set-Content -LiteralPath $env:MOCK_GH_STAGED_STATE_FILE `
            -Value 'uploaded' -Encoding ascii
    }
    exit 0
}

if ($args.Count -ge 3 -and $args[0] -ceq 'release' `
        -and ($args[1] -ceq 'create' -or $args[1] -ceq 'edit')) {
    if ($args[1] -ceq 'create' -and $env:MOCK_GH_RELEASE_CREATE_STATE) {
        Set-Content -LiteralPath $env:MOCK_GH_RELEASE_CREATE_STATE `
            -Value 'created' -Encoding ascii
    }
    exit 0
}

throw "Unexpected gh fixture call: $($args -join ' ')"
