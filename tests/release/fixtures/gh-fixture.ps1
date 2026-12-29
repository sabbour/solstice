function Invoke-MockGh {
    param([object[]] $Arguments)

    $ErrorActionPreference = 'Stop'
    Set-StrictMode -Version Latest

    if ($env:MOCK_GH_LOG) {
        Add-Content -LiteralPath $env:MOCK_GH_LOG -Value ($Arguments -join ' ')
    }

    if ($env:MOCK_GH_STATE_FILE) {
        $statePath = $env:MOCK_GH_STATE_FILE
        $state = Get-Content -Raw -LiteralPath $statePath | ConvertFrom-Json
        $save = { [IO.File]::WriteAllText($statePath, ($state | ConvertTo-Json -Depth 15 -Compress)) }
        $failure = {
            param($Operation, $Key)
            if ($env:MOCK_GH_FAILURE -cne "$Operation`:$Key") { return $false }
            $marker = "$statePath.failure"
            if (Test-Path -LiteralPath $marker) { return $false }
            Set-Content -LiteralPath $marker -Value 'failed'
            return $true
        }
        $transport = {
            param($Operation, $Key)
            if (-not $env:MOCK_GH_TRANSPORT) { return $null }
            $rules = [object[]] (ConvertFrom-Json -InputObject $env:MOCK_GH_TRANSPORT)
            for ($index = 0; $index -lt $rules.Count; ++$index) {
                $rule = $rules[$index]
                if ($rule.operation -cne $Operation -or $rule.key -cne $Key) { continue }
                if ($rule.PSObject.Properties.Name -contains 'after') {
                    $log = @(Get-Content -LiteralPath $env:MOCK_GH_LOG)
                    if (-not @($log | Where-Object { $_ -match $rule.after }).Count) { continue }
                }
                $marker = "$statePath.transport-$index"
                $count = if (Test-Path -LiteralPath $marker) { [int] (Get-Content -LiteralPath $marker) } else { 0 }
                if ($count -ge $rule.count) { continue }
                Set-Content -LiteralPath $marker -Value ($count + 1)
                return $rule
            }
            return $null
        }
        $transportError = {
            param($Rule)
            if ($null -eq $Rule) { return }
            Write-Output $Rule.message
            $global:LASTEXITCODE = 1
        }
        $asset = {
            param($Name)
            $matches = @($state.release.assets | Where-Object { $_.name -ceq $Name })
            if ($matches.Count -gt 1) { throw "Duplicate fake asset: $Name" }
            return $matches | Select-Object -First 1
        }
        $addAsset = {
            param($Path)
            $name = Split-Path -Leaf $Path
            if ($null -ne (& $asset $name)) { throw "Fake asset already exists: $name" }
            $hash = [Security.Cryptography.SHA256]::Create()
            try {
                $bytes = [IO.File]::ReadAllBytes($Path)
                $digest = 'sha256:' + [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant()
            } finally { $hash.Dispose() }
            $state.nextId = [int64] $state.nextId + 1
            $id = [int64] $state.nextId
            if ($env:MOCK_GH_BAD_DIGEST -ceq $name) {
                $digest = 'sha256:' + ('0' * 64)
            }
            $state.release.assets = @($state.release.assets) + @([pscustomobject] @{
                id = $id; name = $name; size = $bytes.Length; digest = $digest; state = 'uploaded'
            })
            $state.contents | Add-Member -NotePropertyName ([string] $id) -NotePropertyValue (
                [Text.Encoding]::UTF8.GetString($bytes)) -Force
            & $save
        }
        if ($Arguments.Count -eq 2 -and $Arguments[0] -ceq 'api' `
                -and $Arguments[1] -ceq 'repos/sabbour/solstice/releases?per_page=100') {
            if ($null -eq $state.release) { Write-Output '[]' } else {
                Write-Output ("[$($state.release | ConvertTo-Json -Depth 12 -Compress)]")
            }
            return
        }
        if ($Arguments.Count -eq 2 -and $Arguments[0] -ceq 'api' `
                -and $Arguments[1] -match 'repos/sabbour/solstice/releases/\d+$') {
            $rule = & $transport 'get' 'release'
            if ($null -ne $rule) { & $transportError $rule; return }
            Write-Output ($state.release | ConvertTo-Json -Depth 12 -Compress)
            return
        }
        if ($Arguments.Count -ge 3 -and $Arguments[0] -ceq 'api' `
                -and $Arguments[1] -ceq '-H' -and $Arguments[2] -ceq 'Accept: application/octet-stream') {
            $id = ($Arguments[3] -split '/')[-1]
            Write-Output $state.contents.$id
            return
        }
        if ($Arguments.Count -ge 4 -and $Arguments[0] -ceq 'api' `
                -and $Arguments[1] -ceq '--method' -and $Arguments[3] -match 'releases/assets/\d+$') {
            $id = [int64] (($Arguments[3] -split '/')[-1])
            $item = @($state.release.assets | Where-Object { [int64] $_.id -eq $id }) |
                Select-Object -First 1
            if ($Arguments[2] -ceq 'DELETE') {
                $fail = & $failure 'delete' $item.name
                if ($fail -and $env:MOCK_GH_FAILURE_WHEN -ceq 'before') {
                    $global:LASTEXITCODE = 95
                    return
                }
                $state.release.assets = @($state.release.assets | Where-Object { [int64] $_.id -ne $id })
                & $save
                if ($fail) { $global:LASTEXITCODE = 95 }
                return
            }
            $name = ($Arguments | Where-Object { $_ -like 'name=*' }) -replace '^name=', ''
            $fail = & $failure 'rename' $name
            $rule = & $transport 'rename' $name
            if ($null -ne $rule -and $rule.when -ceq 'before') {
                & $transportError $rule
                return
            }
            if ($fail -and $env:MOCK_GH_FAILURE_WHEN -ceq 'before') {
                $global:LASTEXITCODE = 91
                return
            }
            if ($null -ne $rule -and $rule.PSObject.Properties.Name -contains 'resultName') {
                $name = $rule.resultName
            }
            if ($null -ne (& $asset $name)) { throw "Fake asset already exists: $name" }
            $item.name = $name
            & $save
            if ($null -ne $rule) { & $transportError $rule; return }
            if ($fail) { $global:LASTEXITCODE = 91; return }
            Write-Output ($item | ConvertTo-Json -Compress)
            return
        }
        if ($Arguments.Count -ge 3 -and $Arguments[0] -ceq 'release' `
                -and $Arguments[1] -ceq 'create') {
            $target = $Arguments[[Array]::IndexOf($Arguments, '--target') + 1]
            $notes = $Arguments[[Array]::IndexOf($Arguments, '--notes-file') + 1]
            $state.release = [pscustomobject] @{
                id = 1234; tag_name = 'dev'; target_commitish = $target; prerelease = $true
                draft = $true; name = 'Solstice dev'; body = [IO.File]::ReadAllText($notes); assets = @()
            }
            & $save
            return
        }
        if ($Arguments.Count -ge 3 -and $Arguments[0] -ceq 'release' `
                -and $Arguments[1] -ceq 'upload') {
            $path = $Arguments[3]
            $name = Split-Path -Leaf $path
            $fail = & $failure 'upload' $name
            $rule = & $transport 'upload' $name
            if ($null -ne $rule -and $rule.when -ceq 'before') { & $transportError $rule; return }
            if ($fail -and $env:MOCK_GH_FAILURE_WHEN -ceq 'before') {
                $global:LASTEXITCODE = 92
                return
            }
            & $addAsset $path
            if ($null -ne $rule) { & $transportError $rule; return }
            if ($fail) { $global:LASTEXITCODE = 92 }
            return
        }
        if ($Arguments.Count -ge 3 -and $Arguments[0] -ceq 'release' `
                -and $Arguments[1] -ceq 'edit') {
            $notes = $Arguments[[Array]::IndexOf($Arguments, '--notes-file') + 1]
            $key = if ($notes -match 'restore') { 'restore' } else { 'final' }
            $fail = & $failure 'edit' $key
            $rule = & $transport 'edit' $key
            if ($null -ne $rule -and $rule.when -ceq 'before') { & $transportError $rule; return }
            if ($fail -and $env:MOCK_GH_FAILURE_WHEN -ceq 'before') {
                $global:LASTEXITCODE = 93
                return
            }
            $state.release.body = [IO.File]::ReadAllText($notes)
            $state.release.target_commitish = $Arguments[[Array]::IndexOf($Arguments, '--target') + 1]
            $state.release.name = $Arguments[[Array]::IndexOf($Arguments, '--title') + 1]
            $draft = @($Arguments | Where-Object { $_ -like '--draft=*' }) |
                Select-Object -First 1
            $state.release.draft = $draft -ceq '--draft=true'
            $state.release.prerelease = $Arguments -notcontains '--prerelease=false'
            & $save
            if ($null -ne $rule) { & $transportError $rule; return }
            if ($fail) { $global:LASTEXITCODE = 93 }
            return
        }
        throw "Unexpected stateful gh fixture call: $($Arguments -join ' ')"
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
        if ($release.PSObject.Properties.Name -contains 'title') {
            $release.PSObject.Properties.Remove('title')
        }
        foreach ($field in @('body', 'name')) {
            if ($release.PSObject.Properties.Name -notcontains $field) {
                $value = if ($field -ceq 'name') { 'Solstice dev' } else { '' }
                $release | Add-Member -NotePropertyName $field -NotePropertyValue $value
            }
        }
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
            if (@($release.assets | Where-Object { $_.name -ceq $staged.name }).Count -eq 0) {
                $release.assets = @($release.assets) + @($staged)
            }
            if (@($release.assets | Where-Object { $_.name -ceq $stagedChecksum.name }).Count -eq 0) {
                $release.assets = @($release.assets) + @($stagedChecksum)
            }
        }
        if ($env:MOCK_GH_LOG -and (Test-Path -LiteralPath $env:MOCK_GH_LOG)) {
            $id = 906588180
            foreach ($line in Get-Content -LiteralPath $env:MOCK_GH_LOG) {
                if ($line -match '^release upload dev (.+?)(?: --clobber)?$') {
                    $path = $Matches[1]
                    if (-not (Test-Path -LiteralPath $path)) { continue }
                    $name = Split-Path -Leaf $path
                    if ($name -match 'Solstice-dev-windows-x64-setup-[0-9a-f]{40}\.exe(?:\.sha256)?$' `
                            -and ($env:MOCK_GH_INSTALLER_UPLOAD_FAIL -ceq '1' `
                                -or ($env:MOCK_GH_STAGED_STATE_FILE `
                                    -and (Test-Path -LiteralPath $env:MOCK_GH_STAGED_STATE_FILE)))) {
                        continue
                    }
                    if (@($release.assets | Where-Object { $_.name -ceq $name }).Count) { continue }
                    $hash = [Security.Cryptography.SHA256]::Create()
                    try {
                        $bytes = [IO.File]::ReadAllBytes($path)
                        $digest = 'sha256:' + [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant()
                    } finally { $hash.Dispose() }
                    $release.assets = @($release.assets) + @([pscustomobject] @{
                        id = $id; name = $name; size = $bytes.Length; digest = $digest; state = 'uploaded'
                    })
                    ++$id
                } elseif ($line -match '^api --method PATCH repos/sabbour/solstice/releases/assets/(\d+) -f name=(.+)$') {
                    $assetId = [int64] $Matches[1]
                    $name = $Matches[2]
                    $item = @($release.assets | Where-Object { [int64] $_.id -eq $assetId }) |
                        Select-Object -First 1
                    if ($null -ne $item) { $item.name = $name }
                } elseif ($line -match '^api --method DELETE repos/sabbour/solstice/releases/assets/(\d+)$') {
                    $assetId = [int64] $Matches[1]
                    $release.assets = @($release.assets | Where-Object { [int64] $_.id -ne $assetId })
                } elseif ($line -match '^release edit dev .*--notes-file (\S+) .*--draft=(true|false)') {
                    $notes = $Matches[1]
                    $draft = $Matches[2]
                    if ($line -match '--title (.+?) --notes-file ') {
                        $release.name = $Matches[1]
                    }
                    $release.body = [IO.File]::ReadAllText($notes)
                    $release.draft = $draft -ceq 'true'
                    $release.target_commitish = $env:MOCK_GIT_COMMIT
                }
            }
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
            -and $Arguments[1] -ceq '-H' -and $Arguments[2] -ceq 'Accept: application/octet-stream') {
        $id = ($Arguments[3] -split '/')[-1]
        $lines = @(Get-Content -LiteralPath $env:MOCK_GH_LOG)
        $upload = @($lines | Where-Object { $_ -match 'release upload dev .*Solstice-dev-transaction-.*\.json$' }) |
            Select-Object -Last 1
        if ($upload) {
            $path = ($upload -split 'release upload dev ', 2)[1]
            Write-Output ([IO.File]::ReadAllText($path))
            return
        }
        throw "Missing static fake journal $id."
    }

    if ($Arguments.Count -ge 4 -and $Arguments[0] -ceq 'api' `
            -and $Arguments[1] -ceq '--method' -and $Arguments[2] -ceq 'DELETE') {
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
