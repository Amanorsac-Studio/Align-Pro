@echo off
REM AlignPro installer (Windows x64). Run as Administrator.
REM Copies the VST3 plugin into the system VST3 folder and the Standalone + CLI into Program Files.
setlocal
set SRC=%~dp0
set VST3DIR=%CommonProgramFiles%\VST3
set APPDIR=%ProgramFiles%\AlignPro

net session >nul 2>&1
if errorlevel 1 (
    echo This installer needs Administrator rights. Right-click install.cmd and choose "Run as administrator".
    pause
    exit /b 1
)

echo Installing AlignPro VST3 to "%VST3DIR%\AlignPro.vst3" ...
if exist "%VST3DIR%\AlignPro.vst3" rmdir /s /q "%VST3DIR%\AlignPro.vst3"
xcopy /e /i /q /y "%SRC%VST3\AlignPro.vst3" "%VST3DIR%\AlignPro.vst3" >nul || goto :fail

echo Installing Standalone app and aligncli to "%APPDIR%" ...
if not exist "%APPDIR%" mkdir "%APPDIR%"
copy /y "%SRC%Standalone\AlignPro.exe" "%APPDIR%\AlignPro.exe" >nul || goto :fail
copy /y "%SRC%CLI\aligncli.exe" "%APPDIR%\aligncli.exe" >nul || goto :fail
copy /y "%SRC%README-INSTALL.txt" "%APPDIR%\README-INSTALL.txt" >nul
copy /y "%SRC%uninstall.cmd" "%APPDIR%\uninstall.cmd" >nul

echo.
echo Done. Rescan plugins in your DAW, then insert "AlignPro" on every mic of a multi-mic source.
echo Standalone app: "%APPDIR%\AlignPro.exe"   CLI: "%APPDIR%\aligncli.exe"
pause
exit /b 0

:fail
echo Installation failed.
pause
exit /b 1
