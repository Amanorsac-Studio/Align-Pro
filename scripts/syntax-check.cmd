@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0\.."
if not exist build\syntax mkdir build\syntax
for %%f in (%*) do cl /nologo /std:c++17 /W4 /EHsc /permissive- /D_USE_MATH_DEFINES /DNOMINMAX /Idsp\include /Itools\aligncli /Itests /Zs %%f
