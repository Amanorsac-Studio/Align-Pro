@echo off
REM Configure + build AlignPro with MSVC/Ninja. Usage: scripts\build.cmd [Debug|Release] [extra cmake args]
setlocal
set CFG=%1
if "%CFG%"=="" set CFG=Release
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0\.."
cmake -S . -B build\%CFG% -G Ninja -DCMAKE_BUILD_TYPE=%CFG% %2 %3 %4 %5 || exit /b 1
cmake --build build\%CFG% || exit /b 1
endlocal
