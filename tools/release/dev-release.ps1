$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Resolve-ReleasePath {
    param(
        [Parameter(Mandatory)]
        [string] $RepositoryRoot,

        [Parameter(Mandatory)]
        [string] $Path
    )

    $root = (Resolve-Path -LiteralPath $RepositoryRoot).Path
    # PowerShell and .NET can use different current directories in a linked worktree.
    if (-not [IO.Path]::IsPathRooted($Path)) {
        $Path = Join-Path $root $Path
    } elseif ($Path -match '^[\\/][^\\/]') {
        $Path = [IO.Path]::GetPathRoot($root) + $Path.TrimStart([char[]] '\/')
    } elseif ($Path -match '^[A-Za-z]:[^\\/]') {
        $drive = $Path.Substring(0, 2)
        if ($drive -ieq [IO.Path]::GetPathRoot($root).TrimEnd('\')) {
            $Path = Join-Path $root $Path.Substring(2)
        }
    }
    return [IO.Path]::GetFullPath($Path)
}

function Resolve-ExistingReleasePath {
    param([string] $Path, [int] $Links = 0)

    if ($Links -gt 32) {
        throw "Too many links in release path: $Path"
    }
    $Path = [IO.Path]::GetFullPath($Path)
    $parent = [IO.Path]::GetDirectoryName($Path)
    if ($parent -and $parent -ine $Path) {
        $parent = Resolve-ExistingReleasePath -Path $parent -Links $Links
        $Path = Join-Path $parent ([IO.Path]::GetFileName($Path))
    }
    if (Test-Path -LiteralPath $Path) {
        $item = Get-Item -LiteralPath $Path -Force
        $target = $item.PSObject.Properties['Target']
        if ($target -and $target.Value) {
            $targetPath = @($target.Value)[0]
            if (-not [IO.Path]::IsPathRooted($targetPath)) {
                $targetPath = Join-Path $parent $targetPath
            }
            return Resolve-ExistingReleasePath -Path $targetPath -Links ($Links + 1)
        }
    }
    return $Path
}

function Assert-ReleaseOutputDirectory {
    param(
        [Parameter(Mandatory)]
        [string] $RepositoryRoot,

        [Parameter(Mandatory)]
        [string] $OutputDirectory
    )

    $root = (Resolve-Path -LiteralPath $RepositoryRoot).Path
    $output = Resolve-ReleasePath -RepositoryRoot $root -Path $OutputDirectory
    $roots = @($root, (Resolve-ExistingReleasePath -Path $root))
    $outputs = @($output, (Resolve-ExistingReleasePath -Path $output))
    foreach ($candidate in $outputs) {
        $driveRoot = [IO.Path]::GetPathRoot($candidate)
        if ($candidate.TrimEnd([char[]] '\/') -ieq $driveRoot.TrimEnd([char[]] '\/')) {
            throw "The release output directory cannot be the checkout, an ancestor, or a filesystem root: $output"
        }
        foreach ($checkout in $roots) {
            $current = $checkout
            while ($current) {
                if ($candidate.TrimEnd([char[]] '\/') -ieq $current.TrimEnd([char[]] '\/')) {
                    throw "The release output directory cannot be the checkout, an ancestor, or a filesystem root: $output"
                }
                $parent = [IO.Path]::GetDirectoryName($current)
                $current = if ($parent -and $parent -ine $current) { $parent } else { $null }
            }
        }
    }
    if ((Test-Path -LiteralPath $output) `
            -and -not (Test-Path -LiteralPath $output -PathType Container)) {
        throw "The release output path is not a directory: $output"
    }
}

function Publish-ReleaseArtifacts {
    param(
        [Parameter(Mandatory)]
        [string] $StageDirectory,

        [Parameter(Mandatory)]
        [string] $OutputDirectory,

        [Parameter(Mandatory)]
        [string[]] $Names
    )

    foreach ($name in $Names) {
        if ([IO.Path]::GetFileName($name) -cne $name) {
            throw "Invalid release artifact name: $name"
        }
        $source = Join-Path $StageDirectory $name
        $destination = Join-Path $OutputDirectory $name
        if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
            throw "The staged release artifact was not found: $source"
        }
        if ((Test-Path -LiteralPath $destination) `
                -and -not (Test-Path -LiteralPath $destination -PathType Leaf)) {
            throw "The release artifact destination is not a file: $destination"
        }
    }
    foreach ($name in $Names) {
        $source = Join-Path $StageDirectory $name
        $destination = Join-Path $OutputDirectory $name
        if (Test-Path -LiteralPath $destination) {
            [IO.File]::Replace($source, $destination, [NullString]::Value)
        } else {
            [IO.File]::Move($source, $destination)
        }
    }
}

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

