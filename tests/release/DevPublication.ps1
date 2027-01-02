param(
    [string] $SourceDirectory = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,
    [string] $OutputDirectory = (Join-Path $PSScriptRoot '..\..\build\dev-publication-test')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $SourceDirectory 'tools\release\dev-release.ps1')
$env:SOLSTICE_TEST_FIXTURE_LOAD_ONLY = '1'
. (Join-Path $SourceDirectory 'tests\release\fixtures\gh-fixture.ps1')
. (Join-Path $SourceDirectory 'tests\release\fixtures\git-fixture.ps1')
function gh { $global:LASTEXITCODE = 0; Invoke-MockGh -Arguments @($args) }
function git {
    $global:LASTEXITCODE = 0
    if ($script:advanceMainAfterPending -and $args -contains 'ls-remote' `
            -and (Test-Path -LiteralPath $env:MOCK_GH_LOG) `
            -and (Get-Content -LiteralPath $env:MOCK_GH_LOG | Where-Object {
                $_ -match '^release edit dev .*--notes-file .*pending\.md'
            })) {
        $state = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
        $state.main = $script:advanceMainAfterPending
        [IO.File]::WriteAllText($env:MOCK_GIT_STATE_FILE, ($state | ConvertTo-Json -Compress))
        $script:advanceMainAfterPending = ''
    }
    Invoke-MockGit -Arguments @($args)
}

$names = @('Solstice-dev-windows-x64-setup.exe')
$legacySource = 'Solstice-dev-source.zip'
$oldNames = $names + $legacySource
$oldCommit = 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'
$commit = 'bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb'
$priorCommit = 'cccccccccccccccccccccccccccccccccccccccc'
$oldName = 'Previous Dev release name'
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
New-Item -ItemType Directory -Path $output -Force | Out-Null
$script:caseCount = 0
$script:advanceMainAfterPending = ''

