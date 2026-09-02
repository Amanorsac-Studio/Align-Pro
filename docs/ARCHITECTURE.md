# AlignPro Architecture & Locked Decisions

Companion to [TECHNICAL_SPEC.md](TECHNICAL_SPEC.md) and [RESEARCH_REPORT.md](RESEARCH_REPORT.md).
This file records the decisions the spec asked to "lock early". Change them here first.

## Repository layout

```
dsp/            alignpro_dsp  - pure C++17 static lib, NO JUCE, RT-safe render classes
  include/alignpro/*.h   shared contracts + module APIs (Types, FFT, TimeAlignment,
                         FractionalDelay, PhaseCorrection, Grouping, Correlation, Engine)
  src/*.cpp
tests/          one executable per tests/test_*.cpp, registered with CTest (TestFramework.h)
tools/aligncli/ console harness: WAV files in -> analysis JSON / aligned WAVs out
plugin/         JUCE 9 AudioProcessor + editor (VST3, Standalone; AU/AAX/ARA when SDKs present)
docs/           this file, spec, research, UI brief
scripts/        build.cmd / test.cmd (MSVC + Ninja)
```

Build: `scripts\build.cmd Release` then `scripts\test.cmd Release`.
JUCE is consumed from `C:\JUCE` (override with `-DALIGNPRO_JUCE_DIR`).

## D1. Instance model: per-track instances + in-process SessionBus (LOCKED)

Spec Section 4 asked for a decision between one multi-track instance and per-track instances.

**Decision: one plugin instance per track, coordinated through a process-wide `SessionBus`.**

Why:
- Every track keeps its own output on its own channel. A single multi-bus instance would need N
  output buses, which Logic, Cubase and Pro Tools handle poorly (Reaper handles it fine).
- This is what Auto-Align 2, faSmartAlign and Pi do, so the workflow users expect (drop it on every
  mic, press Align once, every instance shows the whole session) is proven.
- ARA2 fits naturally: each ARA instance analyses its own region; grouping is still done centrally.

How:
- `SessionBus` is a singleton. Instances register on construction with a unique id and the host
  track name (`AudioProcessor::updateTrackProperties`), and unregister on destruction.
- Each instance owns a capture ring (default 10 s, max 30 s, allocated in `prepareToPlay`).
- "Align All" from any instance snapshots every registered instance's capture (off the audio
  thread), runs `alignpro::AlignmentEngine::analyze` on a background thread, and publishes the
  `SessionAnalysis`. Each instance then pulls its own `TrackAnalysis` and pushes delay, polarity
  and all-pass sections to its RT processor.
- Every editor shows the full session (groups, all tracks) from the shared `SessionAnalysis`.
- The Standalone build hosts one instance; multi-file offline work is the CLI's job.

Consequence for latency: an instance reports `latency = lookahead` where lookahead defaults to the
time-alignment search window (20 ms) so that tracks that must be *advanced* can be rendered with
a non-negative delay line. Exposed as a user setting ("Max delay / latency"), addressing the
Auto-Align 2 latency complaint in the research report.

## D2. Time alignment: GCC PHAT-beta + windowed-sinc peak refinement (LOCKED)

- `fftSize` 8192 at 48 kHz, overlapping blocks averaged in the correlation domain.
- PHAT-beta whitening (beta 0.7 default), band-limited to bins within 50 dB of the cross-spectrum
  peak so empty spectral regions do not inject noise.
- Search window +/-20 ms default (close mics); user-adjustable up to +/-100 ms for room mics.
- Sub-sample refinement: windowed sinc (default), parabolic and phase-slope selectable for tests.
- Polarity: evaluate the correlation peak for both polarities; pick the larger magnitude.
- Rendering: `FractionalDelayLine`, Farrow-structured 3rd-order Lagrange, RT-safe, smoothed.
- Acceptance (tests/test_time_alignment.cpp): injected 3.7-sample delay recovered within 0.1 sample;
  inverted polarity flagged.

## D3. Spectral phase correction: static all-pass cascade, NOT dynamic STFT (LOCKED)

The spec (Section 2) leaves open STFT-frame-by-frame vs static correction. The research report is
unambiguous that dynamic bin-wise phase manipulation produces musical noise and transient smearing,
and that every shipping competitor uses all-pass rotation.

**Decision: STFT is used for *measurement only*. Correction is a static cascade of at most 6
biquad all-pass sections (Q <= 1.5) designed from the coherence-weighted per-band residual
phase. Phase-only, so no magnitude change and no pre-ringing.**

- The `SpectralCorrection::phaseCorrectionCurve` from the spec is still filled (per-bin unit
  phasor) for display and for future experimentation, but the RT path renders sections only.
- User "Amount" 0..100 % scales each section's rotation; coefficients are re-derived on the audio
  thread (cheap). This is the "how much correction" control the research report identifies as the
  main differentiator over Auto-Align 2.

## D4. Grouping: correlation threshold + connected components + name prior (LOCKED)

- Pairwise `correlationScore` matrix from the time-alignment analyzer.
- Threshold 0.45 default (user-visible "Group sensitivity"), connected components.
- A track whose best links into two clusters are within 0.10 of each other is flagged ambiguous
  and left in its own group for manual assignment (never forced, per spec).
- Track-name prior (kick/snare/oh/room/tom/hat/bass/gtr/vox...) can split a component that mixes
  categories of clearly different instruments; it never merges uncorrelated tracks.
- Reference: earliest arrival by default, user-overridable. The other tracks are therefore
  *advanced* (negative delays); the plugin absorbs that with its reported lookahead latency.

## D5. ARA2: deferred until the SDK is available (OPEN)

`ALIGNPRO_ARA_SDK_DIR` is wired in CMake; when set, the plugin target adds `IS_ARA_EFFECT TRUE`
and `plugin/Source/ara/` is compiled. Nothing else depends on it. With D1 locked, Agent E can start.

## D6. Python prototypes (Agent F): replaced by C++ synthetic-signal tests for now

Python is not installed on the build machine. The acceptance tests from the spec are implemented
directly as C++ tests against synthetic signals with known injected delay / polarity / all-pass
phase drift. A NumPy reference can be added later under `prototypes/`.

## Real-time rules (all modules)

- Nothing in `process()` / `setX()` on RT classes allocates, locks, or does I/O.
- Analysis classes (`*Analyzer`, `AutoGrouper`, `AlignmentEngine`) allocate freely and must never
  be called from the audio thread.
- All buffers are de-interleaved mono `float*` at session sample rate.

## Known limitation (from Agent B's tests): all-pass correction is causal

A delay-free all-pass cascade has monotonically decreasing phase, so it can only add *lag*.
When the target's residual phase already lags the reference (e.g. the reference went through a
high-pass and the target did not), the cascade can reduce the residual only modulo 2*pi.
Planned fix (Phase 3): let the engine spend a few samples of the reported lookahead by advancing
such a track slightly more than the time-alignment estimate, turning the residual into a lead that
the cascade can cancel; or apply the cascade to the other tracks of the group instead.
