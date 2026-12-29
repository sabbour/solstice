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

function Rename-ReleaseAsset {
    param(
        [Parameter(Mandatory)]
        [int64] $AssetId,

        [Parameter(Mandatory)]
        [string] $Name
    )

    $response = & gh api --method PATCH `
        "repos/sabbour/solstice/releases/assets/$AssetId" -f "name=$Name"
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot rename release asset $AssetId to '$Name'."
    }
    $renamed = $response | ConvertFrom-Json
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
    & gh api --method DELETE "repos/sabbour/solstice/releases/assets/$assetId"
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot remove unreferenced release asset $assetId."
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

    $response = & gh api "repos/sabbour/solstice/releases/$ReleaseId"
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot read dev release $ReleaseId (exit code $LASTEXITCODE)."
    }
    return $response | ConvertFrom-Json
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

    $notes = Join-Path $OutputDirectory 'Solstice-dev-release-notes.md'
    $installerPath = Join-Path $OutputDirectory `
        'Solstice-dev-windows-x64-setup.exe'
    $stagedInstallerName = "Solstice-dev-windows-x64-setup-$Commit.exe"
    $stagedInstallerPath = Join-Path $OutputDirectory $stagedInstallerName
    Copy-Item -LiteralPath $installerPath -Destination $stagedInstallerPath -Force
    $stagedChecksumName = "$stagedInstallerName.sha256"
    $stagedChecksumPath = Join-Path $OutputDirectory $stagedChecksumName
    Copy-Item -LiteralPath "$installerPath.sha256" `
        -Destination $stagedChecksumPath -Force
    Set-Content -LiteralPath $stagedChecksumPath `
        -Value "$(Get-Sha256File -Path $stagedInstallerPath)  Solstice-dev-windows-x64-setup.exe" `
        -Encoding ascii
    $artifacts = @(
        'Solstice-dev-windows-x64.zip'
        'Solstice-dev-windows-x64.zip.sha256'
        'Solstice-dev-source.zip'
    ) | ForEach-Object { Join-Path $OutputDirectory $_ }

    if (-not $releaseExists) {
        & gh release create dev --target $Commit --prerelease `
            --title 'Solstice dev' --notes-file $notes --draft
        if ($LASTEXITCODE -ne 0) {
            throw "Cannot prepare the dev release (exit code $LASTEXITCODE)."
        }
        $release = Get-DevRelease
        if ($null -eq $release -or -not [bool] $release.draft) {
            throw 'The new dev release is not an accessible draft.'
        }
    }

    & gh release upload dev @artifacts --clobber
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot upload the dev release assets (exit code $LASTEXITCODE)."
    }

    $canonicalName = 'Solstice-dev-windows-x64-setup.exe'
    $canonicalMatches = @($release.assets |
        Where-Object { $_.name -ceq $canonicalName })
    $canonicalChecksumName = 'Solstice-dev-windows-x64-setup.exe.sha256'
    $canonicalChecksumMatchesBefore = @($release.assets |
        Where-Object { $_.name -ceq $canonicalChecksumName })
    $canonicalChecksumReady = $canonicalChecksumMatchesBefore.Count -eq 1 `
        -and (Test-ReleaseAssetMatchesFile `
            -Asset $canonicalChecksumMatchesBefore[0] `
            -Path $stagedChecksumPath)
    $canonicalReady = $canonicalMatches.Count -eq 1 `
        -and (Test-ReleaseAssetMatchesFile `
            -Asset $canonicalMatches[0] -Path $installerPath)
    $stagedMatches = @($release.assets |
        Where-Object { $_.name -ceq $stagedInstallerName })
    $stagedChecksumMatchesBefore = @($release.assets |
        Where-Object { $_.name -ceq $stagedChecksumName })
    $activeInstallerName = $stagedInstallerName
    if ($canonicalReady) {
        $activeInstallerName = $canonicalName
    } else {
        if ($stagedMatches.Count -eq 0) {
            & gh release upload dev $stagedInstallerPath
            if ($LASTEXITCODE -ne 0) {
                throw "Cannot upload the staged dev installer (exit code $LASTEXITCODE)."
            }
            $release = Get-DevReleaseById -ReleaseId ([int64] $release.id)
        } elseif ($stagedMatches.Count -ne 1) {
            throw "Expected at most one staged dev installer. Found $($stagedMatches.Count)."
        } elseif (-not (Test-ReleaseAssetMatchesFile `
                -Asset $stagedMatches[0] -Path $stagedInstallerPath)) {
            Remove-UnreferencedReleaseAsset `
                -Release $release -Asset $stagedMatches[0]
            & gh release upload dev $stagedInstallerPath
            if ($LASTEXITCODE -ne 0) {
                throw "Cannot replace the invalid staged dev installer (exit code $LASTEXITCODE)."
            }
            $release = Get-DevReleaseById -ReleaseId ([int64] $release.id)
        }
    }
    if (-not $canonicalChecksumReady) {
        if ($stagedChecksumMatchesBefore.Count -eq 0) {
            & gh release upload dev $stagedChecksumPath
            if ($LASTEXITCODE -ne 0) {
                throw "Cannot upload the staged dev installer checksum (exit code $LASTEXITCODE)."
            }
            $release = Get-DevReleaseById -ReleaseId ([int64] $release.id)
        } elseif ($stagedChecksumMatchesBefore.Count -ne 1) {
            throw "Expected at most one staged dev checksum. Found $($stagedChecksumMatchesBefore.Count)."
        } elseif (-not (Test-ReleaseAssetMatchesFile `
                -Asset $stagedChecksumMatchesBefore[0] `
                -Path $stagedChecksumPath)) {
            Remove-UnreferencedReleaseAsset `
                -Release $release -Asset $stagedChecksumMatchesBefore[0]
            & gh release upload dev $stagedChecksumPath
            if ($LASTEXITCODE -ne 0) {
                throw "Cannot replace the invalid staged dev checksum (exit code $LASTEXITCODE)."
            }
            $release = Get-DevReleaseById -ReleaseId ([int64] $release.id)
        }
    }

    $installer = Get-DevInstallerRecord `
        -Commit $Commit `
        -InstallerPath $installerPath `
        -InstallerName $activeInstallerName `
        -Release $release `
        -RequireTargetCommit:$(-not $releaseExists)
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

    $oldCanonicalMatches = @($installer.release.assets |
        Where-Object { $_.name -ceq $canonicalName })
    if ($oldCanonicalMatches.Count -gt 1) {
        throw "Expected at most one current dev installer. Found $($oldCanonicalMatches.Count)."
    }
    $oldCanonical = $oldCanonicalMatches | Select-Object -First 1
    $oldCanonicalChecksumMatches = @($installer.release.assets |
        Where-Object { $_.name -ceq $canonicalChecksumName })
    if ($oldCanonicalChecksumMatches.Count -gt 1) {
        throw "Expected at most one current dev checksum. Found $($oldCanonicalChecksumMatches.Count)."
    }
    $oldCanonicalChecksum = $oldCanonicalChecksumMatches | Select-Object -First 1
    $stagedChecksumMatches = @($installer.release.assets |
        Where-Object {
            if ($canonicalChecksumReady) {
                $_.name -ceq $canonicalChecksumName
            } else {
                $_.name -ceq $stagedChecksumName
            }
        })
    if ($stagedChecksumMatches.Count -ne 1 `
            -or -not (Test-ReleaseAssetMatchesFile `
                -Asset $stagedChecksumMatches[0] -Path $stagedChecksumPath)) {
        throw 'The staged dev installer checksum does not match the local checksum.'
    }
    $stagedChecksum = $stagedChecksumMatches[0]
    $canonicalIsNew = $oldCanonical `
        -and [int64] $oldCanonical.id -eq $installer.assetId
    $canonicalChecksumIsNew = $oldCanonicalChecksum `
        -and [int64] $oldCanonicalChecksum.id -eq [int64] $stagedChecksum.id
    $oldRenamed = $false
    $newRenamed = $false
    $oldChecksumRenamed = $false
    $newChecksumRenamed = $false
    $tagPushed = $false
    try {
        if ($oldCanonical -and -not $canonicalIsNew) {
            Rename-ReleaseAsset `
                -AssetId ([int64] $oldCanonical.id) `
                -Name "$canonicalName.previous-$($oldCanonical.id)"
            $oldRenamed = $true
        }
        if (-not $canonicalIsNew) {
            Rename-ReleaseAsset -AssetId $installer.assetId -Name $canonicalName
            $newRenamed = $true
        }
        if ($oldCanonicalChecksum -and -not $canonicalChecksumIsNew) {
            Rename-ReleaseAsset `
                -AssetId ([int64] $oldCanonicalChecksum.id) `
                -Name "$canonicalChecksumName.previous-$($oldCanonicalChecksum.id)"
            $oldChecksumRenamed = $true
        }
        if (-not $canonicalChecksumIsNew) {
            Rename-ReleaseAsset `
                -AssetId ([int64] $stagedChecksum.id) `
                -Name $canonicalChecksumName
            $newChecksumRenamed = $true
        }

        $canonicalInstaller = [pscustomobject] @{
            name = $canonicalName
            assetId = $installer.assetId
            size = $installer.size
            digest = $installer.digest
        }
        $canonicalNotes = Add-FinalDevRecord `
            -Notes (Get-Content -Raw -LiteralPath $notes) `
            -Version ([string] $package.version) `
            -Commit $Commit `
            -Installer $canonicalInstaller
        Set-Content -LiteralPath $finalNotesPath -Value $canonicalNotes -Encoding utf8
        $devRef = @($remoteRefs | Where-Object { $_ -match '\srefs/tags/dev$' })
        if ($devRef.Count -eq 0 -or ($devRef[0] -split '\s+')[0] -cne $Commit) {
            & git -C $RepositoryRoot push --force origin `
                "${Commit}:refs/tags/dev"
            if ($LASTEXITCODE -ne 0) {
                throw "Cannot update the dev tag (exit code $LASTEXITCODE)."
            }
            $tagPushed = $true
        }

        & gh release edit dev --target $Commit --prerelease `
            --title 'Solstice dev' --notes-file $finalNotesPath --draft=false
        if ($LASTEXITCODE -ne 0) {
            throw "Cannot publish the final dev release record (exit code $LASTEXITCODE)."
        }
    } catch {
        if ($tagPushed -and $devRef.Count -eq 1) {
            & git -C $RepositoryRoot push --force origin `
                "$(($devRef[0] -split '\s+')[0]):refs/tags/dev"
            if ($LASTEXITCODE -ne 0) {
                throw 'Cannot restore the previous dev tag.'
            }
        }
        if ($newChecksumRenamed) {
            Rename-ReleaseAsset `
                -AssetId ([int64] $stagedChecksum.id) `
                -Name $stagedChecksumName
        }
        if ($oldChecksumRenamed) {
            Rename-ReleaseAsset `
                -AssetId ([int64] $oldCanonicalChecksum.id) `
                -Name $canonicalChecksumName
        }
        if ($newRenamed) {
            Rename-ReleaseAsset -AssetId $installer.assetId `
                -Name $stagedInstallerName
        }
        if ($oldRenamed) {
            Rename-ReleaseAsset `
                -AssetId ([int64] $oldCanonical.id) `
                -Name $canonicalName
        }
        throw
    }
}
