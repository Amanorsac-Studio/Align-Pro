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
- Each instance owns a capture ring (10 s, allocated in `prepareToPlay`). It only
  records while the transport runs, so stopping never overwrites the performance with silence.
- "Align All" from any instance snapshots every registered instance's capture (off the audio
  thread), runs `alignpro::AlignmentEngine::analyze` on a background thread, and publishes the
  `SessionAnalysis`. Each instance then pulls its own `TrackAnalysis` and pushes delay, polarity
  and all-pass sections to its RT processor.
- Before / After, amount, presets and analysis settings apply to every instance
  (`SessionBus::broadcastParameter`); each instance saves its own result and group membership.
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
- Rendering: `FractionalDelayLine`, 32-tap windowed sinc (3rd-order Lagrange below 16 samples of delay),
  RT-safe, smoothed.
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

## D5. ARA2: capture-free, zero-latency playback renderer (IMPLEMENTED, Agent E)

Build: `cmake -S . -B build\ara -G Ninja -DCMAKE_BUILD_TYPE=Release -DALIGNPRO_ARA_SDK_DIR="C:/Amanorsac Studio/ARA_SDK"`
(the SDK lives beside the products folder; a wrong path is now a configure error, never a silent non-ARA build)
(ARA SDK 2.3.0, `Celemony/ARA_SDK` `main` with the `ARA_API` / `ARA_Library` submodules at
`releases/2.3.0`). CMake adds `IS_ARA_EFFECT TRUE` to `juce_add_plugin` (JUCE derives
`ARA_FACTORY_ID` = `<bundle id>.arafactory.<version>` and `ARA_DOCUMENT_ARCHIVE_ID` =
`<bundle id>.aradocumentarchive.1`) and compiles `plugin/Source/ara/**`. Without the SDK nothing in
`plugin/Source/ara/` is compiled and every `#if JucePlugin_Enable_ARA` block in `PluginProcessor`
drops out, so the capture-based path (D1) is unchanged. The VST3 carries both the plain and the
ARA entry points; hosts that do not speak ARA simply load the plain plugin.

**Model** (`ara/AlignProDocumentController.h/.cpp`)
- `AlignProDocumentController : juce::ARADocumentControllerSpecialisation`; the global
  `createARAFactory()` lives in the .cpp.
- `AlignProAudioSource : juce::ARAAudioSource` carries an `AlignmentState` {valid, delaySamples,
  polarityInverted, up to 8 `AllpassSection`s}. Written on the message thread behind a `SpinLock`
  plus a version counter; the renderer copies it with a try-lock.
- Persistence: `doStoreObjectsToStream` / `doRestoreObjectsFromStream` write one record per audio
  source (`'ALGN'`, format 1: persistentID, valid, delay, polarity, sections). A re-opened session
  restores the alignment of every audio source without re-analysing. Default audio modifications
  and playback regions are used (no custom subclasses needed).

**Renderer** (`ara/AlignProPlaybackRenderer.h/.cpp`, `juce::ARAPlaybackRenderer`)
- One `Slot` per assigned playback region: a private `juce::ARAAudioSourceReader`, two
  `TrackProcessor` chains (delay line held at 0, polarity + all-pass reused as in the non-ARA path)
  and the cached `AlignmentState`. Slots are (re)built on the message thread in `prepareToPlay`,
  `didAdd/RemovePlaybackRegion` and (deferred through `AsyncUpdater`) when a source's content or
  properties change, all under `slotLock_`; `processBlock` try-locks and outputs silence for the
  block if a rebuild is in progress. No allocation or blocking lock on the audio thread.
- Zero latency for negative delays: output sample `i` of a block starting at song position `p` is
  source sample `p + i + (regionStartInSource - regionStartInSong) - delay`. The integer part of the
  delay moves the read position (a negative delay reads *later* source samples), the fractional
  part is a 32-tap windowed-sinc interpolation, which also resamples files recorded at another
  rate. A changed delay is cross-faded over one block. Reads may
  extend past the region's trimmed edges into the underlying source, so content shifts under
  fixed region boundaries. Reported latency is 0 when bound to ARA; the lookahead parameter is
  ignored in that mode. |delay| is clamped to 1 s.
- Live parameters (bypass / listen-before, delay override, polarity invert, amount x spectral
  enable) are pushed by `AlignProProcessor::processBlock` into the renderer right before
  `processBlockForARA` (same thread, no atomics needed).

**Processor** (`PluginProcessor`): additionally inherits `juce::AudioProcessorARAExtension`;
`prepareToPlay` -> `prepareToPlayForARA` (then latency 0), `releaseResources` ->
`releaseResourcesForARA`, `processBlock` -> `processBlockForARA` when `isBoundToARA()`.
`pullOwnResult` still feeds the non-ARA atomics and, when bound, also writes the `AlignmentState`
into every audio source of its regions and notifies the host (`samplesAreAffected`).

**Analysis capture**: `SessionBus::CaptureSource` (implemented by the processor). For ARA-bound
instances the bus probes the level of every track along the song, picks the busiest
`kOfflineSeconds` (15 s), and reads that same song window from every track's regions, with
*separate* `ARAAudioSourceReader`s on the message thread so the RT reader is never touched. Live
instances report the song position of their capture; the bus cuts all captures at a common
position. Tracks without audio are listed in `tracksWithoutAudio()` and left alone.

