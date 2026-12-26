param([switch]$VerifyOnly)

# Reverse-engineering tools for the original SNES program: Ghidra with a SNES
# loader/65816 language, its JDK, and Rizin. REA (npm rea-agents) drives them;
# see docs/reverse-engineering.md. Everything stays under tools/re/.
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$toolsRoot = Join-Path $projectRoot 'tools'
$downloadsRoot = Join-Path $toolsRoot 'downloads'
$reRoot = Join-Path $toolsRoot 're'
$tar = Join-Path $env:SystemRoot 'System32/tar.exe'
$snesCommit = '5289e0eba6fa4e108e12c1ebd1efa23f538a7d5e'
$packages = @(
    @{
        Name = 'Ghidra 12.1.4'; File = 'ghidra_12.1.4_PUBLIC_20260921.zip'
        Url = 'https://github.com/NationalSecurityAgency/ghidra/releases/download/Ghidra_12.1.4_build/ghidra_12.1.4_PUBLIC_20260921.zip'
        Sha256 = 'ddac49f903da9d5bac833e5cc79395098b9c33cfd3279be5f31bd00387d2d4db'
        ChecksumSource = 'GitHub release asset digest for NationalSecurityAgency/ghidra Ghidra_12.1.4_build'
        Exe = 'ghidra_12.1.4_PUBLIC/support/analyzeHeadless.bat'
    },
    @{
        Name = 'Eclipse Temurin JDK 21.0.12.1+1 Windows x64'; File = 'OpenJDK21U-jdk_x64_windows_hotspot_21.0.12.1_1.zip'
        Url = 'https://github.com/adoptium/temurin21-binaries/releases/download/jdk-21.0.12.1%2B1/OpenJDK21U-jdk_x64_windows_hotspot_21.0.12.1_1.zip'
        Sha256 = 'f9d6e191ab098c0d416e7d588a24420a8621cd2f4720dab2459b8b7b2d2d8b4e'
        ChecksumSource = 'https://api.adoptium.net/v3/assets/latest/21/hotspot (package checksum)'
        Exe = 'jdk-21.0.12.1+1/bin/javac.exe'
    },
    @{
        Name = 'Rizin 0.9.1 Windows x64 shared'; File = 'rizin-windows-shared64-v0.9.1.zip'
        Url = 'https://github.com/rizinorg/rizin/releases/download/v0.9.1/rizin-windows-shared64-v0.9.1.zip'
        Sha256 = '45ffa004e26653eaee8d262b8e6eeae09402a7d319c1f20a2ba794bd6af1cc28'
        ChecksumSource = 'GitHub release asset digest for rizinorg/rizin v0.9.1'
        Exe = 'rizin-win-installer-clang_cl-64/bin/rizin.exe'
    },
    @{
        Name = 'ghidra-snes 1.3.0 source (SNES loader + 65816:LE:24:snes)'; File = "ghidra-snes-$snesCommit.zip"
        Url = "https://github.com/joshleaves/ghidra-snes/archive/$snesCommit.zip"
        Sha256 = '4d8417d595659c8bf08db27149a4a13f43d4f2f7d5ba0497a4365ed8ce08daa0'
        ChecksumSource = 'Locally recorded SHA256 of the GitHub archive of tag v1.3.0 (commit 5289e0e); upstream publishes no source digest.'
        Exe = "ghidra-snes-$snesCommit/build.gradle"
    }
)

New-Item -ItemType Directory -Force $downloadsRoot, $reRoot | Out-Null
foreach ($package in $packages) {
    $archivePath = Join-Path $downloadsRoot $package.File
    if (-not (Test-Path -LiteralPath $archivePath)) {
        if ($VerifyOnly) { throw "Missing archive: $archivePath. Run setup-re-tools.ps1 first." }
        Write-Host "Downloading $($package.Name)..."
        & curl.exe --location --fail --silent --show-error --retry 3 --output $archivePath $package.Url
        if ($LASTEXITCODE -ne 0) { throw "Download failed: $($package.Name)" }
    }
    $actualHash = (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actualHash -ne $package.Sha256) { throw "SHA256 mismatch for $archivePath. Expected $($package.Sha256); got $actualHash. Remove the named archive and rerun setup." }
    Write-Host "Verified $($package.Name): $actualHash"
    $executablePath = Join-Path $reRoot $package.Exe
    if (-not $VerifyOnly -and -not (Test-Path -LiteralPath $executablePath)) {
        # Reject traversal or absolute paths before extracting a downloaded archive.
        $archiveEntries = @(& $tar -tf $archivePath)
        if ($LASTEXITCODE -ne 0) { throw "Cannot list archive: $archivePath" }
        foreach ($entry in $archiveEntries) {
            if ($entry -match '(^[/\\])|(^[A-Za-z]:)|(^|[/\\])\.\.([/\\]|$)') { throw "Unsafe archive path: $entry" }
        }
        & $tar -xf $archivePath -C $reRoot
        if ($LASTEXITCODE -ne 0) { throw "Extraction failed: $archivePath" }
    }
    if (-not (Test-Path -LiteralPath $executablePath)) { throw "Missing file: $executablePath" }
}

