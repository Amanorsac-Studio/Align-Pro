# Packages the Release build into dist\AlignPro-<version>-win64.zip
# Usage: powershell -ExecutionPolicy Bypass -File scripts\package.ps1 [-BuildDir build\Release]
param([string]$BuildDir = "build\Release")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$version = (Select-String -Path CMakeLists.txt -Pattern 'project\(AlignPro VERSION ([0-9.]+)').Matches[0].Groups[1].Value
$art = Join-Path $BuildDir "plugin\AlignPro_artefacts\Release"
$name = "AlignPro-$version-win64"
$stage = Join-Path "dist" $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force "$stage\VST3", "$stage\Standalone", "$stage\CLI" | Out-Null
Copy-Item -Recurse "$art\VST3\AlignPro.vst3" "$stage\VST3\AlignPro.vst3"
Copy-Item "$art\Standalone\AlignPro.exe" "$stage\Standalone\AlignPro.exe"
# aligncli is a plain add_executable (not JUCE-wrapped like the plugin's own _artefacts folder
# above, which always inserts a literal "Release" subfolder regardless of generator). A bare
# CMake target's output path depends on the generator: no per-config subfolder for a single-config
# one (Ninja, what scripts\build.cmd uses locally), but a $(Configuration)\ subfolder for a
# multi-config one (the plain "cmake -B build -A x64" the CI workflow uses, no -G Ninja - see
# .github/workflows/build.yml's Configure step comment on why). Search rather than hardcode either.
$aligncli = Get-ChildItem -Path (Join-Path $BuildDir "tools\aligncli") -Filter "aligncli.exe" -Recurse -ErrorAction Stop | Select-Object -First 1
if (-not $aligncli) { throw "aligncli.exe not found under $BuildDir\tools\aligncli" }
Copy-Item $aligncli.FullName "$stage\CLI\aligncli.exe"
Copy-Item installer\install.cmd, installer\uninstall.cmd, installer\README-INSTALL.txt $stage
$zip = "dist\$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path "$stage\*" -DestinationPath $zip
Write-Host "Packaged $zip ($([math]::Round((Get-Item $zip).Length / 1MB, 1)) MB)"
