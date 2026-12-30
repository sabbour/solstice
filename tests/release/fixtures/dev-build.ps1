param(
    [Parameter(Mandatory, Position = 0)]
    [string] $Command,

    [Parameter(Mandatory)]
    [string] $Preset
)

if ($Command -cnotin @('configure', 'build', 'test') -or $Preset -cne 'x64-release') {
    throw "Unexpected dev build call: $Command $Preset"
}
if ($env:SOLSTICE_BUILD_CHANNEL -cne 'Dev') {
    throw "Expected Dev build channel. Found '$env:SOLSTICE_BUILD_CHANNEL'."
}
Add-Content -LiteralPath $env:MOCK_BUILD_CHANNEL_FILE -Value $Command
if ($Command -ceq 'test') {
    Add-Content -LiteralPath $env:MOCK_BUILD_CHANNEL_FILE -Value $env:SOLSTICE_SIGNED_DEV_STAMP
}
if ($env:MOCK_BUILD_FAIL -ceq '1') {
    throw 'fixture build failure'
}
