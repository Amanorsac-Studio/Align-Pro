# Auto-Phase-Align Plugin — Technical Build Spec

**Project type:** Multi-mic time & phase alignment audio plug-in (JUCE 8, C++)
**Target:** Feature parity with, and eventual improvement over, Sound Radix Auto-Align 2
**Formats:** VST3, AU, AAX, ARA2 — Mac (Intel/Apple Silicon) + Windows
**Build approach:** Multi-agent, each agent owns one module below. Agents work against shared interfaces defined in Section 0 so modules integrate without rework.

This spec covers **DSP, architecture, and integration only.** UI/UX design is explicitly out of scope for every agent here — see note in Section 6.

---

## 0. Shared Interfaces & Data Contracts

Define these first, before any agent starts implementation, so modules are swappable/testable in isolation.

```cpp
struct AlignmentResult {
    int trackId;
    double delaySamples;      // fractional, sub-sample precision
    double delayMs;
    float correlationScore;   // 0.0–1.0 confidence
    bool polarityInverted;
};

struct SpectralCorrection {
    int trackId;
    std::vector<std::complex<float>> phaseCorrectionCurve; // per-bin, per FFT frame
    int fftSize;
    int hopSize;
};

struct TrackGroup {
    std::vector<int> trackIds;
    int referenceTrackId;
    float groupCoherence;
};
```

- All DSP modules operate on de-interleaved `float**` buffers at session sample rate.
- All modules must be real-time-safe (no allocation, no locks) in the audio callback path. Analysis-only passes (offline, ARA2) can allocate freely.
- Every module ships with a standalone console/CLI test harness that runs against WAV files, independent of the plugin shell.

---

## 1. Agent A — Time Alignment Core (Cross-Correlation Engine)

**Owns:** Sample-accurate delay detection between a reference track and N candidate tracks.

**Deliverables:**
- FFT-based cross-correlation (GCC-PHAT variant) between reference and each track
- Peak-picking on the correlation function with parabolic (or sinc-based) sub-sample interpolation
- Confidence/correlation score output per track pair
- Polarity (absolute phase) detection — flag tracks that need inversion, not just delay
- A pure-DSP library, no JUCE dependency, so Agent F (Python prototyping) can validate it against a reference NumPy implementation

**Key decisions to lock early:**
- FFT size vs. latency/accuracy tradeoff (start 4096–8192 samples at 48kHz)
- Windowing function for correlation (Hann vs. none — test both)
- Max search window for delay (e.g. ±50ms for close-mic pairs, wider for room mics)

**Acceptance test:** Given two WAV files with a known, injected delay (e.g. 3.7 samples), the module must recover that delay to within 0.1 sample and correctly flag inverted polarity when present.

---

## 2. Agent B — Spectral Phase Correction

**Owns:** Frequency-dependent phase correction beyond what a single time-delay can fix.

**Deliverables:**
- STFT analysis of reference + target tracks
- Per-bin phase difference calculation across frames
- Correction filter design (minimum-phase or all-pass) derived from the phase-difference curve
- Smoothing across frequency bins and time frames to avoid artifacts/musical noise on transients
- Bypass/blend control (0–100% correction amount) exposed as a parameter, not hardcoded

