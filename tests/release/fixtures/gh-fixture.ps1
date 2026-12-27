function Invoke-MockGh {
    param([object[]] $Arguments)

    $ErrorActionPreference = 'Stop'
    Set-StrictMode -Version Latest

    if ($env:MOCK_GH_LOG) {
        Add-Content -LiteralPath $env:MOCK_GH_LOG -Value ($Arguments -join ' ')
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
                $global:LASTEXITCODE = 13
                return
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

    if ($Arguments.Count -eq 2 -and $Arguments[0] -ceq 'api' `
            -and $Arguments[1] -ceq 'repos/sabbour/solstice/releases?per_page=100') {
        "[$(& Write-MockRelease)]"
        return
    }

    if ($Arguments.Count -eq 2 -and $Arguments[0] -ceq 'api' `
            -and $Arguments[1] -match 'repos/sabbour/solstice/releases/\d+$') {
        Write-MockRelease
        return
    }

    if ($Arguments.Count -ge 3 -and $Arguments[0] -ceq 'api' `
            -and $Arguments[1] -ceq '--method' -and $Arguments[2] -ceq 'PATCH' `
            -and $Arguments[3] -match 'releases/assets/\d+$') {
        $nameArgument = @($Arguments | Where-Object { $_ -like 'name=*' }) |
            Select-Object -First 1
        $name = if ($nameArgument) {
            [string] $nameArgument -replace '^name=', ''
        } else {
            ''
        }
        Write-Output ([ordered] @{
            id = [int64] (($Arguments[3] -split '/')[-1])
            name = $name
        } | ConvertTo-Json -Compress)
        return
    }

    if ($Arguments.Count -ge 3 -and $Arguments[0] -ceq 'release' `
            -and $Arguments[1] -ceq 'view' -and $Arguments[2] -ceq 'dev') {
        if ($env:MOCK_GH_RELEASE_EXISTS -ceq '0') {
            Write-Output 'release not found'
            $global:LASTEXITCODE = 1
            return
        }
        Write-Output '{"tagName":"dev"}'
        return
    }

    if ($Arguments.Count -ge 3 -and $Arguments[0] -ceq 'release' `
            -and $Arguments[1] -ceq 'upload' -and $Arguments[2] -ceq 'dev') {
        $installerUpload = @($Arguments | Where-Object {
            $_ -match 'Solstice-dev-windows-x64-setup-[0-9a-f]{40}\.exe$'
        }).Count -gt 0
        if ($env:MOCK_GH_UPLOAD_FAIL -ceq '1' `
                -or ($env:MOCK_GH_INSTALLER_UPLOAD_FAIL -ceq '1' -and $installerUpload)) {
            Write-Output 'upload failed'
            $global:LASTEXITCODE = 9
            return
        }
        if ($installerUpload -and $env:MOCK_GH_STAGED_STATE_FILE) {
            Set-Content -LiteralPath $env:MOCK_GH_STAGED_STATE_FILE `
                -Value 'uploaded' -Encoding ascii
        }
        return
    }

    if ($Arguments.Count -ge 3 -and $Arguments[0] -ceq 'release' `
            -and ($Arguments[1] -ceq 'create' -or $Arguments[1] -ceq 'edit')) {
        if ($Arguments[1] -ceq 'create' -and $env:MOCK_GH_RELEASE_CREATE_STATE) {
            Set-Content -LiteralPath $env:MOCK_GH_RELEASE_CREATE_STATE `
                -Value 'created' -Encoding ascii
        }
        return
    }

    throw "Unexpected gh fixture call: $($Arguments -join ' ')"
}

$global:LASTEXITCODE = 0
if ($env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY -ne '1') {
    Invoke-MockGh -Arguments @($args)
    exit $global:LASTEXITCODE
}
