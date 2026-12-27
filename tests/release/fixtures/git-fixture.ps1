function Invoke-MockGit {
    param([object[]] $Arguments)

    $ErrorActionPreference = 'Stop'

    if ($env:MOCK_GIT_LOG) {
        Add-Content -LiteralPath $env:MOCK_GIT_LOG -Value ($Arguments -join ' ')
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
        return
    }
    throw "Unexpected git fixture call: $($Arguments -join ' ')"
}

$global:LASTEXITCODE = 0
if ($env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY -ne '1') {
    Invoke-MockGit -Arguments @($args)
    exit $global:LASTEXITCODE
}
