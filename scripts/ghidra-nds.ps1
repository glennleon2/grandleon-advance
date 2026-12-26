[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Image,
    [Parameter(Mandatory = $true)][string]$Base,
    [Parameter(Mandatory = $true)][string[]]$Addresses,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$reRoot = Join-Path $projectRoot 'tools/re'
$javaPath = Join-Path $reRoot 'jdk-21.0.12.1+1/bin/java.exe'
$utilityJar = Join-Path $reRoot 'ghidra_12.1.4_PUBLIC/Ghidra/Framework/Utility/lib/Utility.jar'
$imagePath = (Resolve-Path -LiteralPath $Image).Path
$projectDir = Join-Path $projectRoot 'build/ghidra/nds'
New-Item -ItemType Directory -Force -Path $projectDir | Out-Null
$projectName = [IO.Path]::GetFileNameWithoutExtension($imagePath)
$outputPath = [IO.Path]::GetFullPath((Join-Path $projectRoot $Output))
$logPath = [IO.Path]::ChangeExtension($outputPath, '.log')
$scriptDir = Join-Path $projectRoot 'tools/ghidra_scripts'
$settingsDir = Join-Path $projectDir 'settings'
$cacheDir = Join-Path $projectDir 'cache'
$userDir = Join-Path $projectDir 'userdata'
New-Item -ItemType Directory -Force -Path $settingsDir, $cacheDir, $userDir | Out-Null
$callArgs = @('-Xmx2G', '-Djava.awt.headless=true', '-Djava.system.class.loader=ghidra.GhidraClassLoader', "-Dapplication.settingsdir=$settingsDir",
    "-Dapplication.cachedir=$cacheDir", "-Duser.home=$userDir", '-cp', $utilityJar,
    'ghidra.Ghidra', 'ghidra.app.util.headless.AnalyzeHeadless',
    $projectDir, $projectName, '-import', $imagePath, '-overwrite', '-noanalysis',
    '-loader', 'BinaryLoader', '-loader-baseAddr', $Base, '-processor', 'ARM:LE:32:v5t',
    '-cspec', 'default', '-scriptPath', $scriptDir, '-postScript', 'CtNds.java', $outputPath) + $Addresses
$ErrorActionPreference = 'Continue'
& $javaPath @callArgs *> $logPath
$resultCode = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($resultCode -ne 0 -or -not (Test-Path -LiteralPath $outputPath)) {
    throw "Ghidra inspection failed; see $logPath"
}
Get-Content -LiteralPath $outputPath
