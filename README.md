# AlignPro

[![Build](https://github.com/Amanorsac-Studio/Align-Pro/actions/workflows/build.yml/badge.svg)](https://github.com/Amanorsac-Studio/Align-Pro/actions/workflows/build.yml)

An [Amanorsac Studio](https://amanorsac.studio) product. Multi-microphone time and phase
alignment plug-in (JUCE 9, C++17). Feature target: parity with Sound Radix Auto-Align 2, then win
on correction-amount control, latency, and metering.

This repository holds proprietary source for a commercial product; it is public so GitHub Actions
can build and sign it without a private-repo Actions allowance (macOS runners are billed
~6-10x a Linux runner's rate). No license is granted to use, copy, or redistribute this code.

- Spec: [docs/TECHNICAL_SPEC.md](docs/TECHNICAL_SPEC.md)
- Research: [docs/RESEARCH_REPORT.md](docs/RESEARCH_REPORT.md)
- Locked decisions and layout: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- UI brief: [docs/UI_BRIEF.md](docs/UI_BRIEF.md)
- Stability hazards and stress tooling: [docs/STABILITY.md](docs/STABILITY.md)

## Build

### Windows (Visual Studio 2026 + Ninja)

```bat
scripts\build.cmd Release
scripts\test.cmd Release
```

Outputs: `build\Release\plugin\AlignPro_artefacts\Release\VST3\AlignPro.vst3` and
`...\Standalone\AlignPro.exe`; `build\Release\tools\aligncli\aligncli.exe`.

### macOS (Xcode generator)

```bash
cmake -S . -B build -G Xcode -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
    -DALIGNPRO_JUCE_DIR=/path/to/JUCE -DALIGNPRO_BUILD_TOOLS=OFF
cmake --build build --config Release --target AlignPro_VST3 AlignPro_AU AlignPro_Standalone
```

Signing/notarisation follows `Amanorsac Studio/Security/05_AMANORSAC_MACOS_SIGNING_STANDARD.md`
and runs automatically in CI (`.github/workflows/build.yml`) for tagged releases and manual runs;
local builds are unsigned unless you import the Developer ID certificates yourself.

### CMake options (either platform)

`-DALIGNPRO_BUILD_PLUGIN=OFF` (DSP + tests only), `-DALIGNPRO_JUCE_DIR=<path>` (a JUCE 8/9
checkout; CI fetches JUCE 9.0.0 fresh rather than vendoring it), `-DALIGNPRO_ARA_SDK_DIR=<path>`
(enables ARA2; CI fetches Celemony/ARA_SDK 2.3.0 and always builds with it, a wrong path is a configure error), `-DALIGNPRO_BUILD_TOOLS=OFF` (skip the dev console tools:
`aligncli`, `benchengine`, and, on the plugin build, `vst3check` / `sessionbus_test`).

## Licensing

Activation uses the company-wide Amanorsac Studio license service
(`Amanorsac Studio/Security/AmanorsacLicenseIntegrationStandard.md`); see
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) section D7 for how it's wired into this product.
