[CmdletBinding(PositionalBinding = $false)]
param(
    [switch]$Import,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Command,
    [string]$Rom
)

# Persistent headless Ghidra project for the original SNES program. -Import
# (re)creates build/ghidra/ChronoTrigger; other calls run tools/ghidra_scripts/CtSnes.java:
#   ghidra-snes.ps1 seed
#   ghidra-snes.ps1 dump C0FF00 1 1 40
#   ghidra-snes.ps1 xrefs 7E0100
#   ghidra-snes.ps1 label C2A000 field_event_dispatch
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$reRoot = Join-Path $projectRoot 'tools/re'
$ghidraHome = Join-Path $reRoot 'ghidra_12.1.4_PUBLIC'
$env:JAVA_HOME = Join-Path $reRoot 'jdk-21.0.12.1+1'
$headless = Join-Path $ghidraHome 'support/analyzeHeadless.bat'
if (-not (Test-Path -LiteralPath $headless)) { throw 'Ghidra is missing. Run scripts/setup-re-tools.ps1 first.' }
$projectDir = Join-Path $projectRoot 'build/ghidra'
$workDir = Join-Path $projectRoot 'build/re'
# analyzeHeadless.bat cannot pass "(USA)" through cmd.exe, so analyze a plainly named copy.
$romCopy = Join-Path $workDir 'ct-usa.sfc'
New-Item -ItemType Directory -Force $projectDir, $workDir | Out-Null
if (-not $Rom) {
    $Rom = & python -c 'import sys; sys.path.insert(0, sys.argv[1]); import roms; print(roms.snes_rom())' (Join-Path $projectRoot 'tools')
    if ($LASTEXITCODE) { throw 'No verified .sfc dump was found.' }
}
$romPath = $Rom
if (-not (Test-Path -LiteralPath $romCopy) -or (Get-FileHash -LiteralPath $romCopy).Hash -ne (Get-FileHash -LiteralPath $romPath).Hash) {
    Copy-Item -LiteralPath $romPath -Destination $romCopy -Force
}
$log = Join-Path $workDir 'ghidra-headless.log'
function Invoke-Headless([string[]]$Arguments) {
    # Windows PowerShell turns redirected native stderr into errors under 'Stop'.
    $ErrorActionPreference = 'Continue'
    & $headless $projectDir ChronoTrigger @Arguments *> $log
    return $LASTEXITCODE
}

if ($Import) {
    if ((Invoke-Headless @('-import', $romCopy, '-loader', 'SnesRomLoader', '-overwrite')) -ne 0) { throw "Ghidra import failed; see $log" }
    if (-not $Command) { $Command = @('seed') }
}
if (-not $Command) { throw 'Give -Import and/or a CtSnes command (seed, dump, xrefs, label).' }
$outFile = Join-Path $workDir 'ghidra-out.txt'
Remove-Item -LiteralPath $outFile -ErrorAction SilentlyContinue
$status = Invoke-Headless (@('-process', 'ct-usa.sfc', '-noanalysis', '-scriptPath', (Join-Path $projectRoot 'tools/ghidra_scripts'),
    '-postScript', 'CtSnes.java', "out=$outFile") + $Command)
if ($status -ne 0 -or -not (Test-Path -LiteralPath $outFile)) { throw "Ghidra script failed; see $log" }
Get-Content -LiteralPath $outFile
