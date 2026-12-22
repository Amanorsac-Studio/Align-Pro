// TrackProcessor - the ONLY place in the plugin that touches real-time DSP objects.
// Owns the per-channel render chain: fractional delay -> polarity -> all-pass cascade.
// RT rules: after prepare(), nothing here allocates, locks or does I/O.
#pragma once
#include <alignpro/FractionalDelay.h>
#include <alignpro/PhaseCorrection.h>
#include <alignpro/Types.h>
#include <vector>

namespace alignpro_plugin {

class TrackProcessor {
public:
    static constexpr int kMaxSections = 8;

    /// Allocates. maxLookaheadSamples is the largest lookahead (= reported latency) the plugin
    /// will ever use; the delay line is sized for lookahead + 100 ms of positive delay.
    void prepare(double sampleRate, int maxBlock, int maxLookaheadSamples);
    void reset();

    /// Total delay in samples to apply (lookahead + alignment delay), >= 0, fractional. RT-safe.
    void setDelaySamples(double delaySamples);
    void setPolarityInverted(bool inverted);
    /// Copies up to kMaxSections all-pass sections into pre-allocated storage. RT-safe.
    void setSections(const alignpro::AllpassSection* sections, int count);
    /// User correction amount 0..1 (scales all-pass rotation only). RT-safe.
    void setAmount(float amount);
    /// When bypassed the spectral correction is skipped; the delay/polarity stage still runs so
    /// the caller controls latency compensation by choosing the delay it passes in.
    void setBypass(bool bypassed);

    /// In-place mono processing. RT-safe.
    void process(float* mono, int n);

    double sampleRate() const { return sampleRate_; }
    int    maxDelaySamples() const { return maxDelay_; }
    double currentDelaySamples() const { return delay_.currentDelaySamples(); }

private:
    alignpro::FractionalDelayLine delay_;
    alignpro::AllpassCascade      allpass_;
    int    maxDelay_    = 0;
    bool   polarity_    = false;
    bool   bypass_      = false;
    int    numSections_ = 0;
    float  sign_        = 1.0f;     ///< smoothed polarity gain
    float  wet_         = 0.0f;     ///< smoothed all-pass on/off mix
    float  step_        = 0.005f;   ///< per-sample step of both (about 5 ms end to end)
    std::vector<float> dry_;
    bool   prepared_    = false;
    double sampleRate_  = 48000.0;
};

} // namespace alignpro_plugin
