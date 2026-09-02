# State of the Art in Automatic Multi-Microphone Phase & Time Alignment: An Engineering Research Report for a JUCE Plugin to Match/Exceed Sound Radix Auto-Align 2

## TL;DR
- **A competitive plugin is achievable with well-understood DSP**: a two-stage architecture of (1) PHAT-weighted cross-correlation for sub-sample time-delay estimation and (2) all-pass-filter-based spectral (frequency-dependent) phase correction is exactly what Auto-Align 2 and its closest rivals do; none of it appears patented in a way that blocks a clean-room build, and the ARA SDK is free under Apache 2.0.
- **The real differentiators are workflow, reliability, and taste — not raw math**: reviewers praise Auto-Align 2 for "just working" (automatic grouping, one-click, artifact-free results), while competitors (Melda MAutoAlign, NUGEN Aligner) are criticized for unreliable auto-detection; the two areas to beat the incumbent are (a) high ARA latency/commit-speed complaints in Pro Tools and (b) giving users controllable "how much correction" and dry/wet-of-phase blending so they don't over-correct.
- **Tune by ear against the phase-correlation coefficient, not to a maximum**: "good" alignment maximizes reinforcement and mono-compatibility (correlation moving toward +1) while preserving the "size" that a slightly imperfect alignment gives a kit; over-correction is a real, documented failure mode ("the smaller the kit seems to sound").

## Key Findings

1. **Time-domain alignment**: For studio multi-mic (high-SNR, direct-path-dominated) signals, GCC-PHAT gives a sharper, source-independent correlation peak than plain normalized cross-correlation, but its whitening advantage is smaller than in reverberant TDOA problems and it is more sensitive to low-SNR/low-energy bands. A pragmatic best practice is a PHAT (or partially-whitened "PHAT-β") weighting combined with sub-sample peak interpolation. For sub-sample refinement, parabolic (three-point) interpolation is cheap and standard but biased; sinc/Whittaker-Shannon interpolation is the maximum-likelihood-optimal, lowest-bias choice; frequency-domain phase-slope interpolation is essentially bias-free. Fractional-delay rendering is then done with a Farrow-structured Lagrange/sinc interpolator (tunable coefficients, efficient for per-track constant delays).

2. **Spectral phase correction**: The industry-standard approach (Sound Radix, Waves InPhase, Little Labs IBP, forward-audio) is cascaded all-pass filters ("phase rotation") applied to specific frequency bands so that residual frequency-dependent phase differences — which a single time delay cannot fix — are rotated into alignment. All-pass filters change only phase, not magnitude, and (unlike linear-phase FIR correction) avoid pre-ringing. The cutting-edge academic method (Bargum et al., DAFx 2023) auto-tunes cascaded all-pass coefficients via differentiable DSP.

3. **Competitor landscape**: Auto-Align 2 ($199 new / $99 upgrade) is the benchmark; Auto-Align Post 2 ($399, dynamic, for moving location mics) is its post-production sibling. Newer/cheaper rivals: forward-audio faSmartAlign (2026, list $179, launch $139 through July 19 2026, adds cross-instance gate + phase EQ, name-based grouping), NUGEN Aligner (regular $49), Melda MAutoAlign, Waves InPhase/InPhase LT (manual), SSL X-Phase, Flux Evo In. Little Labs IBP and UAD's model are the hardware/analog reference for continuous phase rotation. Documented weaknesses to exploit: Auto-Align 2's high plugin latency at high sample rates and very slow ARA commit in Pro Tools; loss of the old per-track "delays display"; no per-channel phase on/off or delay-time limit.

4. **ARA2**: The ARA SDK is free (Apache 2.0) on GitHub from Celemony; JUCE has built-in ARA support via `ARADocumentControllerSpecialisation` and a `createARAFactory()` entry point. ARA enables capture-free, zero-latency offline analysis of whole audio regions plus real-time non-destructive rendering. Supported hosts include Pro Tools, Logic, Cubase/Nuendo, Studio One, Cakewalk, Reaper, Samplitude/Sequoia. Documented pitfalls: AU binding failures, SDK-version breaking changes (2.3.0 changed `ChannelArrangement`→`ChannelFormat`), AAX+ARA2 wiring, editor/preview renderer implementation, and slow commit.

