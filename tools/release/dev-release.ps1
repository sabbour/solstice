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

function Get-DevInstallerRecord {
    param(
        [Parameter(Mandatory)]
        [string] $Commit,

        [Parameter(Mandatory)]
        [string] $InstallerPath
    )

    $releaseJson = & gh api 'repos/sabbour/solstice/releases/tags/dev'
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot read the uploaded dev release (exit code $LASTEXITCODE)."
    }
    $release = $releaseJson | ConvertFrom-Json
    if ($release.tag_name -cne 'dev' `
            -or $release.target_commitish -cne $Commit `
            -or $release.prerelease -cne $true `
            -or $release.draft -cne $true) {
        throw 'The uploaded dev release does not match the packaged commit and draft state.'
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
