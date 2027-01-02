param(
    [Parameter(Mandatory)][ValidateSet('Stage','Verify','Publish')][string] $Action,
    [Parameter(Mandatory)][string] $Channel,
    [string] $Directory = 'release'
)

. (Join-Path $PSScriptRoot 'promotion.ps1')
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Directory = (Resolve-Path -LiteralPath $Directory).Path
$version = (Get-Content -LiteralPath (Join-Path $root 'package.json') -Raw | ConvertFrom-Json).version
$commit = & git -C $root rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $commit -cne $env:GITHUB_SHA) { throw 'Wrong release checkout.' }
$manifest = New-ReleaseManifest $Directory $Channel $env:SOLSTICE_SIGNING $version $commit $env:GITHUB_RUN_ID
$path = Join-Path $Directory 'manifest.json'
if ($Action -eq 'Stage') {
    Write-DevText -Path $path -Text $manifest
    "manifest=$(Get-Sha256File $path)" | Out-File -FilePath $env:GITHUB_OUTPUT -Append -Encoding utf8
} elseif ((Get-Sha256File $path) -cne $env:EXPECTED_MANIFEST -or [IO.File]::ReadAllText($path) -cne $manifest) {
    throw 'The release manifest or tested bytes changed.'
}
$expected = @((ConvertFrom-Json $manifest).files.name) + 'manifest.json'
$actual = @(Get-ChildItem -LiteralPath $Directory -Force)
if (($actual | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }) -or
        (Compare-Object $expected $actual.Name -CaseSensitive)) {
    throw 'Unexpected Windows release files.'
}
if ($Action -ne 'Publish') { return }
Assert-PublishEvent $Channel $version
if ($Channel -ceq 'Dev') {
    Publish-DevRelease -RepositoryRoot $root -OutputDirectory $Directory -Commit $commit
} else {
    & git -C $root fetch origin main
    if ($LASTEXITCODE -ne 0) { throw 'Cannot read main.' }
    & git -C $root merge-base --is-ancestor $commit FETCH_HEAD
    if ($LASTEXITCODE -ne 0) { throw 'The release commit is not on main.' }
    Publish-StableRelease $root $Directory "v$version" $commit
}
