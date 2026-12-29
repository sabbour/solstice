function Invoke-MockGit {
    param([object[]] $Arguments)

    $ErrorActionPreference = 'Stop'

    if ($env:MOCK_GIT_LOG) {
        Add-Content -LiteralPath $env:MOCK_GIT_LOG -Value ($Arguments -join ' ')
    }
    if ($env:MOCK_GIT_STATE_FILE) {
        $path = $env:MOCK_GIT_STATE_FILE
        $state = Get-Content -Raw -LiteralPath $path | ConvertFrom-Json
        if ($Arguments -contains 'ls-remote') {
            Write-Output "$($state.main)`trefs/heads/main"
            if ($state.tag) { Write-Output "$($state.tag)`trefs/tags/dev" }
            return
        }
        if ($Arguments -contains 'push') {
            $ref = $Arguments[-1]
            $fail = $env:MOCK_GIT_FAILURE -ceq 'push'
            $marker = "$path.failure"
            if (Test-Path -LiteralPath $marker) { $fail = $false }
            if ($fail) { Set-Content -LiteralPath $marker -Value 'failed' }
            if ($fail -and $env:MOCK_GIT_FAILURE_WHEN -ceq 'before') {
                $global:LASTEXITCODE = 94
                return
            }
            $state.tag = if ($ref -ceq ':refs/tags/dev') { '' } else { ($ref -split ':')[0] }
            [IO.File]::WriteAllText($path, ($state | ConvertTo-Json -Compress))
            if ($fail) { $global:LASTEXITCODE = 94 }
            return
        }
        throw "Unexpected stateful git fixture call: $($Arguments -join ' ')"
    }
    if ($Arguments -contains 'ls-remote') {
        if ($env:MOCK_GIT_STABLE_TAG `
                -and ($Arguments -contains "refs/tags/$env:MOCK_GIT_STABLE_TAG")) {
            Write-Output "$env:MOCK_GIT_STABLE_TAG_COMMIT`trefs/tags/$env:MOCK_GIT_STABLE_TAG"
            if ($env:MOCK_GIT_STABLE_TAG_ANNOTATED -ceq '1') {
                Write-Output "$env:MOCK_GIT_STABLE_TAG_PEELED`trefs/tags/$env:MOCK_GIT_STABLE_TAG^{}"
            }
            return
        }
        Write-Output "$env:MOCK_GIT_COMMIT`trefs/heads/main"
        $devCommit = if ($env:MOCK_GIT_DEV_COMMIT) {
            $env:MOCK_GIT_DEV_COMMIT
        } else {
            $env:MOCK_GIT_COMMIT
        }
        Write-Output "$devCommit`trefs/tags/dev"
        return
    }
    if ($Arguments -contains 'push') {
        $ref = $Arguments[-1]
        $env:MOCK_GIT_DEV_COMMIT = if ($ref -ceq ':refs/tags/dev') { '' } else { ($ref -split ':')[0] }
        return
    }
    throw "Unexpected git fixture call: $($Arguments -join ' ')"
}

$global:LASTEXITCODE = 0
if ($env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY -ne '1') {
    Invoke-MockGit -Arguments @($args)
    exit $global:LASTEXITCODE
}
