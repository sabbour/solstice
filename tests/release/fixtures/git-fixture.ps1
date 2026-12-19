$ErrorActionPreference = 'Stop'

if ($env:MOCK_GIT_LOG) {
    Add-Content -LiteralPath $env:MOCK_GIT_LOG -Value ($args -join ' ')
}
if ($args -contains 'ls-remote') {
    Write-Output "$env:MOCK_GIT_COMMIT`trefs/heads/main"
    Write-Output "$env:MOCK_GIT_COMMIT`trefs/tags/dev"
    exit 0
}
if ($args -contains 'push') {
    exit 0
}
throw "Unexpected git fixture call: $($args -join ' ')"