5. **Auto-grouping**: The task is unsupervised clustering of tracks by inter-track correlation. Simplest robust method: compute pairwise normalized cross-correlation peak values across all instances, threshold, and cluster (connected components); align each cluster to its earliest/most-central "reference." faSmartAlign additionally uses track-name parsing to detect instrument roles. Academic precedent exists in multichannel decorrelation/clustering (cross-correlation coefficient grouping).

6. **Benchmarking**: The objective metric is the inter-channel phase-correlation coefficient (+1 in phase, 0 uncorrelated, −1 polarity-inverted/cancelling), which also predicts mono-compatibility. But engineers universally caution that "perfectly aligned" can sound smaller/less lively; subjective A/B against the un-aligned version, in mono and in the mix, is the real test. Provide the meter AND the A/B.

## Details

### 1. Time-Domain Alignment Algorithms

**The core problem.** Multiple mics on one source capture the same event at different times because of path-length differences. Summing them produces comb filtering ("hollowing out," lack of fullness) and softened/smeared transients (Sound On Sound, Auto-Align 2 review). Sonnox gives the practical diagnostic: a time offset of *t* ms fully cancels frequencies near *f* = 1000/(2t) Hz and their odd harmonics (i.e., 1 ms ≈ cancellation around 500 Hz). At 48 kHz, 1 ms = 48 samples.

**GCC and its weightings.** The generalized cross-correlation (Knapp & Carter, IEEE Trans. ASSP, 1976) computes the cross-power spectrum G₁₂(f) = X₁(f)X₂*(f), applies a frequency weighting W(f), and inverse-transforms; the delay estimate is the lag maximizing the result. Weightings:
- **Plain cross-correlation (W=1)**: peak can be broad; dominated by the loudest spectral regions of the source.
- **PHAT** (W = 1/|G₁₂|): whitens the cross-spectrum, keeping only phase; in the ideal noiseless single-path case the correlation collapses to a unit impulse at the true delay — the sharpest, most source-independent peak (Cobos et al., "Frequency-Sliding GCC," arXiv 1910.08838). Downside: it weights all frequencies equally, so low-SNR/low-energy bins (which are pure noise) get amplified, hurting robustness when parts of the spectrum are empty.
- **ROTH** (normalize by one auto-spectrum) and **SCOT** (normalize by geometric mean of both auto-spectra): SNR-based weightings approximating a Wiener/optimum filter; attenuate low-SNR bands. Better than PHAT when noise is colored; SCOT allows the two channels to have different noise spectra.
- **ML/HB (maximum likelihood / Hassab-Boucher)**: weight by SNR to approach the Cramér-Rao bound; theoretically optimal at known SNR but fragile when SNR is mis-estimated.
- Comparative studies (an ETRI study; an MDPI *Electronics* comparison; a coal-acoustics experiment ranking PHAT-β > GCC > PHAT > SCOT > HB > ROTH) consistently find **PHAT and SCOT give acceptable, sharp peaks, while ML and ROTH degrade fastest at low SNR**.

**Recommendation for studio use.** Because studio close-mic signals are high-SNR and direct-path-dominated (unlike reverberant room TDOA), PHAT's robustness-to-reverb advantage is less critical, but its **peak-sharpening** is still valuable for sub-sample precision. However, pure PHAT over-weights empty spectral regions. The best-practice compromise is a **partially-whitened PHAT-β** (raise |G₁₂| to a power β between 0 and 1) or a band-limited PHAT restricted to bands with meaningful energy — or SCOT if channels have very different spectral content. Plain normalized cross-correlation remains a good, cheap baseline; a KVR user reported Reaper's plain item-align gave "more reliable results" than MAutoAlign, showing that a well-implemented plain NCC can beat a poorly-tuned GCC.