function Test-ReleaseAssetMatchesFile {
    param(
        [Parameter(Mandatory)]
        [pscustomobject] $Asset,

        [Parameter(Mandatory)]
        [string] $Path
    )

    $size = (Get-Item -LiteralPath $Path).Length
    $digest = "sha256:$(Get-Sha256File -Path $Path)"
    return [int64] $Asset.size -eq $size `
        -and [string] $Asset.digest -ceq $digest `
        -and [string] $Asset.state -ceq 'uploaded'
}

function Assert-RemoteTagCommit {
    param(
        [Parameter(Mandatory)]
        [string] $RepositoryRoot,

        [Parameter(Mandatory)]
        [string] $ReleaseTag,

        [Parameter(Mandatory)]
        [string] $Commit
    )

    $remoteRefs = @(& git -C $RepositoryRoot ls-remote origin `
        "refs/tags/$ReleaseTag" "refs/tags/$ReleaseTag^{}")
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot read the remote release tag '$ReleaseTag'."
    }
    $peeledRef = @($remoteRefs |
        Where-Object {
            $_ -match "\srefs/tags/$([regex]::Escape($ReleaseTag))\^\{\}$"
        })
    $directRef = @($remoteRefs |
        Where-Object {
            $_ -match "\srefs/tags/$([regex]::Escape($ReleaseTag))$"
        })
    $tagRef = if ($peeledRef.Count -eq 1) {
        $peeledRef[0]
    } else {
        $directRef | Select-Object -First 1
    }
    if (-not $tagRef -or ($tagRef -split '\s+')[0] -cne $Commit) {
        throw "The remote tag '$ReleaseTag' does not identify the packaged commit."
    }
}

function Test-DevTransportFailure {
    param([string] $Message)

    if ($Message -match '(?i)\bHTTP\s+(401|403|404|409|422|429)\b') { return $false }
    return $Message -match '(?i)(\bEOF\b|connection (was )?(reset|aborted|closed|refused|timed out)|forcibly closed|broken pipe|i/o timeout|TLS handshake timeout|context deadline exceeded|request (timeout|timed out)|operation timed out|temporarily unavailable|\bHTTP\s+(408|502|503|504)\b)'
}

function Invoke-DevGithubApi {
    param([string[]] $Arguments, [string] $Failure, [switch] $RetryTransport)

    $PSNativeCommandUseErrorActionPreference = $false
    $attempts = if ($RetryTransport) { 3 } else { 1 }
    for ($attempt = 1; $attempt -le $attempts; ++$attempt) {
        $output = @()
        $error = $null
        try {
            $output = @(& gh @Arguments 2>&1)
            $code = $LASTEXITCODE
        } catch {
            $error = $_
            $code = $LASTEXITCODE
        }
        if ($code -eq 0 -and $null -eq $error) {
            return $output | Where-Object { $_ -is [string] }
        }
        $message = (@($output | ForEach-Object { [string] $_ }) -join "`n").Trim()
        if ($null -ne $error -and $message -notmatch [regex]::Escape($error.Exception.Message)) {
            $message = (@($message, $error.Exception.Message) | Where-Object { $_ }) -join "`n"
        }
        $detail = if ($message) { ": $message" } else { " (exit code $code)." }
        $failure = "$Failure$detail"
        if ($attempt -lt $attempts -and (Test-DevTransportFailure -Message $message)) { continue }
        throw $failure
    }
}

function Rename-ReleaseAsset {
    param(
        [Parameter(Mandatory)]
        [int64] $AssetId,

        [Parameter(Mandatory)]
        [string] $Name
    )

    $response = Invoke-DevGithubApi -Arguments @('api', '--method', 'PATCH',
        "repos/sabbour/solstice/releases/assets/$AssetId", '-f', "name=$Name") `
        -Failure "Cannot rename release asset $AssetId to '$Name'"
    $renamed = $response -join "`n" | ConvertFrom-Json
    if ([string] $renamed.name -cne $Name) {
        throw "Release asset $AssetId was not renamed to '$Name'."
    }
}

