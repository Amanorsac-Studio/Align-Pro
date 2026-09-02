@echo off
REM Run all CTest tests. Usage: scripts\test.cmd [Debug|Release]
setlocal
set CFG=%1
if "%CFG%"=="" set CFG=Release
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0\..\build\%CFG%"
ctest --output-on-failure
endlocal