**Sub-sample / fractional delay estimation.** The IFFT of the GCC is quantized to integer samples; sub-sample resolution requires interpolation:
- **Parabolic (three-point) interpolation** around the peak: standard, cheap, widely used ("a widely used strategy in correlation-based delay estimation"), but has a **bias error** because the true correlation peak isn't parabolic.
- **Gaussian interpolation**: often a better, more robust fit than parabola (per ScienceDirect analysis of exponential-autocorrelation processes).
- **Sinc / Whittaker-Shannon interpolation**: the band-limited, maximum-likelihood-optimal reconstruction; **lowest time-delay error**. Rosseel & van Waterschoot, "On time delay interpolation for improved acoustic reflector localization," *J. Acoust. Soc. Am.* 158(4): 2795–2812, 1 Oct 2025 (doi:10.1121/10.0039541), state verbatim: "Simulations show that sinc and Whittaker-Shannon interpolation outperform existing methods in terms of time delay error and positional error for critically sampled and band-limited reflections." Cespedes et al. (ultrasound) found windowed-sinc "significantly outperforms parabolic or cosine interpolation," with little gain beyond a sinc window radius ~4.
- **Frequency-domain phase-slope interpolation**: fit a line to the cross-spectrum phase (which is linear because of the conjugate product); essentially **bias-free** (Svilainis).
- **Farrow structure**: the efficient way to *apply* an arbitrary/variable fractional delay. A Farrow-structured Lagrange interpolator implements a continuously variable delay with fixed sub-filter coefficients (only the fractional parameter D changes), ideal when the delay is constant per track (MathWorks; Väbased Aalto acoustic-tube modeling). Alternatives: Thiran all-pass (IIR, exact at DC, good for small fractional delays) and windowed-sinc FIR.

**Accuracy tradeoff summary**: parabolic is fine for a first pass and cheap; for a plugin claiming "sub-sample precision," refine with sinc/Whittaker-Shannon or frequency-domain phase-slope estimation, then render the delay with a high-order windowed-sinc FIR or Farrow/Lagrange interpolator (order ≥ 5 for audio-band flatness).

**Recent literature.** The niche of *studio* multi-mic alignment is thinly represented academically; most state-of-the-art lives in commercial plugins. The strongest academic proxy is Bargum et al. (below). Sub-sample TDE literature is from localization/ultrasound domains but the physics transfers directly.

### 2. Spectral / Frequency-Dependent Phase Correction

**Why a single delay is insufficient.** Two mics on one source differ not only by a bulk delay but by frequency-dependent phase: acoustic path differences, mic diaphragm/enclosure resonances, and especially **electronic filters** (e.g., a high-pass on one mic but not another introduces a frequency-dependent phase shift that causes low-end cancellation even after time alignment) (Sound Radix Auto-Align Post). Comb filtering from partial spill is inherently frequency-dependent.

**The all-pass ("phase rotation") approach — the industry standard.** An all-pass filter has unity magnitude and a frequency-dependent phase response; cascading first- and second-order all-passes lets you rotate the phase of chosen bands without changing their level. This is:
- **Little Labs IBP** (hardware & UAD model): analog all-pass filters give continuously variable 0–180° (or 0–90°) phase sweep with a low/high "phase center" switch — the canonical "in-between phase" reference. The UAD manual explicitly notes all-pass filters "displace signals in time as a function of frequency."
- **Waves InPhase / InPhase LT** (~$49): 1st-order all-pass (90° at the set frequency) and 2nd-order all-pass (180°, with Q) per band, plus delay and polarity, with dual waveform displays and a correlation meter; sidechain to a reference. The manual states plainly: "an allpass filter…affects only the phase, not the amplitude."
- **Sound Radix Auto-Align 2 "Spectral Phase Optimization"**: the manual describes it identifying frequency bands within a track's audio that are out of phase from the group and applying all-pass filters to rotate those bands into alignment; the choice among polarity reversal, time offset, and spectral optimization is made automatically to maximize correlation across the greatest number of bands. It is **static** filtering (computed once), unlike Auto-Align Post 2 (dynamic) or Pi (dynamic, mix-wide). The manual warns all-pass filters "can affect the way the signal will interact with dynamics processors."
- **forward-audio faSmartAlign "Phase EQ"**: all-pass-based frequency-dependent correction layered on top of time alignment, explicitly "the part a sample slip can't [fix]."
- **Voxengo PHA-979**: applies an arbitrary broadband phase shift via linear-phase design.

