[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string[]] $Path,

    [string] $AzureEndpoint = 'https://eus.codesigning.azure.net/',

    [string] $AzureCodeSigningAccountName = 'asabbour-codesigning',

    [string] $AzureCertificateProfileName = 'followcursor-cert',

    [string] $DlibPath = '',

    [switch] $VerifyOnly
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Find-WindowsSdkSignTool {
    $roots = @(
        ${env:ProgramFiles(x86)},
        $env:ProgramFiles
    ) | Where-Object { $_ } | ForEach-Object { Join-Path $_ 'Windows Kits\10\bin' }

    $sdks = foreach ($root in $roots) {
        if (-not (Test-Path -LiteralPath $root -PathType Container)) {
            continue
        }
        foreach ($dir in Get-ChildItem -LiteralPath $root -Directory) {
            $version = $null
            if ([version]::TryParse($dir.Name, [ref] $version)) {
                [pscustomobject]@{ Version = $version; Path = $dir.FullName }
            }
        }
    }

    foreach ($sdk in @($sdks | Sort-Object Version -Descending)) {
        $tool = Join-Path $sdk.Path 'x64\SignTool.exe'
        if (Test-Path -LiteralPath $tool -PathType Leaf) {
            return $tool
        }
    }

    throw 'SignTool.exe (x64) was not found in the Windows SDK.'
}

function Resolve-TrustedSigningDlib([string] $ExplicitPath, [string] $WorkDirectory) {
    if ($ExplicitPath) {
        if (-not (Test-Path -LiteralPath $ExplicitPath -PathType Leaf)) {
            throw "Trusted Signing client was not found: $ExplicitPath"
        }
        return (Resolve-Path -LiteralPath $ExplicitPath).Path
    }

    if (-not (Get-Command dotnet -CommandType Application -ErrorAction SilentlyContinue)) {
        throw 'The .NET SDK was not found on PATH. Install it or pass -DlibPath.'
    }

    $output = @(& dotnet nuget locals global-packages --list 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to locate the NuGet global-packages folder: $($output -join ' ')"
    }
    $packagesRoot = $null
    foreach ($line in $output) {
        if ($line -match '^\s*global-packages:\s*(.+?)\s*$') {
            $packagesRoot = $Matches[1].TrimEnd('\', '/')
            break
        }
    }
    if (-not $packagesRoot) {
        throw 'Could not parse the NuGet global-packages folder.'
    }

    $packageDir = Join-Path $packagesRoot 'microsoft.trusted.signing.client'
    if (Test-Path -LiteralPath $packageDir -PathType Container) {
        $candidates = foreach ($dir in Get-ChildItem -LiteralPath $packageDir -Directory) {
            $version = $null
            if (-not [version]::TryParse($dir.Name, [ref] $version)) {
                continue
            }
            $dlib = Join-Path $dir.FullName 'bin\x64\Azure.CodeSigning.Dlib.dll'
            if (Test-Path -LiteralPath $dlib -PathType Leaf) {
                [pscustomobject]@{ Version = $version; Path = $dlib }
            }
        }
        $selected = @($candidates | Sort-Object Version -Descending | Select-Object -First 1)
        if ($selected.Count -gt 0) {
            return $selected[0].Path
        }
    }

    # Restore the package into a throwaway project when the NuGet cache does not have it yet.
    $restoreDir = Join-Path $WorkDirectory 'signing-client'
    & dotnet new classlib --output $restoreDir --force | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw 'Could not create the Trusted Signing restore project.'
    }
    & dotnet add (Join-Path $restoreDir 'signing-client.csproj') package Microsoft.Trusted.Signing.Client | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw 'Failed to restore Microsoft.Trusted.Signing.Client.'
    }

    $assets = Get-Content -LiteralPath (Join-Path $restoreDir 'obj\project.assets.json') -Raw | ConvertFrom-Json -AsHashtable
    $library = @($assets['libraries'].Keys | Where-Object { $_ -like 'Microsoft.Trusted.Signing.Client/*' })
    if ($library.Count -ne 1) {
        throw 'The restore did not resolve Microsoft.Trusted.Signing.Client.'
    }
    $relative = $assets['libraries'][$library[0]]['path']
    foreach ($folder in $assets['packageFolders'].Keys) {
        $dlib = Join-Path (Join-Path $folder $relative) 'bin\x64\Azure.CodeSigning.Dlib.dll'
        if (Test-Path -LiteralPath $dlib -PathType Leaf) {
            return $dlib
        }
    }

    throw 'Restored Microsoft.Trusted.Signing.Client has no x64 Azure.CodeSigning.Dlib.dll.'
}

$resolvedTargets = foreach ($item in $Path) {
    if (-not (Test-Path -LiteralPath $item -PathType Leaf)) {
        throw "File to sign was not found: $item"
    }
    (Resolve-Path -LiteralPath $item).Path
}

function Assert-Signature {
    param(
        [Parameter(Mandatory)]
        [string] $SignTool,

        [Parameter(Mandatory)]
        [string] $Target
    )

    $output = @(& $SignTool verify /pa /v /tw $Target 2>&1)
    $exitCode = $LASTEXITCODE
    $text = $output -join "`n"
    if ($exitCode -ne 0 `
            -or $text -notmatch 'Successfully verified:' `
            -or $text -notmatch 'Number of warnings:\s*0') {
        throw "SignTool verification failed for $Target."
    }
}

if ($VerifyOnly) {
    $signTool = Find-WindowsSdkSignTool
    foreach ($target in $resolvedTargets) {
        Assert-Signature -SignTool $signTool -Target $target
    }
    return
}

if (-not (Get-Command az -ErrorAction SilentlyContinue)) {
    throw "Azure CLI was not found. Install it and run 'az login'."
}
& az account show -o none
if ($LASTEXITCODE -ne 0) {
    throw "Azure CLI is not authenticated. Run 'az login'."
}

$workDir = Join-Path $env:TEMP "solstice-sign-$PID"
Remove-Item -LiteralPath $workDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $workDir | Out-Null

try {
    $signTool = Find-WindowsSdkSignTool
    $dlib = Resolve-TrustedSigningDlib -ExplicitPath $DlibPath -WorkDirectory $workDir
    $metadataPath = Join-Path $workDir 'metadata.json'
    $metadataJson = @{
        Endpoint = $AzureEndpoint
        CodeSigningAccountName = $AzureCodeSigningAccountName
        CertificateProfileName = $AzureCertificateProfileName
    } | ConvertTo-Json
    # Write UTF-8 without BOM because Azure.CodeSigning.Dlib.dll rejects a BOM.
    [IO.File]::WriteAllText($metadataPath, $metadataJson, [Text.UTF8Encoding]::new($false))

    foreach ($target in $resolvedTargets) {
        & $signTool sign /v /fd SHA256 /tr 'http://timestamp.acs.microsoft.com' /td SHA256 `
            /dlib $dlib /dmdf $metadataPath $target
        if ($LASTEXITCODE -ne 0) {
            throw "Azure Trusted Signing failed for $target."
        }
        Assert-Signature -SignTool $signTool -Target $target
    }
} finally {
    Remove-Item -LiteralPath $workDir -Recurse -Force -ErrorAction SilentlyContinue
}
