function Invoke-MockGh {
    param([object[]] $Arguments)

    $ErrorActionPreference = 'Stop'
    Set-StrictMode -Version Latest

    if ($env:MOCK_GH_LOG) {
        Add-Content -LiteralPath $env:MOCK_GH_LOG -Value ($Arguments -join ' ')
    }
    if ($Arguments[0] -ceq 'api' -and $Arguments[1] -match 'releases/(\d+)/assets\?per_page=100(?:&page=(\d+))?$') {
        $page = if ($Matches[2]) { [int] $Matches[2] } else { 1 }
        $id = $Matches[1]
        if ($env:MOCK_GH_STATE_FILE) {
            $release = (Get-Content -Raw -LiteralPath $env:MOCK_GH_STATE_FILE | ConvertFrom-Json).release
        } else {
            $release = Invoke-MockGh -Arguments @('api', "repos/sabbour/solstice/releases/$id") | ConvertFrom-Json
        }
        ConvertTo-Json -InputObject @($release.assets | Select-Object -Skip (($page - 1) * 100) -First 100) -Compress -Depth 7
        return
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
            $key = if ((Split-Path -Leaf $notes) -ceq 'pending.md') { 'pending' } else { 'final' }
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
        Write-Output ($release | ConvertTo-Json -Compress -Depth 7)
    }

    if ($Arguments.Count -eq 2 -and $Arguments[0] -ceq 'api' `
            -and $Arguments[1] -match 'repos/sabbour/solstice/releases/\d+$') {
        Write-MockRelease
        return
    }

    throw "Unexpected gh fixture call: $($Arguments -join ' ')"
}

$global:LASTEXITCODE = 0
if ($env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY -ne '1') {
    Invoke-MockGh -Arguments @($args)
    exit $global:LASTEXITCODE
}
