param(
    [Parameter(Mandatory, Position = 0)]
    [string] $Command,

    [Parameter(Mandatory)]
    [string] $Preset
)

if ($Command -cne 'all' -or $Preset -cne 'x64-release') {
    throw "Unexpected dev build call: $Command $Preset"
}
if ($env:SOLSTICE_BUILD_CHANNEL -cne 'Dev') {
    throw "Expected Dev build channel. Found '$env:SOLSTICE_BUILD_CHANNEL'."
}
Set-Content -LiteralPath $env:MOCK_BUILD_CHANNEL_FILE `
    -Value $env:SOLSTICE_BUILD_CHANNEL
if ($env:MOCK_BUILD_FAIL -ceq '1') {
    throw 'fixture build failure'
}
