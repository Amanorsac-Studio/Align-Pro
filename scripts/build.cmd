@echo off
REM Configure + build AlignPro with MSVC/Ninja. Usage: scripts\build.cmd [Debug|Release] [-DOPTION=VALUE ...]
setlocal EnableDelayedExpansion
set ROOT=%~dp0..
set CFG=%~1
if "%CFG%"=="" set CFG=Release
set EXTRA=
:loop
shift /1
if "%~1"=="" goto done
set EXTRA=!EXTRA! "%~1"
goto loop
:done
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%ROOT%"
cmake -S . -B build\%CFG% -G Ninja -DCMAKE_BUILD_TYPE=%CFG% !EXTRA! || exit /b 1
cmake --build build\%CFG% || exit /b 1
endlocal
