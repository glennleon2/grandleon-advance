# Builds the cartridge with tools/build.py; run "build.ps1 -Help" for its options.
#   build.ps1               the game, with the developer menu
#   build.ps1 -NoDebugMenu  the game without it
#   build.ps1 -Tests        the unit test cartridges
[CmdletBinding()]
param(
    [switch]$Tests,
    [switch]$NoDebugMenu,
    [switch]$PadRom,
    [switch]$Help,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Other
)
$options = @()
if ($Tests) { $options += '--tests' }
if ($NoDebugMenu) { $options += '--no-debug-menu' }
if ($PadRom) { $options += '--pad' }
if ($Help) { $options += '--help' }
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    python tools/build.py @options @Other
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
} finally {
    Pop-Location
}
