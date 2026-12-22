// AlignPro shared data contracts (Technical Spec, Section 0).
// Pure C++17, no JUCE. Every DSP module speaks these types.
#pragma once
#include <complex>
#include <cstdint>
#include <string>
#include <vector>

namespace alignpro {

constexpr int kMaxTracks = 32;

/// Result of time alignment of one track against its group reference.
struct AlignmentResult {
    int    trackId          = -1;
    /// Fractional delay to APPLY to this track so it lines up with the reference.
    /// Positive = delay this track. Negative = this track arrives later than the reference
    /// and must be advanced (the plugin absorbs that with reported latency).
    double delaySamples     = 0.0;
    double delayMs          = 0.0;
    /// 0..1 confidence: normalized correlation-peak magnitude (after best polarity).
    float  correlationScore = 0.0f;
    bool   polarityInverted = false;
    /// Signed zero-lag correlation coefficient (-1..1) before / after applying delay+polarity.
    float  correlationBefore = 0.0f;
    float  correlationAfter  = 0.0f;
};

/// One second-order (or first-order) all-pass section used for spectral phase rotation.
struct AllpassSection {
    float frequencyHz = 1000.0f;   ///< centre / 90-degree frequency
    float q           = 0.707f;    ///< only used when order == 2
    int   order       = 2;         ///< 1 or 2
    /// Target phase rotation at frequencyHz in radians, before the user "amount" scaling.
    /// The RT cascade scales this by amount (0..1) and re-derives coefficients.
    float rotationRad = 0.0f;
};

/// Per-band phase relationship between a track and its reference (for analysis + UI).
struct BandPhase {
    float centreHz     = 0.0f;
    float phaseDiffRad = 0.0f;  ///< wrapped to (-pi, pi]
    float coherence    = 0.0f;  ///< 0..1 magnitude-squared coherence in this band
};

/// Frequency-dependent phase correction for one track (Technical Spec, Section 2).
struct SpectralCorrection {
    int trackId = -1;
    /// Per-bin complex correction (unit magnitude), one entry per bin 0..fftSize/2. Optional.
    std::vector<std::complex<float>> phaseCorrectionCurve;
    int fftSize = 1024;
    int hopSize = 256;
    /// Renderable representation: cascaded all-pass sections (what the RT path actually uses).
    std::vector<AllpassSection> sections;
    /// Measured per-band residual phase before and (predicted) after correction, for the UI curve.
    std::vector<BandPhase> bandPhaseBefore;
    std::vector<BandPhase> bandPhaseAfter;
};

/// A set of tracks that share a source and are aligned to one reference (Spec, Section 3).
struct TrackGroup {
    std::vector<int> trackIds;
    int   referenceTrackId = -1;
    float groupCoherence   = 0.0f;   ///< mean pairwise correlation inside the group, 0..1
    std::string name;                ///< optional human label ("Kick", "Snare"...)
    std::string uid;                 ///< stable id given by the host layer; used to rebuild groups on project load
};

/// A mono capture of one track handed to the analysis stage (offline, allocation allowed).
struct TrackCapture {
    int          trackId    = -1;
    std::string  name;               ///< host track name if known (used as a grouping prior)
    const float* samples    = nullptr;
    size_t       numSamples = 0;
};

} // namespace alignpro
