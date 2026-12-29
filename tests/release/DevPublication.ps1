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
$oldRecord = 'Previous dev record'
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
New-Item -ItemType Directory -Path $output -Force | Out-Null

function New-Fixture([string] $Case, [switch] $First) {
    $script:casePath = Join-Path $output $Case
    New-Item -ItemType Directory -Path $script:casePath -Force | Out-Null
    $env:MOCK_GH_STATE_FILE = Join-Path $script:casePath 'gh.json'
    $env:MOCK_GIT_STATE_FILE = Join-Path $script:casePath 'git.json'
    $env:MOCK_GH_LOG = Join-Path $script:casePath 'gh.log'
    $env:MOCK_GIT_LOG = Join-Path $script:casePath 'git.log'
    Remove-Item -LiteralPath "$env:MOCK_GH_STATE_FILE.failure", "$env:MOCK_GIT_STATE_FILE.failure",
        $env:MOCK_GH_LOG, $env:MOCK_GIT_LOG -Force -ErrorAction SilentlyContinue
    $env:MOCK_GH_FAILURE = ''
    $env:MOCK_GH_BAD_DIGEST = ''
    $env:MOCK_GIT_FAILURE = ''
    $env:MOCK_GH_FAILURE_WHEN = 'before'
    $env:MOCK_GIT_FAILURE_WHEN = 'before'
    $release = $null
    if (-not $First) {
        $release = [pscustomobject] @{
            id = 1234; tag_name = 'dev'; target_commitish = $oldCommit; prerelease = $true
            draft = $false; title = 'Solstice dev'; body = $oldRecord; assets = @()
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

function Assert-Previous {
    $state = Read-Fixture
    if ($state.release.body -cne $oldRecord -or $state.release.target_commitish -cne $oldCommit `
            -or $state.release.draft -or -not $state.release.prerelease) { throw 'Previous record changed.' }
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
            -or $state.release.draft -or -not $state.release.prerelease) { throw 'New record is inconsistent.' }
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

function Invoke-Publish {
    Publish-DevRelease -RepositoryRoot $SourceDirectory -OutputDirectory $script:casePath -Commit $commit
}

try {
    $script:expectPrevious = $true
    foreach ($when in @('before', 'after')) {
        New-Fixture "rename-$when"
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
        $env:MOCK_GH_FAILURE = ''
        Invoke-Publish
        Assert-New
    }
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
        record = [pscustomobject] @{ body = $oldRecord; target = $oldCommit; title = 'Solstice dev'; prerelease = $true; draft = $false }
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
} finally {
    foreach ($key in @('MOCK_GH_STATE_FILE', 'MOCK_GIT_STATE_FILE', 'MOCK_GH_LOG', 'MOCK_GIT_LOG',
            'MOCK_GH_FAILURE', 'MOCK_GIT_FAILURE', 'MOCK_GH_FAILURE_WHEN', 'MOCK_GIT_FAILURE_WHEN',
            'MOCK_GH_BAD_DIGEST', 'SOLSTICE_TEST_FIXTURE_LOAD_ONLY')) {
        Remove-Item "Env:$key" -ErrorAction SilentlyContinue
    }
}