**Testing in hosts** (the ARA instance must be inserted as an ARA effect, not a plain VST3)
- Reaper (6.x+, ARA enabled by default): FX browser -> right-click AlignPro (VST3) -> "Add as ARA
  plugin" (or Preferences > Plug-ins > ARA and use the "ARA" filter in the browser). Insert one
  instance per drum track; Reaper immediately hands the track's items as playback regions.
  Press "Align All" in any instance, then play: the tracks move without any PDC being added
  (check View > Track routing / the "PDC" column shows 0).
- Studio One (5+): drag the audio event, then Event > "Edit with AlignPro" (ARA plugins appear
  under the Event menu / the Edit with sub-menu; enable in Options > Plug-ins > "Enable ARA
  support"). Do this for every track, then Align All in one instance.
- Cubase (10.0.30+) / Nuendo: select events -> Audio > Extensions > AlignPro (or the Extension
  field in the Info Line). Cubase creates one ARA instance per event; the SessionBus groups all
  of them in-process. Align All from one instance.
- Logic / Pro Tools: AU / AAX ARA are not built on Windows; the same code path applies once the
  macOS AU (`FORMATS AU`) or AAX (`ALIGNPRO_AAX_SDK_DIR`) are enabled.
- Expected: report latency 0 (host PDC display), tracks that are *advanced* by the analysis play
  early without a lookahead; saving and re-opening the project restores the alignment from the ARA
  archive; toggling Bypass / Listen Before gives the raw region.

**Known gaps**
- No editor renderer / audition preview (the host's own preview is used), no ARA editor view.
- Playback regions with time-stretch are not supported (the factory reports
  `kARAPlaybackTransformationNoChanges`, so hosts will not ask for it).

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
Implemented fix: when the coherence-weighted residual says the target lags, the engine tries advancing
it 2, 4, 8 or 16 extra samples (within the lookahead budget) and keeps whichever candidate gives the
best final correlation (tests/test_engine.cpp, "lagging residual phase").

## D7. Licensing: Amanorsac Studio's shared license service (IMPLEMENTED)

`plugin/Source/License/{LicenseClient,LicenseCrypto,LicenseKeys}.h` are ported, with only the
constants section 8's table lists changed, from SecondOut's reference implementation of the
company-wide Amanorsac licensing system - see
`Amanorsac Studio/Security/AmanorsacLicenseIntegrationStandard.md` (v1.0, the authoritative,
MUST/MUST-NOT spec; an earlier informal draft of the same protocol was used for the first pass of
this implementation and is now superseded) for the full protocol: activation/deactivation
endpoints, the signed-proof format, the offline grace window, and the R1-R12 requirements and A1-A12
acceptance tests this implementation is checked against. No server changes were needed: the same
`https://amanorsac.studio` service and P-256 signing key serve every Amanorsac product.

Verified against the compiled Windows binary (2026-09-11): **A11** exactly one occurrence of the
studio's signing-key byte sequence in `AlignPro.vst3`; **A12** the binary contains
`amanorsac.studio` and neither `127.0.0.1` nor `localhost` - the two SecondOut 1.3.0 mistakes
section 11 warns about. A1-A10 (the live-server activation flow) still need a real test key from
the studio and are not yet run (macOS build/signing was this session's priority).

- `AlignProProcessor` owns one `amanorsacstudio::LicenseClient`. Its constructor loads the cached
  proof from `%LOCALAPPDATA%\Amanorsac Studio\AlignPro\` (DPAPI-encrypted on Windows), silently
  re-activates if the cached proof is missing or expired, and re-validates hourly - all off the
  audio thread.
- `render()` (`PluginProcessor.cpp`) ORs `! licenseClient_.isLicensed()` into the same `bypass`
  flag as the user's own BYPASS toggle and the host's `processBlockBypassed`: an unlicensed device
  passes audio through delayed by the reported lookahead only, with no alignment, polarity or
  phase correction applied and no dialog raised on the audio thread. `isLicensed()` is a single
  atomic read, so this costs nothing measurable. The same flag gates the ARA renderer's
  `LiveParams::bypass`.
- `plugin/Source/ui/LicenseGate.h` is a full-panel activation screen shown instead of the normal
  editor (`AlignProEditor::updateLicenseGateVisibility()`, polled on the existing 5 Hz timer) while
  unlicensed, and reachable at any time via Settings -> "Manage license..." to see the current key
  or deactivate this device.
- **Not yet done, server/studio side** (per the standard's section 10 - no code in this repo is
  blocked on it): AlignPro has not yet been assigned an app id / key prefix by the studio. The
  license key placeholder here uses `ALIG-` (section 3: block 1 is the first four letters of the
  app id, `alignpro` -> `ALIG`) provisionally; confirm the real prefix, display name, price and
  platforms with the studio before shipping, and get AlignPro added to the catalog.
- Remaining pre-ship verification: run acceptance tests A1-A10 against the live server with a real
  test key from the studio (section 9), and record the report as section 10 requires.