$ghidraHome = Join-Path $reRoot 'ghidra_12.1.4_PUBLIC'
$javaHome = Join-Path $reRoot 'jdk-21.0.12.1+1'
$extensionDir = Join-Path $ghidraHome 'Ghidra/Extensions/ghidra-snes'
if (-not $VerifyOnly -and -not (Test-Path -LiteralPath (Join-Path $extensionDir 'extension.properties'))) {
    # The upstream extension targets Ghidra 12.0.4; Ghidra only loads an extension
    # whose declared version equals its own, so build it against this install.
    $source = Join-Path $reRoot "ghidra-snes-$snesCommit"
    $properties = Join-Path $source 'extension.properties'
    (Get-Content -LiteralPath $properties) -replace '^version=.*$', 'version=12.1.4' | Set-Content -LiteralPath $properties -Encoding ascii
    # Ghidra 12.1 rejects upstream's "MODULE DEPENDENCIES:" block; the name line is all it needs.
    Set-Content -LiteralPath (Join-Path $source 'Module.manifest') -Value 'MODULE NAME: Ghidra-SNES' -Encoding ascii
    $env:JAVA_HOME = $javaHome
    $env:GHIDRA_INSTALL_DIR = $ghidraHome
    $env:GRADLE_USER_HOME = Join-Path $reRoot 'gradle-home'
    Write-Host 'Building ghidra-snes against Ghidra 12.1.4 (Gradle downloads its own pinned distribution)...'
    Push-Location $source
    try {
        & (Join-Path $source 'gradlew.bat') --no-daemon buildExtension
        if ($LASTEXITCODE -ne 0) { throw 'ghidra-snes build failed' }
    } finally { Pop-Location }
    $built = Get-ChildItem -LiteralPath (Join-Path $source 'dist') -Filter '*.zip' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($null -eq $built) { throw 'ghidra-snes build produced no extension archive' }
    $staging = Join-Path $reRoot 'ghidra-snes-dist'
    if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
    New-Item -ItemType Directory -Force $staging | Out-Null
    & $tar -xf $built.FullName -C $staging
    if ($LASTEXITCODE -ne 0) { throw "Extraction failed: $($built.FullName)" }
    $extracted = Get-ChildItem -LiteralPath $staging -Directory | Select-Object -First 1
    Move-Item -LiteralPath $extracted.FullName -Destination $extensionDir
    Remove-Item -LiteralPath $staging -Recurse -Force
}
$languages = Join-Path $extensionDir 'data/languages'
if (-not $VerifyOnly -and -not (Test-Path -LiteralPath (Join-Path $languages '65816.sla'))) {
    # Precompile the language so headless sessions (including REA's) never compile it.
    $env:JAVA_HOME = $javaHome
    & (Join-Path $ghidraHome 'support/sleigh.bat') -a $languages
    if ($LASTEXITCODE -ne 0) { throw '65816 SLEIGH compilation failed' }
}
if (-not (Test-Path -LiteralPath (Join-Path $languages '65816.sla'))) { throw "Missing ghidra-snes extension: $extensionDir" }

$lock = [ordered]@{ schema = 1; packages = $packages }
if (-not $VerifyOnly) { $lock | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $toolsRoot 're-tools-lock.json') -Encoding utf8 }
Write-Host "GHIDRA_INSTALL_DIR: $ghidraHome"
Write-Host "JAVA_HOME:          $javaHome"
Write-Host "Rizin:              $(Join-Path $reRoot 'rizin-win-installer-clang_cl-64/bin/rizin.exe')"
Write-Host 'Setup stays inside tools/re/ and makes no PATH or registry changes.'
