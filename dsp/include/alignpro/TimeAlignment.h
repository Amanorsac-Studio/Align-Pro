// Agent A - Time Alignment Core (Technical Spec, Section 1).
// GCC with PHAT-beta (partial whitening) weighting, band-limited to energy-bearing bins,
// sub-sample peak refinement, and absolute polarity detection.
// Offline / analysis-only: allocation allowed. No JUCE.
#pragma once
#include "Types.h"
#include <vector>

namespace alignpro {

struct TimeAlignmentSettings {
    double sampleRate    = 48000.0;
    int    fftSize       = 8192;    ///< analysis block size (power of two)
    double maxDelayMs    = 20.0;    ///< search window: lags in [-maxDelayMs, +maxDelayMs]
    /// PHAT-beta whitening exponent: 0 = plain cross-correlation, 1 = full PHAT. 0.5-0.8 recommended.
    float  phatBeta      = 0.7f;
    /// Bins whose cross-spectrum magnitude is below (peak - this) dB are excluded (band limiting).
    float  bandLimitDb   = 50.0f;
    bool   detectPolarity = true;
    enum class Interpolation { Parabolic, Sinc, PhaseSlope };
    Interpolation interpolation = Interpolation::Sinc;
    int    sincHalfWidth = 8;       ///< half-width in samples for windowed-sinc peak refinement
};

class TimeAlignmentAnalyzer {
public:
    explicit TimeAlignmentAnalyzer(TimeAlignmentSettings settings = {});

    const TimeAlignmentSettings& settings() const { return settings_; }

    /// Estimate the delay that must be applied to `target` so it aligns with `reference`.
    /// Both are mono; numSamples may be any length (shorter than fftSize inputs are zero-padded).
    /// Multiple overlapping blocks are averaged in the correlation domain for robustness.
    AlignmentResult analyze(int trackId, const float* reference, const float* target, size_t numSamples) const;

    /// Correlation function from the last analyze() call, for lags -maxLag..+maxLag
    /// (index 0 == lag -maxLag). Normalized so the peak is at most 1. Diagnostics / UI only.
    const std::vector<float>& lastCorrelation() const { return lastCorrelation_; }
    int lastMaxLagSamples() const { return lastMaxLag_; }

    /// Signed zero-lag normalized correlation coefficient (-1..1) between two equal-length signals.
    static float correlationCoefficient(const float* a, const float* b, size_t numSamples);

    /// Apply an integer+fractional delay offline (windowed-sinc), for computing correlationAfter
    /// and for the CLI. Positive delay shifts the signal later; negative advances it.
    /// Output has the same length as the input.
    static std::vector<float> applyDelayOffline(const float* in, size_t numSamples, double delaySamples, bool invertPolarity);

private:
    TimeAlignmentSettings settings_;
    mutable std::vector<float> lastCorrelation_;
    mutable int lastMaxLag_ = 0;
};

} // namespace alignpro