function New-Fixture([string] $Case, [switch] $First) {
    ++$script:caseCount
    $script:casePath = Join-Path $output $Case
    New-Item -ItemType Directory -Path $script:casePath -Force | Out-Null
    $env:MOCK_GH_STATE_FILE = Join-Path $script:casePath 'gh.json'
    $env:MOCK_GIT_STATE_FILE = Join-Path $script:casePath 'git.json'
    $env:MOCK_GH_LOG = Join-Path $script:casePath 'gh.log'
    $env:MOCK_GIT_LOG = Join-Path $script:casePath 'git.log'
    Remove-Item -LiteralPath "$env:MOCK_GH_STATE_FILE.failure", "$env:MOCK_GIT_STATE_FILE.failure",
        $env:MOCK_GH_LOG, $env:MOCK_GIT_LOG -Force -ErrorAction SilentlyContinue
    Get-ChildItem -LiteralPath $script:casePath -Filter 'gh.json.transport-*' |
        Remove-Item -Force
    $env:MOCK_GH_FAILURE = ''
    $env:MOCK_GH_TRANSPORT = ''
    $env:MOCK_GH_BAD_DIGEST = ''
    $env:MOCK_GIT_FAILURE = ''
    $env:MOCK_GH_FAILURE_WHEN = 'before'
    $env:MOCK_GIT_FAILURE_WHEN = 'before'
    $release = $null
    if (-not $First) {
        $release = [pscustomobject] @{
            id = 1234; tag_name = 'dev'; target_commitish = $oldCommit; prerelease = $true
            draft = $false; name = $oldName; body = ''; assets = @()
        }
        $id = 100
        foreach ($name in $oldNames) {
            $text = "old $name"
            $hash = [Security.Cryptography.SHA256]::Create()
            try {
                $bytes = [Text.Encoding]::UTF8.GetBytes($text)
                $digest = 'sha256:' + [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant()
            } finally { $hash.Dispose() }
            ++$id
            $release.assets += [pscustomobject] @{
                id = $id; name = $name; size = $bytes.Length; digest = $digest; state = 'uploaded'
            }
        }
        $record = [ordered] @{ schema = 1; version = '0.1.0'; commit = $oldCommit }
        foreach ($index in 0..1) {
            $asset = $release.assets[$index]
            $key = @('installer', 'source')[$index]
            $record[$key] = @{ name = $asset.name; assetId = $asset.id; size = $asset.size; digest = $asset.digest }
        }
        $script:oldRecord = "<!-- solstice-dev-record`n$($record | ConvertTo-Json -Depth 4 -Compress)`n-->"
        $release.body = $script:oldRecord
        $release.assets += [pscustomobject] @{
            id = 200; name = 'unrelated.txt'; size = 8; digest = 'sha256:unrelated'; state = 'uploaded'
        }
    }
    $state = [pscustomobject] @{ release = $release; nextId = 200; contents = [pscustomobject] @{} }
    [IO.File]::WriteAllText($env:MOCK_GH_STATE_FILE, ($state | ConvertTo-Json -Depth 12 -Compress))
    [IO.File]::WriteAllText($env:MOCK_GIT_STATE_FILE, (@{
        main = $commit; tag = if ($First) { '' } else { $oldCommit }
    } | ConvertTo-Json -Compress))
    foreach ($name in $names) {
        $text = "new $name"
        Write-DevText -Path (Join-Path $script:casePath $name) -Text $text
    }
    Write-DevText -Path (Join-Path $script:casePath 'Solstice-dev-release-notes.md') -Text 'New dev notes'
}

function Read-Fixture {
    return Get-Content -Raw -LiteralPath $env:MOCK_GH_STATE_FILE | ConvertFrom-Json
}

function Add-Sentinels {
    $paths = @(
        'Solstice-dev-release-notes-final.md'
        'Solstice-dev-release-notes-restore.md'
        "Solstice-dev-transaction-$commit.json"
        "Solstice-dev-transaction-$priorCommit.json"
        'unrelated.txt'
    )
    foreach ($name in $names) {
        $paths += $name -replace '(\.exe|\.zip)(\.sha256)?$', "-$commit`$1`$2"
        $paths += $name -replace '(\.exe|\.zip)(\.sha256)?$', "-$priorCommit`$1`$2"
    }
    $script:sentinels = @{}
    foreach ($path in $paths) {
        $full = Join-Path $script:casePath $path
        $text = "sentinel $path"
        Write-DevText -Path $full -Text $text
        $script:sentinels[$full] = $text
    }
    $directory = Join-Path $script:casePath '.dev-publication-sentinel'
    New-Item -ItemType Directory -Path $directory -Force | Out-Null
    $full = Join-Path $directory 'keep.txt'
    Write-DevText -Path $full -Text 'keep'
    $script:sentinels[$full] = 'keep'
}

function Assert-Sentinels {
    foreach ($path in $script:sentinels.Keys) {
        if (-not (Test-Path -LiteralPath $path) `
                -or [IO.File]::ReadAllText($path) -cne $script:sentinels[$path]) {
            throw "Publication overwrote an unrelated path: $path"
        }
    }
    $leftovers = @(Get-ChildItem -LiteralPath $script:casePath -Directory -Filter '.dev-publication-*' |
        Where-Object { $_.Name -cne '.dev-publication-sentinel' })
    if ($leftovers.Count) { throw 'Publication left its temporary directory behind.' }
}

function Assert-Previous {
    $state = Read-Fixture
    if ($state.release.body -cne $oldRecord -or $state.release.target_commitish -cne $oldCommit `
            -or $state.release.name -cne $oldName -or $state.release.draft `
            -or -not $state.release.prerelease) { throw 'Previous record changed.' }
    $tag = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
    if ($tag.tag -cne $oldCommit) { throw 'Previous tag changed.' }
    $id = 100
    foreach ($name in $oldNames) {
        ++$id
        $item = @($state.release.assets | Where-Object { $_.name -ceq $name }) | Select-Object -First 1
        $hash = [Security.Cryptography.SHA256]::Create()
        try {
            $bytes = [Text.Encoding]::UTF8.GetBytes("old $name")
            $digest = 'sha256:' + [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant()
        } finally { $hash.Dispose() }
        if ($null -eq $item -or $item.id -ne $id -or $item.digest -cne $digest `
                -or $item.size -ne $bytes.Length) { throw "Previous asset changed: $name" }
    }
    if (@($state.release.assets | Where-Object { $_.id -eq 200 -and $_.name -ceq 'unrelated.txt' }).Count -ne 1) {
        throw 'Unrelated asset changed.'
    }
}

function Assert-New([string] $Target = $commit) {
    $state = Read-Fixture
    $record = if ($state.release.body -match '(?s)<!-- solstice-dev-record\s*(\{[^\r\n]+\})') { $Matches[1] | ConvertFrom-Json } else { $null }
    if ($null -eq $record -or $record.commit -cne $Target -or $state.release.target_commitish -cne $Target `
            -or $state.release.name -cne 'Solstice dev' -or $state.release.draft `
            -or -not $state.release.prerelease) { throw 'New record is inconsistent.' }
    $tag = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
    if ($tag.tag -cne $Target) { throw 'New tag is inconsistent.' }
    foreach ($name in $names) {
        $item = @($state.release.assets | Where-Object { $_.name -ceq $name }) | Select-Object -First 1
        if ($null -eq $item -or -not (Test-ReleaseAssetMatchesFile -Asset $item -Path (Join-Path $script:casePath $name))) {
            throw "New asset is inconsistent: $name"
        }
        if ($name -ceq $names[0] -and ($record.installer.assetId -ne $item.id `
                -or $record.installer.digest -cne $item.digest -or $record.installer.size -ne $item.size)) {
            throw 'Installer record does not identify the canonical asset.'
        }
    }
    if ($record.PSObject.Properties['source'] -or
            ($state.release.assets | Where-Object name -CEQ $legacySource)) {
        throw 'Publication left the old source asset or metadata.'
    }
    if (@($state.release.assets | Where-Object { $_.name -like 'Solstice-dev-transaction-*' }).Count -ne 0) {
        throw 'Publication journal was not removed.'
    }
    if (Get-LogCount 'previous-|transaction-|--clobber|\.sha256|windows-x64[^\\/]*\.zip') {
        throw 'Dev published an obsolete asset or overwrote one.'
    }
}

function Invoke-Publish([string] $Target = $commit) {
    Publish-DevRelease -RepositoryRoot $SourceDirectory -OutputDirectory $script:casePath -Commit $Target
}

function Set-LocalArtifacts([string] $Target) {
    foreach ($name in $names) {
        $text = "new $Target $name"
        Write-DevText -Path (Join-Path $script:casePath $name) -Text $text
    }
}

function Set-TransportFailures {
    param([object[]] $Rules)
    $env:MOCK_GH_TRANSPORT = ConvertTo-Json -InputObject @($Rules) -Depth 5 -Compress
}

function Get-LogCount {
    param([string] $Pattern)
    return @((Get-Content -LiteralPath $env:MOCK_GH_LOG) |
        Where-Object { $_ -match $Pattern }).Count
}

function Assert-Interrupted {
    $release = (Read-Fixture).release
    if ($release.body -notmatch 'publication is incomplete' -or $release.body -match 'solstice-dev-record') {
        throw 'An interrupted update still offers an installer.'
    }
}

function Get-ReadsAfterRename {
    $log = @(Get-Content -LiteralPath $env:MOCK_GH_LOG)
    $index = [Array]::FindIndex($log, [Predicate[string]] {
        param($Line)
        $Line -match 'api --method PATCH .* -f name=Solstice-dev-windows-x64-setup\.exe$'
    })
    if ($index -lt 0) { return 0 }
    if ($index -ge $log.Count - 1) { return 0 }
    return @($log[($index + 1)..($log.Count - 1)] |
        Where-Object { $_ -ceq 'api repos/sabbour/solstice/releases/1234' }).Count
}

try {
    $sourceNotes = Get-DevSourceNotes $commit $oldCommit $priorCommit
    if (-not $sourceNotes.Contains("https://github.com/sabbour/solstice/archive/$commit.zip") `
            -or -not $sourceNotes.Contains("https://github.com/juce-framework/JUCE/archive/$oldCommit.zip") `
            -or -not $sourceNotes.Contains("https://github.com/doctest/doctest/archive/$priorCommit.zip") `
            -or -not $sourceNotes.Contains("https://github.com/sabbour/solstice/blob/$commit/docs/VERSIONING.md#build-from-dev-source")) {
        throw 'Dev source links do not identify the exact build inputs.'
    }
    $workflow = Get-Content -Raw -LiteralPath (Join-Path $SourceDirectory '.github\workflows\dev-release.yml')
    if ($workflow -notmatch '(?ms)^on:\s*\r?\n  push:\s*\r?\n    branches:\s*\r?\n      - main\s*\r?\n  workflow_dispatch:' `
            -or $workflow -notmatch '(?ms)^concurrency:\s*\r?\n  group: dev-release\s*\r?\n  cancel-in-progress: false') {
        throw 'Every main push must queue a non-cancelling Dev workflow.'
    }
    New-Fixture 'docs-push-during-publication'
    $script:advanceMainAfterPending = $priorCommit
    $failed = $false
    try { Invoke-Publish } catch { $failed = $_.Exception.Message -match 'latest commit on origin/main' }
    if (-not $failed) { throw 'A Dev publication did not stop when main advanced.' }
    Assert-Interrupted
    Set-LocalArtifacts $priorCommit
    Invoke-Publish $priorCommit
    Assert-New $priorCommit

    $installerPatch = 'api --method PATCH .* -f name=Solstice-dev-windows-x64-setup\.exe$'
    $installerIdPatch = 'api --method PATCH repos/sabbour/solstice/releases/assets/201 -f name=Solstice-dev-windows-x64-setup\.exe$'
    foreach ($when in @('before', 'after')) {
        foreach ($getFailure in @($false, $true)) {
            New-Fixture "transport-$when-get-$getFailure"
            Add-Sentinels
            $rules = @(@{ operation = 'rename'; key = $names[0]; when = $when; count = 1
                message = 'gh: error connecting to api.github.com: unexpected EOF' })
            if ($getFailure) {
                $rules += @{ operation = 'get'; key = 'release'; when = 'before'; count = 1
                    after = $installerPatch; message = 'gh: error connecting to api.github.com: EOF' }
            }
            Set-TransportFailures -Rules $rules
            Invoke-Publish
            Assert-New
            Assert-Sentinels
            $patches = Get-LogCount -Pattern $installerIdPatch
            $expected = if ($when -ceq 'before') { 2 } else { 1 }
            if ($patches -ne $expected) { throw "Transport $when retried $patches installer renames; expected $expected." }
            if ($getFailure -and (Get-ReadsAfterRename) -lt 2) { throw 'Transient state read was not retried.' }
        }
    }

    New-Fixture 'transport-reread-failed'
    Add-Sentinels
    Set-TransportFailures -Rules @(
        @{ operation = 'rename'; key = $names[0]; when = 'before'; count = 1; message = 'original installer PATCH: EOF' },
        @{ operation = 'get'; key = 'release'; when = 'before'; count = 1; after = $installerPatch
            message = 'HTTP 403: denied recovery read' }
    )
    $failureMessage = ''
    try { Invoke-Publish } catch { $failureMessage = $_.Exception.Message }
    if ($failureMessage -notmatch 'original installer PATCH: EOF' -or $failureMessage -match 'denied recovery read') {
        throw "A failed reread replaced the original rename error: $failureMessage"
    }
    Assert-Interrupted
    Assert-Sentinels

    New-Fixture 'transport-exhausted-rename'
    Add-Sentinels
    Set-TransportFailures -Rules @(
        @{ operation = 'rename'; key = $names[0]; when = 'before'; count = 3; message = 'installer PATCH: EOF' }
    )
    $failed = $false
    try { Invoke-Publish } catch { $failed = $true }
    if (-not $failed -or (Get-LogCount -Pattern $installerIdPatch) -ne 3) {
        throw 'A permanently interrupted rename did not stop after three attempts.'
    }
    Assert-Interrupted
    Assert-Sentinels

    foreach ($message in @('HTTP 401: authentication denied', 'HTTP 403: denied', 'HTTP 409: conflict',
            'HTTP 422: validation failed', 'HTTP 429: rate limit')) {
        New-Fixture "transport-no-retry-$($message.Substring(5, 3))"
        $asset = Get-DevAsset -Release (Read-Fixture).release -Id 101
        Set-TransportFailures -Rules @(
            @{ operation = 'rename'; key = 'rename-target'; when = 'before'; count = 3; message = $message }
        )
        $failureMessage = ''
        try { Set-DevAssetName -ReleaseId 1234 -Asset $asset -Name 'rename-target' } catch { $failureMessage = $_.Exception.Message }
        if ($failureMessage -notmatch [regex]::Escape($message) `
                -or (Get-LogCount -Pattern 'api --method PATCH .* -f name=rename-target$') -ne 1) {
            throw "A nontransport rename failure retried: $failureMessage"
        }
    }

    New-Fixture 'transport-unknown-name'
    $asset = Get-DevAsset -Release (Read-Fixture).release -Id 101
    Set-TransportFailures -Rules @(
        @{ operation = 'rename'; key = 'rename-target'; when = 'after'; count = 3
            message = 'rename response: EOF'; resultName = 'unexpected-name' }
    )
    $failureMessage = ''
    try { Set-DevAssetName -ReleaseId 1234 -Asset $asset -Name 'rename-target' } catch { $failureMessage = $_.Exception.Message }
    if ($failureMessage -notmatch 'unexpected name' `
            -or (Get-LogCount -Pattern 'api --method PATCH .* -f name=rename-target$') -ne 1) {
        throw "An unknown rename state retried: $failureMessage"
    }

    foreach ($operation in @('upload', 'edit')) {
        New-Fixture "transport-no-retry-$operation"
        Add-Sentinels
        $key = if ($operation -ceq 'upload') { $names[0] -replace '(\.exe)$', "-$commit`$1" } else { 'final' }
        Set-TransportFailures -Rules @(
            @{ operation = $operation; key = $key; when = 'before'; count = 3; message = 'unrelated write: EOF' }
        )
        $failed = $false
        try { Invoke-Publish } catch { $failed = $true }
        $pattern = if ($operation -ceq 'upload') { 'release upload dev .*' + [regex]::Escape($key) + '$' } else {
            'release edit dev .*--notes-file .*Solstice-dev-release-notes-final\.md '
        }
        if (-not $failed -or (Get-LogCount -Pattern $pattern) -ne 1) { throw "Unrelated $operation retried." }
        if ($operation -eq 'upload') { Assert-Previous } else { Assert-Interrupted }
        Assert-Sentinels
    }
    foreach ($operation in @("delete:$($names[0])", "delete:$legacySource", "rename:$($names[0])", 'edit:final', 'push')) {
        New-Fixture ($operation.Replace(':','-'))
        if ($operation -ceq 'push') { $env:MOCK_GIT_FAILURE = $operation } else { $env:MOCK_GH_FAILURE = $operation }
        $failed = $false
        try { Invoke-Publish } catch { $failed = $_.Exception.Message -match 'No rollback' }
        if (-not $failed) { throw "Interruption not reported for $operation." }
        Assert-Interrupted
        Invoke-Publish
        Assert-New
        if ((Get-LogCount '^release upload dev ') -ne 1) { throw 'Retry did not reuse the staged installer.' }
    }
    New-Fixture 'first' -First
    $env:MOCK_GH_FAILURE = "rename:$($names[0])"
    try { Invoke-Publish } catch { if ($_.Exception.Message -notmatch 'No rollback') { throw } }
    if (-not (Read-Fixture).release.draft) { throw 'An incomplete first release was public.' }
    Invoke-Publish
    Assert-New
    if (@((Read-Fixture).release.assets).Count -ne 1) { throw 'First Dev release has unexpected files.' }
    New-Fixture 'bad-digest'
    $env:MOCK_GH_BAD_DIGEST = "Solstice-dev-windows-x64-setup-$commit.exe"
    $failed = $false
    try { Invoke-Publish } catch { $failed = $_.Exception.Message -match 'does not match' }
    if (-not $failed) { throw 'Incorrect GitHub digest was accepted.' }
    Assert-Previous
    New-Fixture 'retention'
    $state = Read-Fixture
    $backlog = @(301..401 | ForEach-Object {
        [pscustomobject] @{ id = $_; name = "$($names[0]).previous-$_"; state = 'uploaded' }
    })
    $state.release.assets = $backlog + $state.release.assets
    [IO.File]::WriteAllText($env:MOCK_GH_STATE_FILE, ($state | ConvertTo-Json -Depth 12 -Compress))
    $failed = $false
    try { Invoke-Publish $oldCommit } catch { $failed = $_.Exception.Message -match 'latest commit' }
    if (-not $failed -or (Test-Path $env:MOCK_GH_LOG)) { throw 'Stale Dev run accessed the release.' }
    Invoke-Publish
    Assert-New
    Invoke-Publish
    if ((Get-LogCount '^release upload dev ') -ne 1) { throw 'Unchanged run uploaded another installer.' }
    Set-LocalArtifacts $priorCommit
    [IO.File]::WriteAllText($env:MOCK_GIT_STATE_FILE, (@{ main = $priorCommit; tag = $commit } | ConvertTo-Json))
    Invoke-Publish $priorCommit
    Assert-New $priorCommit
    $remaining = (Read-Fixture).release.assets
    if ($remaining.Count -ne 103 -or (Compare-Object @($backlog.name + $names + 'unrelated.txt') $remaining.name)) {
        throw 'Successive releases changed the backlog or left new backups.'
    }
    Write-Host "Passed $script:caseCount Dev publication fixture cases."
} finally {
    foreach ($key in @('MOCK_GH_STATE_FILE', 'MOCK_GIT_STATE_FILE', 'MOCK_GH_LOG', 'MOCK_GIT_LOG',
            'MOCK_GH_FAILURE', 'MOCK_GIT_FAILURE', 'MOCK_GH_FAILURE_WHEN', 'MOCK_GIT_FAILURE_WHEN',
            'MOCK_GH_BAD_DIGEST', 'MOCK_GH_TRANSPORT', 'SOLSTICE_TEST_FIXTURE_LOAD_ONLY')) {
        Remove-Item "Env:$key" -ErrorAction SilentlyContinue
    }
}