**Minimum-phase filter design from phase-difference curves.** An alternative to all-passes: measure the phase (and optionally magnitude) difference curve between the two mics and design a corrective filter. Key artifact tradeoff (well documented on DSP references):
- **Linear-phase FIR** correction produces symmetric ringing including **pre-ringing** (energy before the transient), which is perceptually objectionable on percussive material ("low frequency components appear to precede the percussion").
- **Minimum-phase** correction puts all ringing *after* the transient (post-ringing), which is masked by forward temporal masking and sounds more natural — "a common strategy…is therefore to use minimum phase filters only" (US patent literature; CCRMA/Julius Smith, "Minimum-Phase Filters").
- **Mixed-phase** correction (fixing both magnitude and phase) risks pre-ringing when the model and true system differ and is "less robust…from a perceptual standpoint."
- Therefore, for phase alignment, prefer **all-pass (phase-only) or minimum-phase** corrections over linear-phase, to avoid pre-ringing.

**Avoiding artifacts (transient smearing, musical noise, pre-ringing).**
- Use all-pass/minimum-phase, not linear-phase, correction (above).
- Keep spectral correction **static per-region** where possible; dynamic STFT bin-by-bin phase manipulation risks "musical noise" and transient smearing (the phase-vocoder failure modes). The comp.dsp thread on FIR all-pass phase alignment notes energy spreading into zero-padded regions as a pitfall.
- Limit the *number* and *Q* of all-pass sections; excessive rotation smears transients.
- Auto-Align 2's design goal is explicitly to "minimize transient smearing."

**Cutting-edge academic method.** Bargum, Serafin, Erkut & Parker, "Differentiable Allpass Filters for Phase Response Estimation and Automatic Signal Alignment," *Proc. DAFx-23*, Copenhagen, Sept. 2023, pp. 235–242 (arXiv 2306.00860), auto-tune a cascade of differentiable IIR all-pass biquads (2nd-order, plus a differentiable **warped** all-pass for better low-frequency resolution) using an over-parameterized "BiasNet" deep-optimization MLP and a multi-resolution STFT magnitude loss, to align a dry signal to its phase-shifted processed version. Their objective metrics improved dramatically (e.g., error-to-signal ratio dropped from 3.94 to 0.18 for one preamp effect) but they explicitly relied on a listening test because objective metrics were inadequate for perceived phase-alignment quality — a direct, citable warning for anyone tuning by metrics alone.

### 3. Competitor Landscape

**Sound Radix Auto-Align 2 / 2.1 / 2.2 ($199 new, $99 upgrade).** The benchmark. Real-time instance-per-track; automatic reference & grouping into "correlation groups"; aligns each group to its earliest signal, then applies polarity reversal / time offset / spectral (all-pass) optimization to maximize correlation. Non-ARA version requires ≥30 s of "listening" (or a faster-than-real-time bounce); ARA2 version is capture-free and zero-latency in Pro Tools. v2.1 added group-time-alignment on/off, track-based spectral optimization, four preset slots, and export/import of settings; **v2.2 (June 20 2024) added native AAX ARA support for Pro Tools**. Reviewers: "impressive…natural, artifact-free," "the automatic grouping works well." Incorporates tech from the Emmy/Academy-Sci-Tech-Award-winning Auto-Align Post.

**Sound Radix Auto-Align Post 2 ($399).** Dynamic (continuously time-varying) alignment for moving location mics (boom+lav), with adaptive spectral phase correction, ARA2, real-time correlation meter; also a "static/relink" mode for stationary mics/foley/music. Supports AAX AudioSuite, AAX/VST/AU with ARA2, DaVinci Resolve, Premiere.

**Sound Radix Pi (~$240).** Not an aligner but a *dynamic, mix-wide* phase optimizer: an instance on every channel, a central background processor continuously rotates each channel's phase to maximize correlation across the whole mix; up to 64 groups, three group modes (Phase Lock, Internal, Internal & Mix), per-channel "Channel Weight," and a **multi-band** correlation meter. Relevant as a design reference for real-time cross-instance communication.

