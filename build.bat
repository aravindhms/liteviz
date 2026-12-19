@echo off
setlocal
cd /d "%~dp0"
windres src\resources.rc -O coff -o src\resources.res
if errorlevel 1 (
    echo Resource compile failed!
    exit /b 1
)
g++ -std=c++17 -O2 -s -Wall -Wextra -municode -mwindows -static ^
    src\main.cpp src\audio.cpp src\resources.res ^
    -o liteviz.exe ^
    -luser32 -lgdi32 -ld3d11 -ldxgi -ld3dcompiler -lole32 -luuid -ldwmapi -lwinmm -lshell32
if errorlevel 1 (
    echo Build failed!
    exit /b 1
)
echo Build succeeded: liteviz.exe
for %%I in (liteviz.exe) do echo Size: %%~zI bytes
