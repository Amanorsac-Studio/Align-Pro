// Agent B - Spectral Phase Correction (Technical Spec, Section 2; Research Report, Section 2).
// Analysis: STFT of reference + (already time-aligned, polarity-fixed) target, per-band residual
//           phase difference with coherence weighting, smoothed across frequency and time.
// Design:   cascade of first/second-order all-pass sections that rotate the out-of-phase bands
//           into alignment (phase-only: no magnitude change, no pre-ringing). STATIC per analysis.
// Render:   AllpassCascade is RT-safe; the user "amount" (0..1) scales every section's rotation.
#pragma once
#include "Types.h"
#include <vector>

namespace alignpro {

struct PhaseCorrectionSettings {
    double sampleRate     = 48000.0;
    int    fftSize        = 1024;
    int    hopSize        = 256;
    float  minFrequencyHz = 30.0f;
    float  maxFrequencyHz = 16000.0f;
    int    bandsPerOctave = 3;       ///< analysis resolution for BandPhase curves
    float  minCoherence   = 0.4f;    ///< bands below this are ignored (they are mostly bleed/noise)
    float  minRotationRad = 0.35f;   ///< ~20 degrees: smaller residuals are left alone
    int    maxSections    = 6;       ///< cap on all-pass sections per track (protects transients)
    float  maxQ           = 1.5f;    ///< cap on section Q (protects transients)
    float  frequencySmoothingOctaves = 0.5f;
};

class PhaseCorrectionAnalyzer {
public:
    explicit PhaseCorrectionAnalyzer(PhaseCorrectionSettings settings = {});
    const PhaseCorrectionSettings& settings() const { return settings_; }

    /// Measure per-band residual phase difference target-vs-reference (target must already be
    /// time-aligned and polarity-corrected) and design an all-pass cascade that reduces it.
    /// Fills sections, bandPhaseBefore, bandPhaseAfter (predicted) and phaseCorrectionCurve.
    SpectralCorrection analyze(int trackId, const float* reference, const float* target, size_t numSamples) const;

    /// Measure only (no design). Useful for meters and the CLI.
    std::vector<BandPhase> measureBandPhase(const float* reference, const float* target, size_t numSamples) const;

    /// Predicted phase response (radians) of a section cascade at the given frequency, amount 0..1.
    static float cascadePhaseAt(const std::vector<AllpassSection>& sections, float frequencyHz,
                                double sampleRate, float amount);

    /// Offline render of a cascade (allocates). Used for verification and the CLI.
    static std::vector<float> applyOffline(const std::vector<AllpassSection>& sections, const float* in,
                                           size_t numSamples, double sampleRate, float amount);

private:
    PhaseCorrectionSettings settings_;
};

/// RT-safe cascade of biquad all-pass sections. Coefficients are derived on the audio thread
/// from (frequency, Q, rotation*amount): cheap, no allocation after prepare().
class AllpassCascade {
public:
    void prepare(double sampleRate, int maxSections);
    void reset();

    /// Replace the section set. Copies into pre-allocated storage (up to maxSections). RT-safe.
    void setSections(const AllpassSection* sections, int count);
    /// User correction amount 0..1. Coefficients update with short smoothing. RT-safe.
    void setAmount(float amount);
    float amount() const { return targetAmount_; }
    int activeSections() const { return numSections_; }

    /// In-place mono processing.
    void process(float* buffer, int numSamples);

private:
    struct Biquad { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; };
    std::vector<AllpassSection> sections_;
    std::vector<Biquad> biquads_;
    int    numSections_   = 0;
    double sampleRate_    = 48000.0;
    float  currentAmount_ = 1.0f;
    float  targetAmount_  = 1.0f;
    float  amountSmooth_  = 0.0f;
    void updateCoefficients();
};

} // namespace alignpro
