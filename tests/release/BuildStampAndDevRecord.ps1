param(
    [Parameter(Mandatory)]
    [string] $Executable,

    [Parameter(Mandatory)]
    [ValidateSet('Stable', 'Dev', 'Local')]
    [string] $Channel,

    [Parameter(Mandatory)]
    [string] $PackageJson,

    [Parameter(Mandatory)]
    [string] $SourceDirectory,

    [Parameter(Mandatory)]
    [string] $OutputDirectory
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$package = Get-Content -Raw -LiteralPath $PackageJson | ConvertFrom-Json
$commit = & git -C $SourceDirectory rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $commit -cnotmatch '^[0-9a-f]{40}$') {
    throw 'Cannot read the full Solstice commit.'
}

$assertStamp = Join-Path $SourceDirectory 'tools\release\assert-build-stamp.ps1'
& $assertStamp `
    -Executable $Executable `
    -Channel $Channel `
    -Version ([string] $package.version) `
    -Commit $commit `
    -OutputDirectory $OutputDirectory

$staleChannel = if ($Channel -ceq 'Stable') { 'Dev' } else { 'Stable' }
$staleRejected = $false
try {
    & $assertStamp `
        -Executable $Executable `
        -Channel $staleChannel `
        -Version ([string] $package.version) `
        -Commit $commit `
        -OutputDirectory $OutputDirectory
} catch {
    $staleRejected = $_.Exception.Message -match 'packaged Solstice stamp has channel'
}
if (-not $staleRejected) {
    throw 'A stale executable stamp was not rejected.'
}

. (Join-Path $SourceDirectory 'tools\release\dev-release.ps1')
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$installerPath = Join-Path $OutputDirectory 'Solstice-dev-windows-x64-setup.exe'
[IO.File]::WriteAllText($installerPath, 'mock installer bytes')
$digest = "sha256:$(Get-Sha256File -Path $installerPath)"
$size = (Get-Item -LiteralPath $installerPath).Length
$asset = [ordered] @{
    id = 906588174
    name = 'Solstice-dev-windows-x64-setup.exe'
    url = 'https://api.github.com/repos/sabbour/solstice/releases/assets/906588174'
    size = $size
    digest = $digest
    state = 'uploaded'
}
$release = [ordered] @{
    tag_name = 'dev'
    target_commitish = $commit
    prerelease = $true
    draft = $true
    assets = @($asset)
}

$fixtureDirectory = Join-Path $SourceDirectory 'tests\release\fixtures'
$oldPath = $env:PATH
$oldResponse = $env:MOCK_GH_RELEASE_JSON
$env:PATH = "$fixtureDirectory;$oldPath"
try {
    $env:MOCK_GH_RELEASE_JSON = $release | ConvertTo-Json -Compress -Depth 5
    $installer = Get-DevInstallerRecord -Commit $commit -InstallerPath $installerPath
    $notes = Add-FinalDevRecord `
        -Notes 'Rolling development build from main.' `
        -Version ([string] $package.version) `
        -Commit $commit `
        -Installer $installer
    if ($notes -notmatch '"assetId":906588174' `
            -or $notes -notmatch "`"digest`":`"$([regex]::Escape($digest))`"") {
        throw 'The final dev record is not bound to the uploaded installer.'
    }

    $badCases = @(
        @{
            name = 'old target'
            release = [ordered] @{
                tag_name = 'dev'
                target_commitish = 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'
                prerelease = $true
                draft = $true
                assets = @($asset)
            }
        }
        @{
            name = 'mixed duplicate assets'
            release = [ordered] @{
                tag_name = 'dev'
                target_commitish = $commit
                prerelease = $true
                draft = $true
                assets = @($asset, $asset)
            }
        }
        @{
            name = 'old digest'
            release = [ordered] @{
                tag_name = 'dev'
                target_commitish = $commit
                prerelease = $true
                draft = $true
                assets = @([ordered] @{
                    id = $asset.id
                    name = $asset.name
                    url = $asset.url
                    size = $asset.size
                    digest = 'sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'
                    state = 'uploaded'
                })
            }
        }
    )
    foreach ($case in $badCases) {
        $env:MOCK_GH_RELEASE_JSON = $case.release | ConvertTo-Json -Compress -Depth 5
        $rejected = $false
        try {
            Get-DevInstallerRecord -Commit $commit -InstallerPath $installerPath | Out-Null
        } catch {
            $rejected = $true
        }
        if (-not $rejected) {
            throw "The dev metadata fixture '$($case.name)' was not rejected."
        }
    }
} finally {
    $env:PATH = $oldPath
    if ($null -eq $oldResponse) {
        Remove-Item Env:MOCK_GH_RELEASE_JSON -ErrorAction SilentlyContinue
    } else {
        $env:MOCK_GH_RELEASE_JSON = $oldResponse
    }
}
