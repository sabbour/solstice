$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Get-Sha256File {
    param([Parameter(Mandatory)][string] $Path)

    $stream = [IO.File]::OpenRead($Path)
    try {
        $hash = [Security.Cryptography.SHA256]::Create()
        try {
            $bytes = $hash.ComputeHash($stream)
            return ([BitConverter]::ToString($bytes).Replace('-', '')).ToLowerInvariant()
        } finally {
            $hash.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
}

function Invoke-DevBuild {
    param(
        [Parameter(Mandatory)]
        [string] $BuildScript,

        [Parameter(Mandatory)]
        [string] $RepositoryRoot
    )

    $hadChannel = Test-Path Env:SOLSTICE_BUILD_CHANNEL
    $oldChannel = $env:SOLSTICE_BUILD_CHANNEL
    $env:SOLSTICE_BUILD_CHANNEL = 'Dev'
    Push-Location $RepositoryRoot
    try {
        & $BuildScript all -Preset x64-release
        if ($LASTEXITCODE -ne 0) {
            throw "The x64 release build failed with exit code $LASTEXITCODE."
        }
    } finally {
        Pop-Location
        if ($hadChannel) {
            $env:SOLSTICE_BUILD_CHANNEL = $oldChannel
        } else {
            Remove-Item Env:SOLSTICE_BUILD_CHANNEL -ErrorAction SilentlyContinue
        }
    }
}

function Get-DevInstallerRecord {
    param(
        [Parameter(Mandatory)]
        [string] $Commit,

        [Parameter(Mandatory)]
        [string] $InstallerPath,

        [Parameter(Mandatory)]
        [bool] $Draft
    )

    $releaseJson = & gh api 'repos/sabbour/solstice/releases/tags/dev'
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot read the uploaded dev release (exit code $LASTEXITCODE)."
    }
    $release = $releaseJson | ConvertFrom-Json
    if ($release.tag_name -cne 'dev' `
            -or $release.target_commitish -cne $Commit `
            -or $release.prerelease -cne $true `
            -or $release.draft -cne $Draft) {
        throw 'The uploaded dev release does not match the packaged commit and publication state.'
    }

    $installerName = Split-Path -Leaf $InstallerPath
    $matches = @($release.assets | Where-Object { $_.name -ceq $installerName })
    if ($matches.Count -ne 1) {
        throw "Expected one uploaded dev installer named '$installerName'. Found $($matches.Count)."
    }

    $asset = $matches[0]
    $assetId = [int64] 0
    if (-not [int64]::TryParse([string] $asset.id, [ref] $assetId) `
            -or $assetId -le 0) {
        throw 'The uploaded dev installer has no numeric asset ID.'
    }
    $expectedSize = (Get-Item -LiteralPath $InstallerPath).Length
    if ($expectedSize -le 0) {
        throw 'The packaged dev installer is empty.'
    }
    if ([int64] $asset.size -ne $expectedSize) {
        throw "The uploaded dev installer size changed. Expected $expectedSize; found $($asset.size)."
    }
    if ($asset.state -cne 'uploaded') {
        throw "The uploaded dev installer is in state '$($asset.state)'."
    }

    $localDigest = Get-Sha256File -Path $InstallerPath
    $expectedDigest = "sha256:$localDigest"
    if ([string] $asset.digest -cne $expectedDigest) {
        throw "The uploaded dev installer digest changed. Expected $expectedDigest."
    }

    return [pscustomobject] @{
        name = $installerName
        assetId = $assetId
        size = [int64] $asset.size
        digest = [string] $asset.digest
    }
}

function Add-FinalDevRecord {
    param(
        [Parameter(Mandatory)]
        [string] $Notes,

        [Parameter(Mandatory)]
        [string] $Version,

        [Parameter(Mandatory)]
        [string] $Commit,

        [Parameter(Mandatory)]
        [pscustomobject] $Installer
    )

    $record = [ordered] @{
        schema = 1
        version = $Version
        commit = $Commit
        installer = [ordered] @{
            name = $Installer.name
            assetId = $Installer.assetId
            size = $Installer.size
            digest = $Installer.digest
        }
    }
    $recordJson = $record | ConvertTo-Json -Compress -Depth 4
    return @(
        $Notes.TrimEnd()
        ''
        '<!-- solstice-dev-record'
        $recordJson
        '-->'
        ''
    ) -join "`n"
}

function Publish-DevRelease {
    param(
        [Parameter(Mandatory)]
        [string] $RepositoryRoot,

        [Parameter(Mandatory)]
        [string] $OutputDirectory,

        [Parameter(Mandatory)]
        [string] $Commit
    )

    $remoteRefs = @(& git -C $RepositoryRoot ls-remote origin `
        refs/heads/main refs/tags/dev)
    if ($LASTEXITCODE -ne 0) {
        throw 'Cannot read the remote main branch and dev tag.'
    }
    $mainRef = @($remoteRefs | Where-Object { $_ -match '\srefs/heads/main$' })
    if ($mainRef.Count -ne 1 -or ($mainRef[0] -split '\s+')[0] -cne $Commit) {
        throw 'The dev release must use the latest commit on origin/main.'
    }
    $release = @(& gh release view dev --json tagName 2>&1)
    $releaseExists = $LASTEXITCODE -eq 0
    if (-not $releaseExists `
            -and ($release -join "`n") -notmatch 'release not found|HTTP 404') {
        throw "Cannot read the dev release: $($release -join "`n")"
    }

    $devRef = @($remoteRefs | Where-Object { $_ -match '\srefs/tags/dev$' })
    if ($devRef.Count -eq 0 -or ($devRef[0] -split '\s+')[0] -cne $Commit) {
        & git -C $RepositoryRoot push --force origin `
            "${Commit}:refs/tags/dev"
        if ($LASTEXITCODE -ne 0) {
            throw "Cannot update the dev tag (exit code $LASTEXITCODE)."
        }
    }

    $notes = Join-Path $OutputDirectory 'Solstice-dev-release-notes.md'
    $artifacts = @(
        'Solstice-dev-windows-x64.zip'
        'Solstice-dev-windows-x64.zip.sha256'
        'Solstice-dev-windows-x64-setup.exe'
        'Solstice-dev-windows-x64-setup.exe.sha256'
        'Solstice-dev-source.zip'
    ) | ForEach-Object { Join-Path $OutputDirectory $_ }

    if (-not $releaseExists) {
        & gh release create dev --target $Commit --prerelease `
            --title 'Solstice dev' --notes-file $notes --draft
    } else {
        & gh release edit dev --target $Commit --prerelease `
            --title 'Solstice dev'
    }
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot prepare the dev release (exit code $LASTEXITCODE)."
    }

    & gh release upload dev @artifacts --clobber
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot upload the dev release assets (exit code $LASTEXITCODE)."
    }

    $installerPath = Join-Path $OutputDirectory `
        'Solstice-dev-windows-x64-setup.exe'
    $installer = Get-DevInstallerRecord `
        -Commit $Commit `
        -InstallerPath $installerPath `
        -Draft (-not $releaseExists)
    $package = Get-Content -Raw -LiteralPath (
        Join-Path $RepositoryRoot 'package.json') | ConvertFrom-Json
    $finalNotes = Add-FinalDevRecord `
        -Notes (Get-Content -Raw -LiteralPath $notes) `
        -Version ([string] $package.version) `
        -Commit $Commit `
        -Installer $installer
    $finalNotesPath = Join-Path $OutputDirectory `
        'Solstice-dev-release-notes-final.md'
    Set-Content -LiteralPath $finalNotesPath -Value $finalNotes -Encoding utf8

    if ($releaseExists) {
        & gh release edit dev --target $Commit --prerelease `
            --title 'Solstice dev' --notes-file $finalNotesPath
    } else {
        & gh release edit dev --target $Commit --prerelease `
            --title 'Solstice dev' --notes-file $finalNotesPath --draft=false
    }
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot publish the final dev release record (exit code $LASTEXITCODE)."
    }
}
