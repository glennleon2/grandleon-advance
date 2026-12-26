@echo off
setlocal
set "CTA_ROM=%~dp0build\Grandleon Advance (USA).gba"
set "CTA_EMULATOR=%~dp0tools\mGBA-0.10.5-win64\mGBA.exe"
if not exist "%CTA_ROM%" (
    echo Build the cartridge with python tools\build.py first.
    pause
    exit /b 1
)
if not exist "%CTA_EMULATOR%" (
    echo Run python tools\setup_toolchain.py first.
    pause
    exit /b 1
)
pushd "%~dp0tools\mGBA-0.10.5-win64"
start "" "%CTA_EMULATOR%" "%CTA_ROM%"
popd

