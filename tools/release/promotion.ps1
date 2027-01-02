. (Join-Path $PSScriptRoot 'dev-release.ps1')

function New-ReleaseManifest([string] $Directory, [string] $Channel, [string] $Signing,
        [string] $Version, [string] $Commit, [string] $RunId) {
    if ($Channel -cnotin 'Dev','Stable' -or $Signing -cne 'unsigned' `
            -or $Commit -cnotmatch '^[a-f0-9]{40}$' -or $RunId -cnotmatch '^[1-9][0-9]*$' `
            -or $Version -cnotmatch '^[0-9]+\.[0-9]+\.[0-9]+$') {
        throw 'Invalid Windows release identity or unsupported signing policy.'
    }
    $label = if ($Channel -ceq 'Dev') { 'dev' } else { $Version }
    $names = @(Get-ReleaseNames $label) + "Solstice-$label-release-notes.md"
    $files = foreach ($name in $names) {
        $path = Join-Path $Directory $name
        $item = Get-Item -LiteralPath $path
        if ($item.PSIsContainer -or $item.Length -le 0 -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Invalid release file: $name"
        }
        $hash = Get-Sha256File $path
        if ($Channel -ceq 'Stable' -and $name -cmatch 'windows-x64(-setup\.exe|\.zip)$' `
                -and [IO.File]::ReadAllText("$path.sha256").Trim() -cne "$hash  $name") {
            throw "Wrong checksum for $name."
        }
        [ordered] @{ name = $name; size = $item.Length; sha256 = $hash }
    }
    $notes = [IO.File]::ReadAllText((Join-Path $Directory $names[-1]))
    if (-not $notes.StartsWith('**Unsigned Windows build.**') -or $notes.Contains('<!-- solstice-dev-record') `
            -or ($Channel -ceq 'Dev' -and -not $notes.Contains("Commit: $Commit"))) {
        throw 'Release notes do not match the unsigned build.'
    }
    [ordered] @{
        schema = 1; run = $RunId; commit = $Commit; channel = $Channel
        version = $Version; signing = $Signing; files = $files
    } | ConvertTo-Json -Depth 4 -Compress
}

function Assert-PublishEvent([string] $Channel, [string] $Version) {
    $ref = if ($Channel -ceq 'Dev') { 'refs/heads/main' } else { "refs/tags/v$Version" }
    if ($env:GITHUB_REPOSITORY -cne 'sabbour/solstice' -or $env:GITHUB_EVENT_NAME -cne 'push' `
            -or $env:GITHUB_REF -cne $ref -or $env:SOLSTICE_WINDOWS_PUBLISH -cne 'enabled' `
            -or $env:SOLSTICE_SIGNING -cne 'unsigned' -or $Channel -cnotin 'Dev','Stable') {
        throw 'Not an authorized Windows publication.'
    }
}

function Get-TaggedReleases([string] $Tag) {
    Get-ReleasePages 'releases' | Where-Object { $_.tag_name -ceq $Tag }
}

function Publish-StableRelease([string] $RepositoryRoot, [string] $OutputDirectory,
        [string] $ReleaseTag, [string] $Commit) {
    $version = & (Join-Path $PSScriptRoot 'validate.ps1') -ReleaseTag $ReleaseTag -RepositoryRoot $RepositoryRoot
    $notesPath = Join-Path $OutputDirectory "Solstice-$version-release-notes.md"
    $artifacts = @(Get-ReleaseNames $version | ForEach-Object { Join-Path $OutputDirectory $_ })
    Assert-RemoteTagCommit $RepositoryRoot $ReleaseTag $Commit
    if (@(Get-TaggedReleases $ReleaseTag).Count) { throw "Release $ReleaseTag already exists. Inspect the release or draft." }
    & gh release create $ReleaseTag --repo sabbour/solstice --verify-tag `
        --title "Solstice $version" --notes-file $notesPath --draft
    if ($LASTEXITCODE -ne 0) { throw 'Cannot create the draft stable release.' }
    $draft = @(Get-TaggedReleases $ReleaseTag)
    if ($draft.Count -ne 1 -or -not $draft[0].draft) { throw 'Expected one stable draft.' }
    $id = [int64] $draft[0].id
    & gh release upload $ReleaseTag @artifacts --repo sabbour/solstice
    if ($LASTEXITCODE -ne 0) { throw 'Cannot upload the stable release assets.' }
    $release = @(Get-TaggedReleases $ReleaseTag)
    if ($release.Count -ne 1 -or $release[0].id -ne $id -or -not $release[0].draft `
            -or $release[0].prerelease -or $release[0].assets.Count -ne 5 `
            -or $release[0].body.Trim() -cne [IO.File]::ReadAllText($notesPath).Trim()) {
        throw 'The stable draft changed or has an incomplete asset set.'
    }
    foreach ($path in $artifacts) {
        $asset = Get-DevAsset -Release $release[0] -Name (Split-Path -Leaf $path)
        if ($null -eq $asset -or -not (Test-ReleaseAssetMatchesFile $asset $path)) {
            throw "Stable draft asset mismatch: $path"
        }
    }
    Assert-RemoteTagCommit $RepositoryRoot $ReleaseTag $Commit
    & gh api --method PATCH "repos/sabbour/solstice/releases/$id" -F draft=false --silent
    if ($LASTEXITCODE -ne 0) { throw 'Cannot publish the stable draft.' }
}