function Remove-UnreferencedReleaseAsset {
    param(
        [Parameter(Mandatory)]
        [pscustomobject] $Release,

        [Parameter(Mandatory)]
        [pscustomobject] $Asset
    )

    $assetId = [int64] $Asset.id
    if ([string] $Release.body -match `
            ('"assetId"\s*:\s*' + [regex]::Escape([string] $assetId) + '\b')) {
        throw "Release asset $assetId is referenced by the current dev record."
    }
    $error = $null
    try {
        & gh api --method DELETE "repos/sabbour/solstice/releases/assets/$assetId"
        if ($LASTEXITCODE -ne 0) { throw "Cannot remove unreferenced release asset $assetId." }
    } catch { $error = $_ }
    $release = Get-DevReleaseById -ReleaseId $Release.id
    if ($null -ne (Get-DevAsset -Release $release -Id $assetId) -and $null -ne $error) {
        throw $error
    }
}

function Get-DevRelease {
    $response = & gh api 'repos/sabbour/solstice/releases?per_page=100'
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot list the dev releases (exit code $LASTEXITCODE)."
    }
    $parsed = ConvertFrom-Json -InputObject ($response -join "`n")
    $matches = @(
        foreach ($candidate in [object[]] $parsed) {
            if ($candidate.PSObject.Properties.Name -contains 'tag_name' `
                    -and $candidate.tag_name -ceq 'dev') {
                $candidate
            }
        }
    )
    if ($matches.Count -gt 1) {
        throw "Expected at most one dev release. Found $($matches.Count)."
    }
    return $matches | Select-Object -First 1
}

function Get-DevReleaseById {
    param([Parameter(Mandatory)][int64] $ReleaseId)

    $response = Invoke-DevGithubApi -Arguments @('api', "repos/sabbour/solstice/releases/$ReleaseId") `
        -Failure "Cannot read dev release $ReleaseId" -RetryTransport
    return $response -join "`n" | ConvertFrom-Json
}

function Get-DevTag {
    param([string] $RepositoryRoot)

    $refs = @(& git -C $RepositoryRoot ls-remote origin 'refs/tags/dev' 'refs/tags/dev^{}')
    if ($LASTEXITCODE -ne 0) {
        throw 'Cannot read the remote dev tag.'
    }
    $direct = @($refs | Where-Object { $_ -match '\srefs/tags/dev$' })
    $peeled = @($refs | Where-Object { $_ -match '\srefs/tags/dev\^\{\}$' })
    if ($direct.Count -gt 1 -or $peeled.Count -gt 1) {
        throw 'The remote dev tag is not unique.'
    }
    return [pscustomobject] @{
        ref = if ($direct.Count) { ($direct[0] -split '\s+')[0] } else { '' }
        commit = if ($peeled.Count) { ($peeled[0] -split '\s+')[0] } elseif ($direct.Count) {
            ($direct[0] -split '\s+')[0]
        } else { '' }
    }
}

function Set-DevTag {
    param([string] $RepositoryRoot, [string] $Ref)

    if ($Ref) {
        & git -C $RepositoryRoot push --force origin "${Ref}:refs/tags/dev"
    } else {
        & git -C $RepositoryRoot push origin ':refs/tags/dev'
    }
    if ($LASTEXITCODE -ne 0) {
        throw 'Cannot update the remote dev tag.'
    }
}

function Get-DevAsset {
    param([pscustomobject] $Release, [string] $Name, [int64] $Id = 0)

    $matches = @($Release.assets | Where-Object {
        if ($Id) { [int64] $_.id -eq $Id } else { $_.name -ceq $Name }
    })
    if ($matches.Count -gt 1) {
        throw "Expected at most one dev asset '$Name'. Found $($matches.Count)."
    }
    return $matches | Select-Object -First 1
}

function Get-DevAssetIdentity {
    param([pscustomobject] $Asset)

    if ($null -eq $Asset) { return $null }
    return [pscustomobject] @{
        id = [int64] $Asset.id
        name = [string] $Asset.name
        size = [int64] $Asset.size
        digest = [string] $Asset.digest
        state = [string] $Asset.state
    }
}

function Assert-DevAssetIdentity {
    param([pscustomobject] $Asset, [pscustomobject] $Expected)

    if ($null -eq $Asset -or $null -eq $Expected `
            -or [int64] $Asset.id -ne [int64] $Expected.id `
            -or [int64] $Asset.size -ne [int64] $Expected.size `
            -or [string] $Asset.digest -cne [string] $Expected.digest `
            -or ([string] $Expected.state -and [string] $Asset.state -cne [string] $Expected.state)) {
        throw "Dev asset $($Expected.id) changed or is not uploaded."
    }
}

function Set-DevAssetName {
    param([int64] $ReleaseId, [pscustomobject] $Asset, [string] $Name)

    $release = Get-DevReleaseById -ReleaseId $ReleaseId
    $current = Get-DevAsset -Release $release -Id $Asset.id
    if ($null -eq $current) { throw "Dev asset $($Asset.id) is missing." }
    Assert-DevAssetIdentity -Asset $current -Expected $Asset
    if ($current.name -ceq $Name) { return }
    $originalName = [string] $current.name
    $occupied = Get-DevAsset -Release $release -Name $Name
    if ($null -ne $occupied) { throw "Dev asset name '$Name' is occupied." }
    for ($attempt = 1; $attempt -le 3; ++$attempt) {
        $renameError = $null
        try {
            Rename-ReleaseAsset -AssetId $Asset.id -Name $Name
        } catch {
            $renameError = $_
        }
        try {
            $release = Get-DevReleaseById -ReleaseId $ReleaseId
            $current = Get-DevAsset -Release $release -Id $Asset.id
            $occupied = Get-DevAsset -Release $release -Name $Name
        } catch {
            if ($null -ne $renameError) { throw $renameError }
            throw
        }
        if ($null -eq $current) {
            if ($null -ne $renameError) { throw $renameError }
            throw "Dev asset $($Asset.id) is missing."
        }
        if ($current.name -ceq $Name) {
            Assert-DevAssetIdentity -Asset $current -Expected $Asset
            return
        }
        if ($null -ne $occupied) { throw "Dev asset name '$Name' is occupied." }
        if ($current.name -cne $originalName) {
            throw "Dev asset $($Asset.id) changed to an unexpected name '$($current.name)'."
        }
        if ($null -eq $renameError) { throw "Dev asset $($Asset.id) was not renamed to '$Name'." }
        if ($attempt -eq 3 -or -not (Test-DevTransportFailure -Message $renameError.Exception.Message)) {
            throw $renameError
        }
    }
}

function Write-DevText {
    param([string] $Path, [AllowEmptyString()][string] $Text)

    [IO.File]::WriteAllText($Path, $Text, [Text.UTF8Encoding]::new($false))
}

function Get-DevJournal {
    param([pscustomobject] $Release, [string] $Name)

    $asset = Get-DevAsset -Release $Release -Name $Name
    if ($null -eq $asset) { return $null }
    if ([string] $asset.state -cne 'uploaded') { throw 'The dev publication journal is not uploaded.' }
    $response = & gh api -H 'Accept: application/octet-stream' `
        "repos/sabbour/solstice/releases/assets/$($asset.id)"
    if ($LASTEXITCODE -ne 0) { throw 'Cannot read the dev publication journal.' }
    $text = $response -join "`n"
    $bytes = [Text.Encoding]::UTF8.GetBytes($text)
    $hash = [Security.Cryptography.SHA256]::Create()
    try {
        $digest = 'sha256:' + ([BitConverter]::ToString($hash.ComputeHash($bytes))).Replace('-', '').ToLowerInvariant()
    } finally {
        $hash.Dispose()
    }
    if ([int64] $asset.size -ne $bytes.Length -or [string] $asset.digest -cne $digest) {
        throw 'The dev publication journal digest does not match.'
    }
    $journal = $text | ConvertFrom-Json
    $commit = ($Name -split '-')[-1] -replace '\.json$', ''
    if ([int] $journal.schema -ne 1 -or [string] $journal.commit -cne $commit `
            -or [int64] $journal.release -ne [int64] $Release.id) {
        throw 'The dev publication journal does not identify this release and commit.'
    }
    return $journal
}

function Get-DevJournals {
    param([pscustomobject] $Release)

    $assets = @($Release.assets | Where-Object {
        $_.name -cmatch '^Solstice-dev-transaction-[0-9a-f]{40}\.json$'
    } | Sort-Object -Property { [int64] $_.id } -Descending)
    foreach ($asset in $assets) {
        [pscustomobject] @{
            name = $asset.name
            journal = (Get-DevJournal -Release $Release -Name $asset.name)
        }
    }
}

function Test-DevJournalCommitted {
    param([pscustomobject] $Release, [pscustomobject] $Journal, [string] $RepositoryRoot)

    if ($Release.draft -or -not $Release.prerelease `
            -or [string] $Release.target_commitish -cne [string] $Journal.commit) { return $false }
    $tag = Get-DevTag -RepositoryRoot $RepositoryRoot
    if ($tag.commit -cne $Journal.commit) { return $false }
    $records = [regex]::Matches([string] $Release.body, '(?s)<!-- solstice-dev-record\s*(\{[^\r\n]+\})\s*-->')
    if ($records.Count -ne 1) { return $false }
    try { $record = $records[0].Groups[1].Value | ConvertFrom-Json } catch { return $false }
    if ($record.PSObject.Properties.Name -notcontains 'schema' -or [int] $record.schema -ne 1 `
            -or $record.PSObject.Properties.Name -notcontains 'commit' `
            -or [string] $record.commit -cne [string] $Journal.commit `
            -or $record.PSObject.Properties.Name -notcontains 'installer' -or $null -eq $record.installer) { return $false }
    foreach ($key in @('name', 'assetId', 'size', 'digest')) {
        if ($record.installer.PSObject.Properties.Name -notcontains $key) { return $false }
    }
    $installer = @($Journal.artifacts | Where-Object {
        $_.canonical -ceq 'Solstice-dev-windows-x64-setup.exe'
    }) | Select-Object -First 1
    if ($null -eq $installer -or $null -eq $installer.new `
            -or [string] $record.installer.name -cne $installer.canonical `
            -or [int64] $record.installer.assetId -ne [int64] $installer.new.id `
            -or [int64] $record.installer.size -ne [int64] $installer.new.size `
            -or [string] $record.installer.digest -cne [string] $installer.new.digest) { return $false }
    foreach ($entry in $Journal.artifacts) {
        if ($null -eq $entry.new) { return $false }
        $asset = Get-DevAsset -Release $Release -Name $entry.canonical
        if ($null -eq $asset -or [int64] $asset.id -ne [int64] $entry.new.id `
                -or [int64] $asset.size -ne [int64] $entry.new.size `
                -or [string] $asset.digest -cne [string] $entry.new.digest `
                -or [string] $asset.state -cne 'uploaded') { return $false }
    }
    return $Journal.artifacts.Count -eq 5 `
        -and @($Journal.artifacts.canonical | Select-Object -Unique).Count -eq 5
}

function Set-DevJournal {
    param([int64] $ReleaseId, [string] $Name, [string] $Path, [pscustomobject] $Journal)

    $release = Get-DevReleaseById -ReleaseId $ReleaseId
    $existing = Get-DevAsset -Release $release -Name $Name
    if ($null -eq $existing) {
        $error = $null
        try {
            & gh release upload dev $Path
            if ($LASTEXITCODE -ne 0) { throw 'Cannot upload the dev publication journal.' }
        } catch { $error = $_ }
        $release = Get-DevReleaseById -ReleaseId $ReleaseId
        $existing = Get-DevAsset -Release $release -Name $Name
        if ($null -eq $existing -and $null -ne $error) { throw $error }
    }
    if ($null -eq $existing -or -not (Test-ReleaseAssetMatchesFile -Asset $existing -Path $Path)) {
        throw 'The dev publication journal does not match the local journal.'
    }
    return $Journal
}

function Ensure-DevAsset {
    param([int64] $ReleaseId, [string] $Name, [string] $Canonical, [string] $Path)

    $release = Get-DevReleaseById -ReleaseId $ReleaseId
    $asset = Get-DevAsset -Release $release -Name $Name
    $current = Get-DevAsset -Release $release -Name $Canonical
    if ($null -ne $current -and (Test-ReleaseAssetMatchesFile -Asset $current -Path $Path)) {
        if ($null -ne $asset -and [int64] $asset.id -ne [int64] $current.id) {
            if (-not (Test-ReleaseAssetMatchesFile -Asset $asset -Path $Path)) {
                Remove-UnreferencedReleaseAsset -Release $release -Asset $asset
            }
        }
        return Get-DevAssetIdentity -Asset $current
    }
    if ($null -ne $asset -and -not (Test-ReleaseAssetMatchesFile -Asset $asset -Path $Path)) {
        Remove-UnreferencedReleaseAsset -Release $release -Asset $asset
        $release = Get-DevReleaseById -ReleaseId $ReleaseId
        $asset = Get-DevAsset -Release $release -Name $Name
    }
    if ($null -eq $asset) {
        $uploadError = $null
        try {
            & gh release upload dev $Path
            if ($LASTEXITCODE -ne 0) { throw "Cannot upload '$Name'." }
        } catch { $uploadError = $_ }
        $release = Get-DevReleaseById -ReleaseId $ReleaseId
        $asset = Get-DevAsset -Release $release -Name $Name
        if ($null -eq $asset -and $null -ne $uploadError) { throw $uploadError }
    }
    if ($null -eq $asset -or -not (Test-ReleaseAssetMatchesFile -Asset $asset -Path $Path)) {
        throw "The staged dev asset '$Name' does not match the local file."
    }
    return Get-DevAssetIdentity -Asset $asset
}

function Set-DevRecord {
    param([string] $Path, [pscustomobject] $State)

    $draft = if ($State.draft) { 'true' } else { 'false' }
    $args = @('release', 'edit', 'dev', '--title', $State.title, '--notes-file', $Path)
    if ($State.target) { $args += @('--target', $State.target) }
    if ($State.prerelease) { $args += '--prerelease' } else { $args += '--prerelease=false' }
    $args += "--draft=$draft"
    & gh @args
    if ($LASTEXITCODE -ne 0) { throw 'Cannot update the dev release record.' }
}

function Test-DevRecord {
    param([pscustomobject] $Release, [pscustomobject] $State)

    $current = Get-DevRecord -Release $Release
    return $current.body -ceq $State.body `
        -and $current.target -ceq $State.target `
        -and $current.title -ceq $State.title `
        -and $current.prerelease -eq $State.prerelease `
        -and $current.draft -eq $State.draft
}

function Get-DevRecord {
    param([pscustomobject] $Release)

    $property = {
        param($Name)
        if ($Release.PSObject.Properties.Name -contains $Name) { return $Release.$Name }
        return $null
    }
    return [pscustomobject] @{
        body = [string] (& $property 'body')
        target = [string] (& $property 'target_commitish')
        # GitHub REST returns name; gh release edit uses --title.
        title = [string] (& $property 'name')
        prerelease = [bool] (& $property 'prerelease')
        draft = [bool] (& $property 'draft')
    }
}

function Restore-DevTransaction {
    param([string] $RepositoryRoot, [int64] $ReleaseId, [pscustomobject] $Journal,
        [string] $StageDirectory)

    $release = Get-DevReleaseById -ReleaseId $ReleaseId
    if (-not (Test-DevRecord -Release $release -State $Journal.record)) {
        $path = Join-Path $StageDirectory 'Solstice-dev-release-notes-restore.md'
        Write-DevText -Path $path -Text $Journal.record.body
        $error = $null
        try { Set-DevRecord -Path $path -State $Journal.record } catch { $error = $_ }
        $release = Get-DevReleaseById -ReleaseId $ReleaseId
        if (-not (Test-DevRecord -Release $release -State $Journal.record)) {
            if ($null -ne $error) { throw $error }
            throw 'The previous dev release record was not restored.'
        }
    }
    $tag = Get-DevTag -RepositoryRoot $RepositoryRoot
    if ($tag.ref -cne $Journal.tag.ref) {
        $error = $null
        try { Set-DevTag -RepositoryRoot $RepositoryRoot -Ref $Journal.tag.ref } catch { $error = $_ }
        $tag = Get-DevTag -RepositoryRoot $RepositoryRoot
        if ($tag.ref -cne $Journal.tag.ref) {
            if ($null -ne $error) { throw $error }
            throw 'The previous dev tag was not restored.'
        }
    }
    for ($index = $Journal.artifacts.Count - 1; $index -ge 0; --$index) {
        $entry = $Journal.artifacts[$index]
        $release = Get-DevReleaseById -ReleaseId $ReleaseId
        $current = Get-DevAsset -Release $release -Name $entry.canonical
        $old = $entry.previous
        $new = $entry.new
        if ($null -ne $current -and ($null -eq $old -or [int64] $current.id -ne [int64] $old.id)) {
            if ([int64] $current.id -ne [int64] $new.id) {
                throw "An unexpected dev asset occupies '$($entry.canonical)'."
            }
            Set-DevAssetName -ReleaseId $ReleaseId -Asset $new -Name $entry.staged
        }
        if ($null -ne $old) {
            $release = Get-DevReleaseById -ReleaseId $ReleaseId
            $oldAsset = Get-DevAsset -Release $release -Id $old.id
            if ($null -eq $oldAsset) { throw "The previous dev asset $($old.id) is missing." }
            if ([int64] $oldAsset.size -ne [int64] $old.size `
                    -or [string] $oldAsset.digest -cne [string] $old.digest) {
                throw "The previous dev asset $($old.id) changed."
            }
            Set-DevAssetName -ReleaseId $ReleaseId -Asset $old -Name $entry.canonical
        }
    }
    $release = Get-DevReleaseById -ReleaseId $ReleaseId
    if (-not (Test-DevRecord -Release $release -State $Journal.record)) {
        throw 'The previous dev release record is not consistent.'
    }
    foreach ($entry in $Journal.artifacts) {
        $current = Get-DevAsset -Release $release -Name $entry.canonical
        if ($null -eq $entry.previous) {
            if ($null -ne $current) { throw "Dev asset '$($entry.canonical)' was not removed." }
        } else {
            if ($null -eq $current -or [int64] $current.id -ne [int64] $entry.previous.id) {
                throw "The previous dev asset '$($entry.canonical)' was not restored."
            }
            Assert-DevAssetIdentity -Asset $current -Expected $entry.previous
        }
    }
    $tag = Get-DevTag -RepositoryRoot $RepositoryRoot
    if ($tag.ref -cne $Journal.tag.ref) { throw 'The previous dev tag is not consistent.' }
}