**forward-audio faSmartAlign (2026; list $179, launch $139 through July 19 2026).** The most direct new threat. One instance per mic; **reads the track name to detect instrument and auto-group**; solves the whole array as one connected system (every instance shares analysis). Three processes from one analysis pass: Alignment (time+polarity, four modes — Balanced, Transient, Energy, Wide Stereo), **Phase EQ** (all-pass frequency-dependent), and a **Gate** whose thresholds derive from measured cross-instance bleed and hit energy (auto-flips snare-bottom polarity; auto-bypasses on OH/rooms/hats). ARA2 (VST3) on Studio One/Cubase/Nuendo/Reaper reads regions directly; otherwise a capture pass. Companion faGuitarAlign (X/Y pad blending correct-phase vs. desired blend, "Phase Density Scope"), faTimeAlign (offsets to 0.001 samples), free faSampleDelay. One-time purchase, no subscription; vendor endorsement quotes David Gnozzi (MixbusTV): "saved me DAYS, possibly weeks of work." Its explicit pitch: consolidating alignment+phase+gate and treating the kit as one system.

**NUGEN Aligner (regular $49; $29 intro).** Automatic phase+polarity alignment, choose reference track, per-channel and global bypass, manual sample-delay/phase adjustment, polarity indicator. Cheap; less sophisticated spectral correction; AAX/VST3/AU/AudioSuite.

**Melda MAutoAlign.** Multi-instance auto-alignment; widely reported as **less reliable** — "more luck than algorithm," "why did it think [snare mics were] meters apart," and behavior changing between versions. A clear reliability gap to beat.

**Waves InPhase / InPhase LT (~$49).** Manual: capture, dual waveform display, delay, polarity, two all-pass (shelf/bell) phase-shift filters per channel with adjustable frequency/Q, correlation meter, sidechain to reference. LT is simplified. Notable user-reported issue: Logic's plugin delay compensation makes InPhase's waveform display appear ~20 ms out.

**SSL X-Phase, Flux Evo In, Voxengo PHA-979.** SSL X-Phase targets multi-mic, hybrid analog/digital, DI+cab. Flux Evo In: studio+live, group-number workflow, adds harmonics to preserve warmth after correction. PHA-979: broadband linear-phase phase rotation + M/S tools.

