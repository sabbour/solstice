$ErrorActionPreference = 'Stop'

if ($env:MOCK_GIT_LOG) {
    Add-Content -LiteralPath $env:MOCK_GIT_LOG -Value ($args -join ' ')
}
if ($args -contains 'ls-remote') {
    if ($env:MOCK_GIT_STABLE_TAG -and ($args -contains "refs/tags/$env:MOCK_GIT_STABLE_TAG")) {
        Write-Output "$env:MOCK_GIT_STABLE_TAG_COMMIT`trefs/tags/$env:MOCK_GIT_STABLE_TAG"
        if ($env:MOCK_GIT_STABLE_TAG_ANNOTATED -ceq '1') {
            Write-Output "$env:MOCK_GIT_STABLE_TAG_PEELED`trefs/tags/$env:MOCK_GIT_STABLE_TAG^{}"
        }
        exit 0
    }
    Write-Output "$env:MOCK_GIT_COMMIT`trefs/heads/main"
    $devCommit = if ($env:MOCK_GIT_DEV_COMMIT) {
        $env:MOCK_GIT_DEV_COMMIT
    } else {
        $env:MOCK_GIT_COMMIT
    }
    Write-Output "$devCommit`trefs/tags/dev"
    exit 0
}
if ($args -contains 'push') {
    exit 0
}
throw "Unexpected git fixture call: $($args -join ' ')"
