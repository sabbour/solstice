$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $root 'tools\release'
. (Join-Path $tools 'promotion.ps1')
$artifacts = Join-Path $tools 'windows-artifacts.ps1'
$validate = Join-Path $tools 'validate.ps1'
$version = (Get-Content -Raw (Join-Path $root 'package.json') | ConvertFrom-Json).version
$commit = git -C $root rev-parse HEAD
$temp = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString()))

function Assert-Rejected([scriptblock] $Action, [string] $Pattern) {
    try { & $Action } catch {
        if ($_.Exception.Message -match $Pattern) { return }
        throw
    }
    throw "Expected rejection: $Pattern"
}

function New-Stage([string] $Label) {
    $directory = (New-Item -ItemType Directory -Path (Join-Path $temp $Label)).FullName
    foreach ($name in (Get-ReleaseNames $Label)) {
        $text = $name
        if ($name.EndsWith('.sha256')) {
            $file = $name.Replace('.sha256','')
            $text = "$(Get-Sha256File (Join-Path $directory $file))  $file"
        }
        Write-DevText (Join-Path $directory $name) $text
    }
    Write-DevText (Join-Path $directory "Solstice-$Label-release-notes.md") "**Unsigned Windows build.**`nCommit: $commit"
    return $directory
}

try {
    $env:GITHUB_OUTPUT = Join-Path $temp 'outputs'
    $env:GITHUB_REPOSITORY = 'sabbour/solstice'
    $env:GITHUB_RUN_ID = '123'
    $env:GITHUB_SHA = $commit
    $env:SOLSTICE_SIGNING = 'unsigned'
    $env:SOLSTICE_WINDOWS_PUBLISH = 'enabled'
    $env:GITHUB_EVENT_NAME = 'push'
    $env:GITHUB_REF = 'refs/heads/main'
    Assert-PublishEvent Dev $version
    foreach ($event in 'pull_request','workflow_dispatch','release') {
        $env:GITHUB_EVENT_NAME = $event
        Assert-Rejected { Assert-PublishEvent Dev $version } 'authorized'
    }
    $env:GITHUB_EVENT_NAME = 'push'
    $env:GITHUB_REPOSITORY = 'other/solstice'
    Assert-Rejected { Assert-PublishEvent Dev $version } 'authorized'
    $env:GITHUB_REPOSITORY = 'sabbour/solstice'
    $env:SOLSTICE_WINDOWS_PUBLISH = ''
    Assert-Rejected { Assert-PublishEvent Dev $version } 'authorized'
    $env:SOLSTICE_WINDOWS_PUBLISH = 'enabled'
    foreach ($tag in "v$version-test", "V$version", 'release-test-extra-file') {
        $env:GITHUB_REF = "refs/tags/$tag"
        Assert-Rejected { Assert-PublishEvent Stable $version } 'authorized'
    }
    $env:GITHUB_REF = "refs/tags/v$version"
    Assert-PublishEvent Stable $version
    Assert-Rejected { & $validate -ReleaseTag 'v999.999.999' } 'does not match'
    Write-DevText (Join-Path $temp 'missing.md') '# Missing release section'
    Assert-Rejected { & $validate -ReleaseTag "v$version" -ChangelogPath (Join-Path $temp 'missing.md') } 'does not contain'
    $zip = Join-Path $temp 'extra.zip'
    $archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
    try {
        $null = $archive.CreateEntry('Solstice.exe')
        $null = $archive.CreateEntry('unexpected.txt')
    } finally { $archive.Dispose() }
    Assert-Rejected { Assert-ReleaseZip $zip @('Solstice.exe') } 'allowlist'

    $dev = New-Stage dev
    function az { $global:LASTEXITCODE = 1 }
    Assert-Rejected { & (Join-Path $tools 'sign.ps1') -Path (Join-Path $dev 'Solstice-dev-windows-x64-setup.exe') } 'not authenticated'
    foreach ($signing in '', 'signed', 'unknown') {
        $env:SOLSTICE_SIGNING = $signing
        Assert-Rejected { & $artifacts Stage Dev $dev } 'signing policy'
    }
    $env:SOLSTICE_SIGNING = 'unsigned'
    $env:GITHUB_EVENT_NAME = 'workflow_dispatch'
    & $artifacts Stage Dev $dev
    $env:EXPECTED_MANIFEST = (Get-Content $env:GITHUB_OUTPUT -Raw).Trim().Split('=')[1]
    & $artifacts Verify Dev $dev
    Assert-Rejected { Assert-PublishEvent Dev $version } 'authorized'
    $env:GITHUB_EVENT_NAME = 'push'
    $env:GITHUB_RUN_ID = '456'
    Assert-Rejected { & $artifacts Verify Dev $dev } 'manifest'
    $env:GITHUB_RUN_ID = '123'
    $env:GITHUB_SHA = '0' * 40
    Assert-Rejected { & $artifacts Verify Dev $dev } 'checkout'
    $env:GITHUB_SHA = $commit
    Write-DevText (Join-Path $dev 'extra.txt') 'extra'
    Assert-Rejected { & $artifacts Verify Dev $dev } 'Unexpected'
    Remove-Item -LiteralPath (Join-Path $dev 'extra.txt')
    $legacySource = Join-Path $dev 'Solstice-dev-source.zip'
    Write-DevText $legacySource 'old'
    Assert-Rejected { & $artifacts Verify Dev $dev } 'Unexpected'
    Remove-Item -LiteralPath $legacySource
    Write-DevText (Join-Path $dev 'Solstice-dev-windows-x64-setup.exe') 'different'
    Assert-Rejected { & $artifacts Verify Dev $dev } 'manifest'
    & $artifacts Stage Dev $dev
    Assert-Rejected { & $artifacts Verify Dev $dev } 'manifest'
    if (@(Get-ChildItem $dev).Count -ne 3 -or (Get-ChildItem $dev -Filter '*.sha256')) {
        throw 'Dev must contain just the installer, notes and manifest.'
    }

    $stable = New-Stage $version
    & $artifacts Stage Stable $stable
    $env:EXPECTED_MANIFEST = (Get-Content $env:GITHUB_OUTPUT)[-1].Split('=')[1]
    & $artifacts Verify Stable $stable
    $checksum = Join-Path $stable "Solstice-$version-windows-x64.zip.sha256"
    $text = [IO.File]::ReadAllText($checksum)
    Write-DevText $checksum 'wrong'
    Assert-Rejected { & $artifacts Verify Stable $stable } 'checksum'
    Write-DevText $checksum $text
    $script:draft = $null
    $script:published = 0
    $script:reads = 0
    function git {
        $global:LASTEXITCODE = 0
        if ($args -notcontains 'ls-remote') { throw "Unexpected git call: $args" }
        ++$script:reads
        "$commit`trefs/tags/v$version"
    }
    function gh {
        $global:LASTEXITCODE = 0
        switch ($args[1]) {
            'repos/sabbour/solstice/releases?per_page=100' {
                if ($null -eq $script:draft) { '[]' } else { ConvertTo-Json -InputObject @($script:draft) -Depth 5 }
            }
            'create' {
                if ($script:draft -or $args -notcontains '--draft') { throw 'Unsafe create.' }
                $script:draft = [pscustomobject] @{
                    tag_name = "v$version"; id = 10; draft = $true; prerelease = $false
                    body = [IO.File]::ReadAllText($args[-2]); assets = @()
                }
            }
            'upload' {
                foreach ($path in $args[3..7]) {
                    $script:draft.assets += [pscustomobject] @{
                        name = Split-Path -Leaf $path; size = (Get-Item $path).Length
                        state = 'uploaded'; digest = "sha256:$(Get-Sha256File $path)"
                    }
                }
                if ($corrupt) { $script:draft.assets[0].digest = 'wrong' }
            }
            '--method' {
                if ($args[2] -ne 'PATCH' -or $args[3] -ne 'repos/sabbour/solstice/releases/10' `
                        -or $args -notcontains 'draft=false') { throw 'Unexpected draft mutation.' }
                $script:draft.draft = $false
                ++$script:published
            }
            default { throw "Unexpected gh call: $args" }
        }
    }
    $publish = { Publish-StableRelease $root $stable "v$version" $commit }
    $corrupt = $true
    Assert-Rejected $publish 'asset mismatch'
    Assert-Rejected $publish 'already exists'
    if ($script:published) { throw 'Published a bad draft.' }
    $script:draft = $null
    $script:reads = 0
    $corrupt = $false
    & $publish
    if ($script:published -ne 1 -or $script:reads -ne 2) { throw 'Missing stable promotion or tag recheck.' }
    Assert-Rejected $publish 'already exists'
    Write-Host 'Passed Windows artifact and Stable draft fixtures.'
} finally {
    Remove-Item -LiteralPath $temp.FullName -Recurse -Force
}
