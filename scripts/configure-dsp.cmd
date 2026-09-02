@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0\.."
cmake -S . -B build\dsp -G Ninja -DCMAKE_BUILD_TYPE=Release -DALIGNPRO_BUILD_PLUGIN=OFF && cmake --build build\dsp