function Remove-DevJournal {
    param([int64] $ReleaseId, [string] $Name, [switch] $Required)

    $release = Get-DevReleaseById -ReleaseId $ReleaseId
    $asset = Get-DevAsset -Release $release -Name $Name
    if ($null -eq $asset) { return }
    $error = $null
    try { & gh api --method DELETE "repos/sabbour/solstice/releases/assets/$($asset.id)"
        if ($LASTEXITCODE -ne 0) { throw 'Cannot remove the dev publication journal.' }
    } catch { $error = $_ }
    $release = Get-DevReleaseById -ReleaseId $ReleaseId
    if ($null -ne (Get-DevAsset -Release $release -Id $asset.id)) {
        if ($Required) {
            if ($null -ne $error) { throw $error }
            throw 'The dev publication journal was not removed.'
        }
        if ($null -ne $error) { Write-Warning $error.Exception.Message }
    }
}

function Invoke-DevBuild {
    param(
        [Parameter(Mandatory)]
        [string] $BuildScript,

        [Parameter(Mandatory)]
        [string] $RepositoryRoot,

        [string] $SignedExecutable
    )

    $hadChannel = Test-Path Env:SOLSTICE_BUILD_CHANNEL
    $oldChannel = $env:SOLSTICE_BUILD_CHANNEL
    $oldStamp = $env:SOLSTICE_SIGNED_DEV_STAMP
    $env:SOLSTICE_BUILD_CHANNEL = 'Dev'
    Push-Location $RepositoryRoot
    try {
        $steps = @('configure', 'build')
        if ($SignedExecutable) {
            $env:SOLSTICE_SIGNED_DEV_STAMP = $SignedExecutable
            $steps = @('test')
        }
        foreach ($step in $steps) {
            & $BuildScript $step -Preset x64-release
            if ($LASTEXITCODE -ne 0) {
                throw "The x64 release $step failed with exit code $LASTEXITCODE."
            }
        }
    } finally {
        Pop-Location
        $env:SOLSTICE_SIGNED_DEV_STAMP = $oldStamp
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
        [pscustomobject] $Release,

        [string] $InstallerName = (Split-Path -Leaf $InstallerPath),

        [switch] $RequireTargetCommit
    )

    $Release = Get-DevReleaseById -ReleaseId ([int64] $Release.id)
    if ($Release.tag_name -cne 'dev' `
            -or ($RequireTargetCommit -and $Release.target_commitish -cne $Commit) `
            -or $Release.prerelease -cne $true) {
        throw 'The uploaded dev release does not match the packaged commit and publication state.'
    }

    $matches = @($Release.assets | Where-Object { $_.name -ceq $InstallerName })
    if ($matches.Count -ne 1) {
        throw "Expected one uploaded dev installer named '$InstallerName'. Found $($matches.Count)."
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
        name = $InstallerName
        assetId = $assetId
        size = [int64] $asset.size
        digest = [string] $asset.digest
        release = $Release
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

    $RepositoryRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path
    $OutputDirectory = Resolve-ReleasePath -RepositoryRoot $RepositoryRoot `
        -Path $OutputDirectory
    Assert-ReleaseOutputDirectory -RepositoryRoot $RepositoryRoot -OutputDirectory $OutputDirectory
    $remoteRefs = @(& git -C $RepositoryRoot ls-remote origin `
        refs/heads/main refs/tags/dev)
    if ($LASTEXITCODE -ne 0) {
        throw 'Cannot read the remote main branch and dev tag.'
    }
    $mainRef = @($remoteRefs | Where-Object { $_ -match '\srefs/heads/main$' })
    if ($mainRef.Count -ne 1 -or ($mainRef[0] -split '\s+')[0] -cne $Commit) {
        throw 'The dev release must use the latest commit on origin/main.'
    }
    $release = Get-DevRelease
    $releaseExists = $null -ne $release
    $initialTag = Get-DevTag -RepositoryRoot $RepositoryRoot

    $notes = Join-Path $OutputDirectory 'Solstice-dev-release-notes.md'
    if (-not $releaseExists) {
        $createError = $null
        try {
            & gh release create dev --target $Commit --prerelease `
                --title 'Solstice dev' --notes-file $notes --draft
            if ($LASTEXITCODE -ne 0) { throw "Cannot prepare the dev release (exit code $LASTEXITCODE)." }
        } catch { $createError = $_ }
        $release = Get-DevRelease
        if ($null -eq $release -and $null -ne $createError) { throw $createError }
        if ($null -eq $release -or -not [bool] $release.draft) {
            throw 'The new dev release is not an accessible draft.'
        }
    }
    $release = Get-DevReleaseById -ReleaseId ([int64] $release.id)
    $releaseId = [int64] $release.id
    $stage = Join-Path $OutputDirectory ('.dev-publication-' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $stage | Out-Null
    try {
    $journalName = "Solstice-dev-transaction-$Commit.json"
    $journalPath = Join-Path $stage $journalName
    foreach ($pending in @(Get-DevJournals -Release $release)) {
        if (-not (Test-DevJournalCommitted -Release $release -Journal $pending.journal -RepositoryRoot $RepositoryRoot)) {
            Restore-DevTransaction -RepositoryRoot $RepositoryRoot -ReleaseId $releaseId `
                -Journal $pending.journal -StageDirectory $stage
        }
        Remove-DevJournal -ReleaseId $releaseId -Name $pending.name -Required
        $release = Get-DevReleaseById -ReleaseId $releaseId
    }

    $canonicalNames = @(
        'Solstice-dev-windows-x64-setup.exe'
        'Solstice-dev-windows-x64-setup.exe.sha256'
        'Solstice-dev-windows-x64.zip'
        'Solstice-dev-windows-x64.zip.sha256'
        'Solstice-dev-source.zip'
    )
    $artifacts = @(
        foreach ($name in $canonicalNames) {
            $staged = $name -replace '(\.exe|\.zip)(\.sha256)?$', "-$Commit`$1`$2"
            $path = Join-Path $OutputDirectory $name
            $stagedPath = Join-Path $stage $staged
            Copy-Item -LiteralPath $path -Destination $stagedPath
            $previous = Get-DevAssetIdentity -Asset (Get-DevAsset -Release $release -Name $name)
            [pscustomobject] @{
                canonical = $name
                staged = $staged
                path = $stagedPath
                previous = $previous
                new = $null
            }
        }
    )
    $installerPath = $artifacts[0].path
    $checksumPath = $artifacts[1].path
    $checksum = Get-Content -Raw -LiteralPath $checksumPath
    if ($checksum.Trim() -cne "$(Get-Sha256File -Path $installerPath)  $($artifacts[0].canonical)") {
        throw 'The packaged dev installer checksum does not identify the signed installer.'
    }
    foreach ($entry in $artifacts) {
        $entry.new = Ensure-DevAsset -ReleaseId $releaseId -Name $entry.staged `
            -Canonical $entry.canonical -Path $entry.path
    }
    $package = Get-Content -Raw -LiteralPath (Join-Path $RepositoryRoot 'package.json') |
        ConvertFrom-Json
    $installer = $artifacts[0].new
    $finalNotes = Add-FinalDevRecord -Notes (Get-Content -Raw -LiteralPath $notes) `
        -Version ([string] $package.version) -Commit $Commit -Installer ([pscustomobject] @{
            name = $artifacts[0].canonical
            assetId = $installer.id
            size = $installer.size
            digest = $installer.digest
        })
    $finalNotesPath = Join-Path $stage 'Solstice-dev-release-notes-final.md'
    Write-DevText -Path $finalNotesPath -Text $finalNotes
    $finalState = [pscustomobject] @{
        body = $finalNotes
        target = $Commit
        title = 'Solstice dev'
        prerelease = $true
        draft = $false
    }
    $release = Get-DevReleaseById -ReleaseId $releaseId
    $tag = if ($releaseExists) { Get-DevTag -RepositoryRoot $RepositoryRoot } else { $initialTag }
    $journal = [pscustomobject] @{
        schema = 1
        release = $releaseId
        commit = $Commit
        tag = $tag
        record = (Get-DevRecord -Release $release)
        artifacts = @($artifacts | ForEach-Object {
            [pscustomobject] @{
                canonical = $_.canonical
                staged = $_.staged
                previous = $_.previous
                new = $_.new
            }
        })
    }
    $ready = (Test-DevRecord -Release $release -State $finalState) `
        -and $tag.commit -ceq $Commit
    foreach ($entry in $artifacts) {
        $current = Get-DevAsset -Release $release -Name $entry.canonical
        if ($null -eq $current -or [int64] $current.id -ne [int64] $entry.new.id `
                -or -not (Test-ReleaseAssetMatchesFile -Asset $current -Path $entry.path)) {
            $ready = $false
        }
    }
    if ($ready) { return }
    $journalText = $journal | ConvertTo-Json -Depth 8 -Compress
    Write-DevText -Path $journalPath -Text $journalText
    Set-DevJournal -ReleaseId $releaseId -Name $journalName -Path $journalPath -Journal $journal | Out-Null
    try {
        foreach ($entry in $artifacts) {
            $release = Get-DevReleaseById -ReleaseId $releaseId
            $current = Get-DevAsset -Release $release -Name $entry.canonical
            if ($null -ne $current -and [int64] $current.id -ne [int64] $entry.new.id) {
                Set-DevAssetName -ReleaseId $releaseId -Asset $current `
                    -Name "$($entry.canonical).previous-$($current.id)"
            }
            if ($null -eq $current -or [int64] $current.id -ne [int64] $entry.new.id) {
                Set-DevAssetName -ReleaseId $releaseId -Asset $entry.new -Name $entry.canonical
            }
        }
        $tag = Get-DevTag -RepositoryRoot $RepositoryRoot
        if ($tag.commit -cne $Commit) {
            $tagError = $null
            try { Set-DevTag -RepositoryRoot $RepositoryRoot -Ref $Commit } catch { $tagError = $_ }
            $tag = Get-DevTag -RepositoryRoot $RepositoryRoot
            if ($tag.commit -cne $Commit) {
                if ($null -ne $tagError) { throw $tagError }
                throw 'The dev tag does not identify the packaged commit.'
            }
        }
        $release = Get-DevReleaseById -ReleaseId $releaseId
        foreach ($entry in $artifacts) {
            $current = Get-DevAsset -Release $release -Name $entry.canonical
            Assert-DevAssetIdentity -Asset $current -Expected $entry.new
            if (-not (Test-ReleaseAssetMatchesFile -Asset $current -Path $entry.path)) {
                throw "The canonical dev asset '$($entry.canonical)' does not match the local file."
            }
        }
        $recordError = $null
        try { Set-DevRecord -Path $finalNotesPath -State $finalState } catch { $recordError = $_ }
        $release = Get-DevReleaseById -ReleaseId $releaseId
        if (-not (Test-DevRecord -Release $release -State $finalState)) {
            if ($null -ne $recordError) { throw $recordError }
            throw 'The final dev release record was not published.'
        }
        $tag = Get-DevTag -RepositoryRoot $RepositoryRoot
        if ($tag.commit -cne $Commit) { throw 'The published dev tag changed.' }
    } catch {
        $failure = $_
        try {
            Restore-DevTransaction -RepositoryRoot $RepositoryRoot -ReleaseId $releaseId `
                -Journal $journal -StageDirectory $stage
        } catch {
            throw "Dev publication failed: $($failure.Exception.Message). Recovery failed: $($_.Exception.Message)"
        }
        Remove-DevJournal -ReleaseId $releaseId -Name $journalName
        throw $failure
    }
    Remove-DevJournal -ReleaseId $releaseId -Name $journalName
    } finally {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    }
}
