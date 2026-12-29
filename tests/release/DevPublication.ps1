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
function git { $global:LASTEXITCODE = 0; Invoke-MockGit -Arguments @($args) }

$names = @(
    'Solstice-dev-windows-x64-setup.exe',
    'Solstice-dev-windows-x64-setup.exe.sha256',
    'Solstice-dev-windows-x64.zip',
    'Solstice-dev-windows-x64.zip.sha256',
    'Solstice-dev-source.zip'
)
$oldCommit = 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'
$commit = 'bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb'
$priorCommit = 'cccccccccccccccccccccccccccccccccccccccc'
$oldRecord = 'Previous dev record'
$oldName = 'Previous Dev release name'
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
New-Item -ItemType Directory -Path $output -Force | Out-Null
$script:caseCount = 0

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
            draft = $false; name = $oldName; body = $oldRecord; assets = @()
        }
        $id = 100
        foreach ($name in $names) {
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
        if ($name -ceq $names[1]) {
            $text = "$(Get-Sha256File -Path (Join-Path $script:casePath $names[0]))  $($names[0])"
        }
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
    foreach ($name in $names) {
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

function Assert-New {
    $state = Read-Fixture
    $record = if ($state.release.body -match '(?s)<!-- solstice-dev-record\s*(\{[^\r\n]+\})') { $Matches[1] | ConvertFrom-Json } else { $null }
    if ($null -eq $record -or $record.commit -cne $commit -or $state.release.target_commitish -cne $commit `
            -or $state.release.name -cne 'Solstice dev' -or $state.release.draft `
            -or -not $state.release.prerelease) { throw 'New record is inconsistent.' }
    $tag = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
    if ($tag.tag -cne $commit) { throw 'New tag is inconsistent.' }
    foreach ($name in $names) {
        $item = @($state.release.assets | Where-Object { $_.name -ceq $name }) | Select-Object -First 1
        if ($null -eq $item -or -not (Test-ReleaseAssetMatchesFile -Asset $item -Path (Join-Path $script:casePath $name))) {
            throw "New asset is inconsistent: $name"
        }
        if ($name -ceq $names[0] -and ($record.installer.assetId -ne $item.id `
                -or $record.installer.digest -cne $item.digest -or $record.installer.size -ne $item.size)) {
            throw 'Installer record does not identify the canonical asset.'
        }
        $old = @($state.release.assets | Where-Object { $_.name -ceq "$name.previous-$(100 + [Array]::IndexOf($names, $name) + 1)" })
        if ($script:expectPrevious -and $old.Count -ne 1) { throw "Previous asset backup missing: $name" }
    }
    if (@($state.release.assets | Where-Object { $_.name -like 'Solstice-dev-transaction-*' }).Count -ne 0) {
        throw 'Publication journal was not removed.'
    }
    if ($script:expectPrevious -and @($state.release.assets | Where-Object { $_.id -eq 200 }).Count -ne 1) {
        throw 'Unrelated asset changed.'
    }
}

function Invoke-Publish([string] $Target = $commit) {
    Publish-DevRelease -RepositoryRoot $SourceDirectory -OutputDirectory $script:casePath -Commit $Target
}

function Set-LocalArtifacts([string] $Target) {
    foreach ($name in $names) {
        $text = "new $Target $name"
        if ($name -ceq $names[1]) {
            $text = "$(Get-Sha256File -Path (Join-Path $script:casePath $names[0]))  $($names[0])"
        }
        Write-DevText -Path (Join-Path $script:casePath $name) -Text $text
    }
}

function Add-PriorJournal {
    $state = Read-Fixture
    $journal = [pscustomobject] @{
        schema = 1; release = 1234; commit = $priorCommit
        tag = [pscustomobject] @{ ref = $oldCommit; commit = $oldCommit }
        record = [pscustomobject] @{ body = $oldRecord; target = $oldCommit; title = $oldName; prerelease = $true; draft = $false }
        artifacts = @()
    }
    foreach ($name in $names) {
        $id = 101 + [Array]::IndexOf($names, $name)
        $old = @($state.release.assets | Where-Object { $_.id -eq $id }) | Select-Object -First 1
        $previous = Get-DevAssetIdentity -Asset $old
        $old.name = "$name.previous-$id"
        $staged = $name -replace '(\.exe|\.zip)(\.sha256)?$', "-$priorCommit`$1`$2"
        $text = "prior $name"
        $bytes = [Text.Encoding]::UTF8.GetBytes($text)
        $hash = [Security.Cryptography.SHA256]::Create()
        try { $digest = 'sha256:' + [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant() } finally { $hash.Dispose() }
        $state.nextId = [int64] $state.nextId + 1
        $new = [pscustomobject] @{ id = $state.nextId; name = $name; size = $bytes.Length; digest = $digest; state = 'uploaded' }
        $state.release.assets += $new
        $journal.artifacts += [pscustomobject] @{ canonical = $name; staged = $staged; previous = $previous; new = $new }
    }
    $state.release.body = 'Interrupted prior record'
    $state.release.target_commitish = $priorCommit
    $journalName = "Solstice-dev-transaction-$priorCommit.json"
    $state.nextId = [int64] $state.nextId + 1
    $journalId = $state.nextId
    $journalAsset = [pscustomobject] @{ id = $journalId; name = $journalName; size = 0; digest = ''; state = 'uploaded' }
    $state.release.assets += $journalAsset
    $journalText = $journal | ConvertTo-Json -Depth 8 -Compress
    $bytes = [Text.Encoding]::UTF8.GetBytes($journalText)
    $hash = [Security.Cryptography.SHA256]::Create()
    try { $digest = 'sha256:' + [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant() } finally { $hash.Dispose() }
    $journalAsset.size = $bytes.Length
    $journalAsset.digest = $digest
    $state.contents | Add-Member -NotePropertyName ([string] $journalId) -NotePropertyValue $journalText -Force
    [IO.File]::WriteAllText($env:MOCK_GH_STATE_FILE, ($state | ConvertTo-Json -Depth 15 -Compress))
    [IO.File]::WriteAllText($env:MOCK_GIT_STATE_FILE, (@{ main = $commit; tag = $priorCommit } | ConvertTo-Json -Compress))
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
    $script:expectPrevious = $true
    $script:sentinels = @{}
    New-Fixture 'release-name'
    $release = (Read-Fixture).release
    if ($release.PSObject.Properties.Name -contains 'title' `
            -or (Get-DevRecord -Release $release).title -cne $oldName) {
        throw 'The publisher did not map the GitHub REST release name to the internal title.'
    }
    $journal = [pscustomobject] @{
        record = (Get-DevRecord -Release $release)
        tag = (Get-DevTag -RepositoryRoot $SourceDirectory)
        artifacts = @()
    }
    $release.name = 'Solstice dev'
    if (Test-DevRecord -Release $release -State $journal.record) {
        throw 'A changed GitHub release name passed record verification.'
    }
    $state = Read-Fixture
    $state.release.name = $release.name
    [IO.File]::WriteAllText($env:MOCK_GH_STATE_FILE, ($state | ConvertTo-Json -Depth 15 -Compress))
    $stage = Join-Path $script:casePath 'restore-stage'
    New-Item -ItemType Directory -Path $stage -Force | Out-Null
    Restore-DevTransaction -RepositoryRoot $SourceDirectory -ReleaseId 1234 -Journal $journal -StageDirectory $stage
    Assert-Previous
    $env:MOCK_GH_FAILURE = 'edit:final'
    $failed = $false
    try { Invoke-Publish } catch { $failed = $true }
    if (-not $failed) { throw 'A failed final edit did not trigger rollback.' }
    Assert-Previous
    $env:MOCK_GH_FAILURE = ''
    Invoke-Publish
    Assert-New
    foreach ($when in @('before', 'after')) {
        New-Fixture "rename-$when"
        Add-Sentinels
        $env:MOCK_GH_FAILURE = "rename:$($names[3])"
        $env:MOCK_GH_FAILURE_WHEN = $when
        $failed = $false
        try { Invoke-Publish } catch { $failed = $true }
        if ($when -ceq 'before') {
            if (-not $failed) { throw 'A failed rename before application did not fail publication.' }
            Assert-Previous
        } else {
            if ($failed) { throw "An applied rename did not finish publication: $($_.Exception.Message)" }
            Assert-New
        }
        Assert-Sentinels
        $env:MOCK_GH_FAILURE = ''
        Invoke-Publish
        Assert-New
        Assert-Sentinels
    }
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

    New-Fixture 'transport-exhausted-recovery'
    Add-Sentinels
    Set-TransportFailures -Rules @(
        @{ operation = 'rename'; key = $names[0]; when = 'before'; count = 1; message = 'original installer PATCH: EOF' },
        @{ operation = 'get'; key = 'release'; when = 'before'; count = 6; after = $installerPatch
            message = 'recovery state GET: EOF' }
    )
    $failureMessage = ''
    try { Invoke-Publish } catch { $failureMessage = $_.Exception.Message }
    if ($failureMessage -notmatch 'original installer PATCH: EOF' `
            -or $failureMessage -notmatch 'Recovery failed: Cannot read dev release 1234.*recovery state GET: EOF') {
        throw "The original rename error or exhausted recovery was lost: $failureMessage"
    }
    if ((Get-LogCount -Pattern $installerIdPatch) -ne 1) { throw 'Exhausted recovery repeated an ambiguous rename.' }
    if ((Get-ReadsAfterRename) -ne 6) { throw 'Recovery did not bound transient reads at three attempts each.' }
    $state = Read-Fixture
    $journal = @($state.release.assets | Where-Object { $_.name -ceq "Solstice-dev-transaction-$commit.json" })
    $backup = @($state.release.assets | Where-Object { $_.id -eq 101 -and $_.name -ceq "$($names[0]).previous-101" })
    $canonical = Get-DevAsset -Release $state.release -Name $names[0]
    if ($journal.Count -ne 1 -or $journal[0].state -cne 'uploaded' `
            -or $backup.Count -ne 1 -or $null -ne $canonical) {
        throw 'Exhausted recovery lost the journal or changed the previous installer.'
    }
    Assert-Sentinels
    $env:MOCK_GH_TRANSPORT = ''
    Invoke-Publish
    Assert-New
    Assert-Sentinels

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
    Assert-Previous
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
    Assert-Previous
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
        Assert-Previous
        Assert-Sentinels
    }
    New-Fixture 'staged-digest'
    $env:MOCK_GH_BAD_DIGEST = $names[2] -replace '(\.zip)$', "-$commit`$1"
    $failed = $false
    try { Invoke-Publish } catch { $failed = $true }
    if (-not $failed) { throw 'A mismatched staged asset digest was accepted.' }
    Assert-Previous
    $env:MOCK_GH_BAD_DIGEST = ''
    Invoke-Publish
    Assert-New
    $log = Get-Content -LiteralPath $env:MOCK_GH_LOG
    if (@($log | Where-Object { $_ -match '--clobber' }).Count) { throw 'Publication clobbered an asset.' }
    foreach ($when in @('before', 'after')) {
        New-Fixture "tag-$when"
        $env:MOCK_GIT_FAILURE = 'push'
        $env:MOCK_GIT_FAILURE_WHEN = $when
        $failed = $false
        try { Invoke-Publish } catch { $failed = $true }
        if ($when -ceq 'before') {
            if (-not $failed) { throw 'A failed tag push did not fail publication.' }
            Assert-Previous
        } else {
            if ($failed) { throw 'An applied tag push did not finish publication.' }
            Assert-New
        }
        $env:MOCK_GIT_FAILURE = ''
        Invoke-Publish
        Assert-New
    }
    foreach ($when in @('before', 'after')) {
        New-Fixture "record-$when"
        $env:MOCK_GH_FAILURE = 'edit:final'
        $env:MOCK_GH_FAILURE_WHEN = $when
        $failed = $false
        try { Invoke-Publish } catch { $failed = $true }
        if ($when -ceq 'before') {
            if (-not $failed) { throw 'A failed record edit did not fail publication.' }
            Assert-Previous
        } else {
            if ($failed) { throw 'An applied record edit did not finish publication.' }
            Assert-New
        }
        $env:MOCK_GH_FAILURE = ''
        Invoke-Publish
        Assert-New
    }
    New-Fixture 'recovery'
    $journal = [pscustomobject] @{
        schema = 1; release = 1234; commit = $commit
        tag = [pscustomobject] @{ ref = $oldCommit; commit = $oldCommit }
        record = [pscustomobject] @{ body = $oldRecord; target = $oldCommit; title = $oldName; prerelease = $true; draft = $false }
        artifacts = @()
    }
    $state = Read-Fixture
    foreach ($name in $names) {
        $id = 101 + [Array]::IndexOf($names, $name)
        $old = @($state.release.assets | Where-Object { $_.id -eq $id }) | Select-Object -First 1
        $staged = $name -replace '(\.exe|\.zip)(\.sha256)?$', "-$commit`$1`$2"
        $path = Join-Path $script:casePath $name
        $hash = [Security.Cryptography.SHA256]::Create()
        try {
            $bytes = [IO.File]::ReadAllBytes($path)
            $digest = 'sha256:' + [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant()
        } finally { $hash.Dispose() }
        $state.nextId = [int64] $state.nextId + 1
        $new = [pscustomobject] @{ id = $state.nextId; name = $name; size = $bytes.Length; digest = $digest; state = 'uploaded' }
        $old.name = "$name.previous-$id"
        $state.release.assets += $new
        $journal.artifacts += [pscustomobject] @{
            canonical = $name; staged = $staged; previous = (Get-DevAssetIdentity -Asset $old); new = $new
        }
    }
    $journal.artifacts | ForEach-Object { $_.previous.name = $_.canonical }
    $state.release.assets += [pscustomobject] @{ id = 999; name = "Solstice-dev-transaction-$commit.json"; size = 0; digest = ''; state = 'uploaded' }
    $journalText = $journal | ConvertTo-Json -Depth 8 -Compress
    $bytes = [Text.Encoding]::UTF8.GetBytes($journalText)
    $hash = [Security.Cryptography.SHA256]::Create()
    try { $digest = 'sha256:' + [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant() } finally { $hash.Dispose() }
    $journalAsset = @($state.release.assets | Where-Object { $_.id -eq 999 }) | Select-Object -First 1
    $journalAsset.size = $bytes.Length
    $journalAsset.digest = $digest
    $state.contents | Add-Member -NotePropertyName '999' -NotePropertyValue $journalText -Force
    [IO.File]::WriteAllText($env:MOCK_GH_STATE_FILE, ($state | ConvertTo-Json -Depth 15 -Compress))
    Invoke-Publish
    Assert-New
    Invoke-Publish
    Assert-New

    foreach ($failurePoint in @('recovery', 'publication')) {
        New-Fixture "prior-$failurePoint"
        Add-Sentinels
        Add-PriorJournal
        $env:MOCK_GH_FAILURE = if ($failurePoint -ceq 'recovery') {
            "rename:$($names[2])"
        } else {
            'edit:final'
        }
        $failed = $false
        try { Invoke-Publish } catch { $failed = $true }
        if (-not $failed) { throw "The prior journal did not stop $failurePoint failure." }
        $state = Read-Fixture
        $prior = @($state.release.assets | Where-Object { $_.name -ceq "Solstice-dev-transaction-$priorCommit.json" })
        if ($failurePoint -ceq 'recovery') {
            if ($prior.Count -ne 1) { throw 'Failed prior recovery removed its journal.' }
            $log = Get-Content -LiteralPath $env:MOCK_GH_LOG
            if (@($log | Where-Object { $_ -match "release upload dev .*-$commit\." }).Count) {
                throw 'New publication staged assets before prior recovery completed.'
            }
        } else {
            if ($prior.Count) { throw 'Recovered prior journal remained after new publication failed.' }
            Assert-Previous
        }
        Assert-Sentinels
        $env:MOCK_GH_FAILURE = ''
        Invoke-Publish
        Assert-New
        Assert-Sentinels
    }

    New-Fixture 'completed-journal'
    Add-Sentinels
    $journalName = "Solstice-dev-transaction-$commit.json"
    $env:MOCK_GH_FAILURE = "delete:$journalName"
    Invoke-Publish
    $completed = Read-Fixture
    if (@($completed.release.assets | Where-Object { $_.name -ceq $journalName }).Count -ne 1) {
        throw 'The failed journal deletion did not leave the completed journal.'
    }
    $completedTag = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
    $completedAssets = @($names | ForEach-Object {
        Get-DevAssetIdentity -Asset (Get-DevAsset -Release $completed.release -Name $_)
    })
    $env:MOCK_GH_FAILURE = ''
    Remove-Item -LiteralPath "$env:MOCK_GH_STATE_FILE.failure" -Force -ErrorAction SilentlyContinue
    $gitState = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
    $gitState.main = $priorCommit
    [IO.File]::WriteAllText($env:MOCK_GIT_STATE_FILE, ($gitState | ConvertTo-Json -Compress))
    Set-LocalArtifacts -Target $priorCommit
    $uploadName = $names[2] -replace '(\.zip)$', "-$priorCommit`$1"
    $env:MOCK_GH_FAILURE = "upload:$uploadName"
    $failed = $false
    try { Invoke-Publish -Target $priorCommit } catch { $failed = $true }
    if (-not $failed) { throw 'The next publication did not fail during staging.' }
    $after = Read-Fixture
    $afterTag = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
    if ($afterTag.tag -cne $completedTag.tag -or $after.release.body -cne $completed.release.body `
            -or $after.release.target_commitish -cne $completed.release.target_commitish `
            -or $after.release.draft -or -not $after.release.prerelease) {
        throw 'A failed next publication downgraded the completed tag or record.'
    }
    foreach ($expected in $completedAssets) {
        $actual = Get-DevAsset -Release $after.release -Name $expected.name
        if ($null -eq $actual -or [int64] $actual.id -ne $expected.id `
                -or [int64] $actual.size -ne $expected.size -or [string] $actual.digest -cne $expected.digest) {
            throw "A failed next publication changed completed asset '$($expected.name)'."
        }
    }
    if (@($after.release.assets | Where-Object { $_.name -ceq $journalName }).Count) {
        throw 'Recovery did not remove the completed journal before staging the next commit.'
    }
    Assert-Sentinels
    $env:MOCK_GH_FAILURE = ''
    Remove-Item -LiteralPath "$env:MOCK_GH_STATE_FILE.failure" -Force -ErrorAction SilentlyContinue
    Invoke-Publish -Target $priorCommit
    $retried = Read-Fixture
    $retriedTag = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
    if ($retriedTag.tag -cne $priorCommit -or $retried.release.target_commitish -cne $priorCommit `
            -or $retried.release.body -notmatch $priorCommit -or $retried.release.draft) {
        throw 'The next publication retry did not finish.'
    }
    foreach ($name in $names) {
        $asset = Get-DevAsset -Release $retried.release -Name $name
        if (-not (Test-ReleaseAssetMatchesFile -Asset $asset -Path (Join-Path $script:casePath $name))) {
            throw "The next publication retry changed '$name'."
        }
        $previous = @($completedAssets | Where-Object { $_.name -ceq $name }) | Select-Object -First 1
        $backup = Get-DevAsset -Release $retried.release -Name "$name.previous-$($previous.id)"
        if ($null -eq $backup -or $backup.id -ne $previous.id -or $backup.digest -cne $previous.digest) {
            throw "The next publication retry lost the prior successful asset '$name'."
        }
    }
    Assert-Sentinels

    $script:expectPrevious = $false
    New-Fixture 'first' -First
    $env:MOCK_GH_FAILURE = "rename:$($names[2])"
    $failed = $false
    try { Invoke-Publish } catch { $failed = $true }
    if (-not $failed) { throw 'First release failure did not stop publication.' }
    $state = Read-Fixture
    if (-not $state.release.draft -or @($state.release.assets | Where-Object { $names -contains $_.name }).Count -ne 0) {
        throw 'First release did not stay a draft without canonical assets.'
    }
    $tag = Get-Content -Raw -LiteralPath $env:MOCK_GIT_STATE_FILE | ConvertFrom-Json
    if ($tag.tag) { throw 'First release failure left a tag.' }
    $env:MOCK_GH_FAILURE = ''
    Invoke-Publish
    Assert-New
    Write-Host "Passed $script:caseCount Dev publication fixture cases."
} finally {
    foreach ($key in @('MOCK_GH_STATE_FILE', 'MOCK_GIT_STATE_FILE', 'MOCK_GH_LOG', 'MOCK_GIT_LOG',
            'MOCK_GH_FAILURE', 'MOCK_GIT_FAILURE', 'MOCK_GH_FAILURE_WHEN', 'MOCK_GIT_FAILURE_WHEN',
            'MOCK_GH_BAD_DIGEST', 'MOCK_GH_TRANSPORT', 'SOLSTICE_TEST_FIXTURE_LOAD_ONLY')) {
        Remove-Item "Env:$key" -ErrorAction SilentlyContinue
    }
}
