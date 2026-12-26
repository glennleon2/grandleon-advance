param(
    [string]$Rom = 'build/Grandleon Advance (USA).gba',
    [Alias('Debug')][switch]$Gdb,
    [switch]$Headless,
    [switch]$Wait
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
if (-not [System.IO.Path]::IsPathRooted($Rom)) { $Rom = Join-Path $projectRoot $Rom }
$romPath = (Resolve-Path -LiteralPath $Rom).Path
$emulatorRoot = Join-Path $projectRoot 'tools/mGBA-0.10.5-win64'
$emulatorPath = Join-Path $emulatorRoot 'mGBA.exe'
if (-not (Test-Path -LiteralPath $emulatorPath)) { throw 'Run python tools/setup_toolchain.py to download the portable emulator.' }
if ($Headless -and -not $Gdb) { throw '-Headless requires -Gdb so the hidden emulator can be controlled through its debugger.' }

$emulatorArguments = @()
if ($Gdb) { $emulatorArguments += @('-g', '-C', 'videoRenderer=0') }
$emulatorArguments += ('"' + $romPath + '"')
$startOptions = @{ FilePath = $emulatorPath; ArgumentList = $emulatorArguments; WorkingDirectory = $emulatorRoot; PassThru = $true }
if ($Headless) { $startOptions.WindowStyle = 'Hidden' }
$emulatorProcess = Start-Process @startOptions
Write-Host "Started mGBA PID $($emulatorProcess.Id): $romPath"
if ($Gdb) { Write-Host 'GDB remote endpoint: 127.0.0.1:2345 (starts paused).' }
if ($Wait) { $emulatorProcess.WaitForExit(); exit $emulatorProcess.ExitCode }
