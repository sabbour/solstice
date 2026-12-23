[CmdletBinding()]
param(
    [Parameter(Mandatory, Position = 0)]
    [ValidateSet('configure', 'build', 'test', 'all')]
    [string] $Command,

    [ValidateSet('x64-debug', 'x64-release', 'arm64-release')]
    [string] $Preset = 'x64-debug',

    [string[]] $ConfigureArgs = @()
)

$ErrorActionPreference = 'Stop'
if ($Command -ne 'configure' -and $ConfigureArgs.Count -gt 0) {
    throw 'ConfigureArgs can only be used with the configure command.'
}

$root = Split-Path -Parent $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
    throw 'vswhere.exe was not found. Install Visual Studio 2022 Build Tools.'
}

$component = if ($Preset -eq 'arm64-release') { 'Microsoft.VisualStudio.Component.VC.Tools.ARM64' } else { 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64' }
$vs = & $vswhere -latest -products '*' -requires $component -property installationPath
if (-not $vs) {
    throw "Visual Studio 2022 Build Tools with the MSVC $Preset C++ toolset was not found."
}

$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$vcargs = ''
if ($Preset -eq 'arm64-release') {
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvarsall.bat'
    $vcargs = 'arm64'
} elseif ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') {
    # ARM64 Windows uses the cross compiler script that produces x64 VST3 host tools.
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvarsarm64_amd64.bat'
}
if (-not (Test-Path $vcvars)) {
    throw "Visual Studio environment script was not found: $vcvars"
}

$cmakeRoot = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake'
$cmake = Join-Path $cmakeRoot 'CMake\bin\cmake.exe'
$ctest = Join-Path $cmakeRoot 'CMake\bin\ctest.exe'
$cmakeBin = Join-Path $cmakeRoot 'CMake\bin'
$ninja = Join-Path $cmakeRoot 'Ninja'
$vsInstaller = Split-Path -Parent $vswhere

function Invoke-SolsticeCommand([string] $Action) {
    if ($Action -eq 'test') {
        & python (Join-Path $root 'tools\repo\check_headless_tests.py')
        if ($LASTEXITCODE -ne 0) {
            throw 'The headless test check failed.'
        }
    }
    $tool = if ($Action -eq 'test') { $ctest } else { $cmake }
    $verb = switch ($Action) {
        'configure' { '--preset' }
        'build' { '--build --preset' }
        'test' { '--preset' }
    }
    # Configure, build, and test run in one cmd process so the VC environment persists.
    $shellCommand = "set `"PATH=$vsInstaller;$cmakeBin;$ninja;%PATH%`" && call `"$vcvars`" $vcargs >nul && `"$tool`" $verb `"$Preset`""
    if ($Action -eq 'configure' -and $ConfigureArgs.Count -gt 0) {
        $quotedArgs = $ConfigureArgs | ForEach-Object { "`"$_`"" }
        $shellCommand += ' ' + ($quotedArgs -join ' ')
    }
    Push-Location $root
    try {
        & $env:ComSpec /d /c $shellCommand
        if ($LASTEXITCODE -ne 0) {
            throw "$Action failed with exit code $LASTEXITCODE."
        }
    } finally {
        Pop-Location
    }
}

$actions = if ($Command -eq 'all') { @('configure', 'build', 'test') } else { @($Command) }
$actions | ForEach-Object { Invoke-SolsticeCommand $_ }
