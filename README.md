# AlignPro

Multi-microphone time and phase alignment plug-in (JUCE 9, C++17). Feature target: parity with
Sound Radix Auto-Align 2, then win on correction-amount control, latency, and metering.

- Spec: [docs/TECHNICAL_SPEC.md](docs/TECHNICAL_SPEC.md)
- Research: [docs/RESEARCH_REPORT.md](docs/RESEARCH_REPORT.md)
- Locked decisions and layout: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- UI brief: [docs/UI_BRIEF.md](docs/UI_BRIEF.md)

## Build (Windows, Visual Studio 2026 + Ninja)

```bat
scripts\build.cmd Release
scripts\test.cmd Release
```

Outputs: `build\Release\plugin\AlignPro_artefacts\Release\VST3\AlignPro.vst3` and
`...\Standalone\AlignPro.exe`; `build\Release\tools\aligncli\aligncli.exe`.

Options: `-DALIGNPRO_BUILD_PLUGIN=OFF` (DSP + tests only), `-DALIGNPRO_JUCE_DIR=<path>`,
`-DALIGNPRO_ARA_SDK_DIR=<path>` (enables ARA2).
