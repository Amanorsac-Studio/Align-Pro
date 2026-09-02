@echo off
REM AlignPro uninstaller. Run as Administrator.
setlocal
net session >nul 2>&1
if errorlevel 1 (
    echo Run as Administrator.
    pause
    exit /b 1
)
if exist "%CommonProgramFiles%\VST3\AlignPro.vst3" rmdir /s /q "%CommonProgramFiles%\VST3\AlignPro.vst3"
if exist "%ProgramFiles%\AlignPro" rmdir /s /q "%ProgramFiles%\AlignPro"
echo AlignPro removed. (Presets in %%APPDATA%%\AlignPro were left in place.)
pause