**Little Labs IBP (hardware / UAD model).** The analog reference: symmetric all-pass filters, continuously variable 0–180° (or 0–90°) phase sweep, polarity switch, low/high phase-center. The UAD model deliberately reproduces analog imperfections (a "180°" setting won't null two identical tracks — use the separate polarity switch for a true flip). Establishes the user mental model of "phase as a continuous, tweakable tonal color," not just a fix.

**Documented user complaints to improve upon:**
- **Auto-Align 2 latency**: default latency can be very high (a user reported 9600 samples default and per-instance up to 1532 samples in Pro Tools at 96 kHz), overflowing bus PDC and breaking timing when many instances feed a bus. A tunable analysis-window/latency setting would help.
- **Very slow ARA commit** in Pro Tools 2024.6 (a user waited >2 hours to commit 7 drum tracks).
- **Loss of the old per-track "delays display"** from AA1, and no per-channel phase-alignment on/off or delay-time limit — some users want more visibility/control.
- **Auto-grouping over-reach on full-band sessions**: "if I run all tracks…some tracks come out way off." Grouping needs a confidence threshold and manual override.
- **Auto-Align Post/ARA host quirks**: DOP effects lost, clip-gain double-applied, lane conflicts in Nuendo 14; backup-playlist workflow confusion in Pro Tools. ARA state management is a rich source of bugs to get right.

### 4. ARA2 SDK Implementation in JUCE

**What ARA gives you.** Normal plugins see only the streaming buffer; ARA (Audio Random Access, by Celemony with PreSonus, 2011) lets host and plugin exchange musical context and gives the plugin **random access to entire audio files** for offline analysis — enabling capture-free, zero-latency analysis plus non-destructive real-time rendering. This is exactly why Auto-Align 2's ARA2 mode is "capture-free" and "zero latency" in Pro Tools (Avid resource center).

**Licensing/access.** The ARA SDK is on GitHub (Celemony/ARA_SDK, umbrella of ARA_API + ARA_Library + examples) under **Apache 2.0** — free of licensing cost, compatible even with GPLv3 projects. It is distributed as git submodules and uses CMake. Companion plugin-format SDKs have their own licenses: **VST3** (Steinberg, a subset fetchable from GitHub), **AAX** (must register with and download from Avid; ARA-AAX integration is an optional part of the AAX SDK), and **AU/AUv3**. Celemony maintains an experimental **JUCE_ARA fork** with an extended demo showing GUI integration; for the latest SDK you can email ara@celemony.com. JUCE mainline now supports ARA natively (requires ARA SDK 2.3.0 as of recent JUCE).

**JUCE architecture.** Subclass `juce::ARADocumentControllerSpecialisation`, override its protected methods, and implement a global `createARAFactory()` returning an `ARAFactory*` (a one-liner via the helper). The document controller model coordinates: **audio sources** (the raw files), **audio modifications** (your non-destructive edits/analysis results), **playback regions** (what plays where), and renderers — a **playback renderer** (real-time output) and an **editor renderer** (preview/audition). Analysis runs on the whole audio source off the real-time thread; results drive the renderer.

**Supported hosts.** Pro Tools (ARA2 via AAX — arrived relatively recently), Logic Pro, Cubase/Nuendo, Studio One (co-developer), Cakewalk, Reaper, Samplitude/Sequoia, Mixcraft, DaVinci Resolve, Premiere. Not all hosts implement all ARA features equally.

**Documented pitfalls (JUCE forum, GitHub):**
- **AU binding failure**: `kAudioUnitProperty_ARAPlugInExtensionBindingWithRoles` not set → DocumentController never bound (macOS AU wrapper issue).
- **SDK version breakage**: the ARA 2.3.0 update replaced `ARA::ChannelArrangement` with `ARA::ChannelFormat` and removed `ARAChannelArrangement.cpp/.h`; older code fails to compile. Partial-persistency changes required a new `getHighestSupportedApiGeneration()` static. Link errors (LNK2019) from mismatched SDK/JUCE versions are common.
- **AAX+ARA2** wiring in JUCE was a specific developer ask once Pro Tools added ARA2.
- **Editor/preview renderer**: implementing `ARAEditorRenderer` for audition/preview is a reported stumbling block.
- **Slow commit / state management**: see AA2 complaints above; plan commit/render performance and non-destructive backup workflows carefully.
- **Realtime-thread discipline**: JUCE changed the thread priority API (use `Thread::Priority` enum / `startRealtimeThread`); analysis must stay off the audio thread.

### 5. Auto-Grouping / Multi-Track Correlation Clustering

**Goal.** Given N plugin instances (one per track), automatically decide which tracks belong to the same source/group, so each group is aligned internally.

**Approach used by incumbents.** Auto-Align 2 sorts instances into "correlation groups" based on what its analysis suggests they have in common, aligns each group to its earliest signal, and never cross-aligns groups (so drums vs. bass-DI vs. guitar-mics stay separate; group timing differences are musically irrelevant). Users can reassign tracks manually. faSmartAlign adds **track-name parsing** to detect instrument category before correlation.

**How to build it.** The robust, explainable method:
1. Compute pairwise normalized cross-correlation (or GCC-PHAT) peak magnitude between all instance pairs over the analysis window; the peak value is a similarity/correlation score (patents give ρ_xy[l] = r_xy[l]/√(r_xx[0]·r_yy[0])).
2. Threshold the similarity matrix (only strongly correlated pairs share a source) and take **connected components** (or agglomerative/graph clustering) to form groups.
3. Within each group pick the reference (earliest arrival, or highest summed correlation / most "central" mic — e.g., overheads for drums).
4. Expose a **confidence threshold** and **manual override**, because auto-grouping over-reach is a documented Auto-Align complaint.

**Academic precedent.** Cross-correlation-coefficient grouping of audio channels appears in patents (grouping channels whose correlation exceeds a preset value using correlation/MMSE/max-likelihood). Broader multichannel clustering/decorrelation uses KLT/PCA and hierarchical algorithms (Dolby-style multichannel decorrelation patents), and time-frequency-mask clustering (Mandel/Araki/Nakatani) — heavier machinery than needed here, but useful if adding source-separation-style robustness. Optionally add track-name heuristics (like faSmartAlign) as a prior.

### 6. Benchmarking Guidance: "Good" vs. "Over-Corrected"

**The objective metric: phase-correlation coefficient.** The inter-channel correlation coefficient (as shown by goniometer/correlation meters) ranges **+1 (fully in phase, sums cleanly to mono), 0 (uncorrelated, maximally wide), −1 (polarity-inverted, cancels in mono)**. It is the normalized cross-correlation between channels (cross-spectrum over the geometric mean of channel energies), typically integrated over ~600 ms. Values between 0 and +1 are mono-compatible; excursions toward −1 warn of cancellation/coloration when summed. A practical target for stereo material is roughly +0.5 to +1 (balancing width and mono-compatibility). The canonical academic reference is older (Brixen, "Multi-Compatible Stereo Techniques for Television," AES Convention 92, 1992, Paper 3259). Auto-Align's own success criterion is "correlation in the greatest number of frequency bands," and both AA2 and faSmartAlign expose real-time correlation/"phase density" meters. Sound Radix Pi adds a **multi-band** correlation meter — a good idea, since a single broadband number hides band-specific cancellation.

**Why the metric is not the goal.** Engineers repeatedly warn that maximizing correlation can hurt the sound:
- "IMHO, it is the lack of 'perfect' time alignment…which provides the space that makes the resulting kit have more 'size.' The more perfectly aligned the tracks, the smaller the kit seems to sound" (rec.audio.pro veteran).
- Sound On Sound's Mike Senior notes a time-aligned kit "has different characteristics" and "both tend to serve different goals" — it's an aesthetic choice, not a correctness one.
- The SOS AA2 reviewer found the *drums* clearly improved but the *bass* had "less of the 'subby' low-end" after alignment — "there wasn't really a clear 'winner'," just a different, valid option. This is the crux: alignment trades a diffuse, wide, sometimes-fuller sound for a tighter, punchier, mono-robust one.
- Bargum et al. explicitly found objective metrics inadequate for perceived quality and relied on listening tests.

**A benchmarking framework for the build:**
1. **Objective, automated (regression tests):** measure broadband and per-band correlation before/after; measure mono-sum energy in target bands (kick fundamental, snare body); verify sub-sample delay accuracy on synthetic delayed pairs (ground-truth delay vs. estimate, in fractions of a sample) and comb-notch-depth reduction on summed signals.
2. **Objective, artifact-focused:** check for pre-ringing (impulse/transient test), transient-envelope preservation (crest factor of the aligned close mic), and absence of magnitude change from all-pass stages.
3. **Subjective, decisive:** blind A/B (and A/B/X) of aligned vs. un-aligned, auditioned **both in mono and in the full mix**, on drums/bass/guitar/acoustic sources, with experienced engineers — the same class of protocol Bargum used (MUSHRA/APE-style). The "size vs. punch" tradeoff must be a *user choice*, so ship a **correction-amount / dry-of-phase blend** control (as faGuitarAlign's X/Y pad and InPhase's manual filters allow) rather than a single forced result.

## Recommendations

**Stage 1 — Core engine (MVP).**
- Implement time alignment as **PHAT-β-weighted (partial-whitening) cross-correlation** with band-limiting to energy-bearing bands; fall back to plain NCC for very sparse spectra. Refine the peak with **frequency-domain phase-slope or sinc/Whittaker-Shannon interpolation** (not just parabolic) to legitimately claim sub-sample precision; render the delay with a high-order windowed-sinc or **Farrow-Lagrange** fractional delay.
- Add **absolute polarity** detection (test both polarities, keep whichever raises correlation).
- Validate with the objective regression suite (delay accuracy in fractions of a sample; comb-notch reduction; per-band correlation gain).
- **Benchmark against:** ground-truth synthetic delays (target < 0.1 sample error) and A/B parity with Auto-Align 2 on a standard drum multitrack.

**Stage 2 — Spectral phase correction.**
- Implement **cascaded all-pass "phase rotation"** driven by the measured per-band phase-difference curve; keep it **static** per region. Prefer all-pass/minimum-phase, never linear-phase, to avoid pre-ringing. Cap section count/Q to protect transients.
- Offer a **correction-amount control and a dry/wet-of-phase blend** so users can dial back over-correction — directly addressing the documented "smaller kit"/"less sub" complaint and differentiating from AA2's take-it-or-leave-it result.
- **Threshold to change approach:** if listening tests show transient smearing or "phasey" artifacts, reduce all-pass order/Q or switch to minimum-phase magnitude+phase matching only in the problem band.

**Stage 3 — Auto-grouping & workflow.**
- Pairwise-correlation clustering with a **user-visible confidence threshold and manual regroup/override**; optional track-name prior. Align each group to earliest/most-central reference.
- Provide **clear metering**: a multi-band correlation meter (beat Pi/AA2's single number) plus a waveform overlay and a one-click A/B (aligned vs. bypassed) auditioned in mono.
- Ship **4+ preset slots** and settings export/import (parity with AA2.1), plus per-channel on/off and a **delay-limit / analysis-window (latency) control** — the features AA2 users asked for.

**Stage 4 — ARA2 & formats.**
- Build on JUCE's native ARA support (SDK 2.3.0+, Apache 2.0). Implement the document controller, playback renderer, and editor/preview renderer; keep all analysis off the audio thread.
- **Prioritize commit/render speed** — AA2's >2-hour commit is a concrete pain point; make offline commit fast and provide a non-destructive backup workflow.
- Ship VST3/AU first (free SDKs), then AAX+ARA2 for Pro Tools (register with Avid). Test ARA state persistence across copy/trim/move to avoid the DOP-loss/clip-gain/lane bugs reported against Auto-Align Post in Nuendo.
- Add **surround/multichannel** support (AA2 has it; use `ARA::ChannelFormat`).

**Positioning.** Match AA2's "it just works" reliability and artifact-free result (the #1 reason it's trusted over MAutoAlign), then win on: (a) **user control over correction amount** (avoid over-correction), (b) **faster/cleaner ARA commit and lower/tunable latency**, (c) **better metering** (multi-band correlation + mono A/B), and (d) optionally **cross-instance intelligence** like faSmartAlign (treat the kit as one system) without its narrower instrument scope.

## Caveats
- **Marketing vs. verified DSP**: much competitor detail comes from vendor pages, manuals, and reviews, not disclosed algorithms. "Spectral Phase Optimization" (AA2) and "Phase EQ" (faSmartAlign) are described functionally (all-pass rotation of out-of-phase bands) but exact filter designs, band selection, and cost functions are proprietary and inferred, not confirmed.
- **Academic thinness for this exact niche**: there is no substantial peer-reviewed literature on *studio close-mic* auto-alignment specifically; Bargum et al. (DAFx 2023) is the nearest and concerns virtual-analog parallel-path alignment. Sub-sample TDE accuracy figures (sinc > parabolic, frequency-domain bias-free) come from reverberant-localization and ultrasound domains; the physics transfers but no source tested "high-SNR studio, non-reverberant" directly, and specific fraction-of-a-sample error numbers for the studio case were not available.
- **No blocking patent identified, but not a clearance opinion**: relevant all-pass/minimum-phase and correlation-grouping patents exist in adjacent fields (loudspeaker EQ, multichannel decorrelation, mic-array phase-mismatch) but no Sound Radix patent that clearly blocks a clean-room build was found. This is not legal advice; a formal freedom-to-operate search is warranted before shipping.
- **Correlation-coefficient interpretation** (+1/0/−1, mono-compatibility) is well established but documented mainly in trade/engineering sources; the canonical academic reference is older (Brixen, AES 1992).
- **Latency/commit numbers** for Auto-Align 2 are individual user forum reports (Pro Tools at 96 kHz; a >2-hour commit), not vendor specs — indicative of real pain points but not universal benchmarks.
- **faSmartAlign** launched in 2026 and its quality claims (e.g., the "saved me DAYS" endorsement from David Gnozzi/MixbusTV, and a reported five-out-of-five bleed-control score from Glenn Fricker) are vendor-cited; independent long-term reviews are still limited.