**Key decisions to lock early:**
- STFT frame size / hop size (independent from Agent A's FFT size — likely smaller, e.g. 1024/256)
- How much smoothing to apply before the correction curve is "safe" to apply to transient material (kick drums, plosives)
- Whether correction is applied as a static per-session curve or updates dynamically frame-by-frame

**Acceptance test:** On a mic pair with known frequency-dependent phase drift (e.g. from an acoustic filter), the corrected output shows measurably flatter phase response in the affected band without audible transient smearing (verify via spectrogram diff + listening pass).

**Note:** This is the hardest, most iteration-heavy module. Budget the most back-and-forth listening/tuning time here.

---

## 3. Agent C — Auto-Grouping & Reference Detection

**Owns:** Given N tracks with no manual routing, automatically determine which tracks are related and which should serve as the reference for each group.

**Deliverables:**
- Pairwise correlation matrix across all input tracks
- Clustering logic to group tracks that correlate strongly (e.g. kick-in/kick-out/OH pair vs. an unrelated vocal track)
- Reference-track selection heuristic within each group (highest overall correlation score, or user-overridable)
- Output: a list of `TrackGroup` objects consumed by Agents A and B

**Key decisions to lock early:**
- Correlation threshold for "same group" vs. "unrelated"
- Behavior when a track correlates moderately with two different groups (ambiguous cases — flag for manual override, don't force a group)

**Acceptance test:** Given a synthetic session (drum overheads + close mics + an unrelated DI track), correctly groups the drum mics together and excludes the DI track, without manual routing.

---

## 4. Agent D — Plugin Shell / JUCE Architecture

**Owns:** The plugin scaffold that hosts all DSP modules — parameter management, audio thread safety, preset system, multi-format export.

**Deliverables:**
- JUCE 8 AudioProcessor implementation wrapping Agents A/B/C behind a clean processing graph
- Parameter tree (APVTS) for: correction amount blend, group override, manual delay nudge, bypass per track
- Preset system — 4 save slots minimum (parity with Auto-Align 2), stored as XML/JSON
- Multi-channel/surround-aware channel routing
- Build targets: VST3, AU, AAX, standalone

**Key decisions to lock early:**
- Max track count per instance (drives buffer allocation strategy)
- Whether this ships as a single multi-track plugin instance (like Auto-Align) or per-track instances communicating via a shared session bus — **this affects Agent E's ARA2 design significantly, decide before Agent E starts**

**Acceptance test:** Loads in a VST3 and AU host, processes audio without dropouts at 64–512 sample buffer sizes, parameter automation works correctly.

---

## 5. Agent E — ARA2 Integration

**Owns:** Capture-free, zero-latency operation inside ARA2-capable hosts (Pro Tools, Logic, Cubase, Studio One).

**Deliverables:**
- ARA2 document controller implementation
- Offline analysis pass that reads full track content directly from the host (no audio capture/routing required)
- Real-time playback render using the analysis results from the offline pass
- Fallback path for non-ARA2 hosts (standard capture-based workflow, matching Auto-Align 1-style operation)

**Key decisions to lock early:**
- Dependency on Agent D's architecture decision (single-instance vs. per-track) — ARA2's document model assumes access to the full session's audio regions, so this shapes how Agent C's grouping logic gets triggered (on-demand vs. on-load)

**Acceptance test:** In Pro Tools, plugin analyzes and aligns tracks with zero manual routing and zero added latency in playback.

**Note:** Start this only after Agent D's architecture decision is locked — it's the module most coupled to that choice.

---

## 6. Agent F — Python Prototyping & Validation

**Owns:** Fast-iteration reference implementations used to validate Agents A and B before/alongside the C++ port.

**Deliverables:**
- NumPy/SciPy reference implementation of the cross-correlation + sub-sample interpolation (validates Agent A)
- NumPy/SciPy reference implementation of the STFT phase correction (validates Agent B)
- A test-signal generator: synthetic pairs with known injected delay, known injected phase drift, plus real-world test pairs (kick in/out, DI+amp, choir mic pairs)
- Comparison harness: runs both the Python reference and the C++ module against the same test set, flags divergence beyond tolerance

**Note:** This agent should be first to produce working output — it de-risks the DSP math before the more expensive C++/JUCE work begins.

---

## 7. Agent G — Testing, QA & Benchmarking

**Owns:** Continuous validation across all modules and comparison against Auto-Align 2 as a benchmark.

**Deliverables:**
- Automated test suite covering all acceptance tests listed above
- A/B comparison protocol: same input sessions run through this plugin and through Auto-Align 2, blind-listening test setup
- Performance benchmarks (CPU load per track count, latency in ARA2 mode)
- Real-session test material specific to Nene's workflow: gospel choir mic arrays, DI+amp bass pairs, drum overhead/close-mic combos — used both as test cases and as the differentiator against a general-purpose commercial tool

---

## Suggested Build Order

1. **Agent F** (Python prototypes) → validates the math cheaply
2. **Agent A** (time alignment, C++) → in parallel with Agent C once F's cross-correlation reference is stable
3. **Agent C** (auto-grouping) → depends on Agent A's correlation scores
4. **Agent D** (plugin shell architecture decision) → can start in parallel with A/C, but the single-instance vs. per-track decision should be locked before Agent E starts
5. **Agent B** (spectral phase correction) → most iteration-heavy, start early, expect it to run longest
6. **Agent E** (ARA2) → starts after Agent D's architecture is locked
7. **Agent G** (testing/QA) → running continuously from Agent F onward, not a final phase

---

## Explicitly Out of Scope for These Agents

**No agent above should design, wireframe, or make decisions about the plugin's visual interface, layout, color, branding, or interaction design.** UI/UX is being handled as a separate track (see the companion brief written for that purpose). DSP agents should expose clean parameters and data (correlation scores, delay values, phase curves) for the UI layer to consume, but should not prescribe how that data is displayed.
