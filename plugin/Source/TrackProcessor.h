// TrackProcessor - the ONLY place in the plugin that touches real-time DSP objects.
// Owns the per-channel render chain: delay line -> polarity -> all-pass cascade.
//
// PHASE-1 (this file): a self-contained integer-sample delay + polarity pass-through so the
// plugin links before the DSP modules land. The all-pass cascade and the correlation meter are
// not rendered yet.
//
// PHASE-2: swap for alignpro::FractionalDelayLine / AllpassCascade / CorrelationMeter.
//   The intended calls are written out in comments inside TrackProcessor.cpp; the public
//   interface of this class does not change.
//
// RT rules: after prepare(), nothing here allocates, locks or does I/O.
#pragma once
#include <alignpro/Types.h>
#include <array>
#include <vector>

namespace alignpro_plugin {

class TrackProcessor {
public:
    static constexpr int kMaxSections = 8;

    /// Allocates. maxLookaheadSamples is the largest lookahead (= reported latency) the plugin
    /// will ever use; the delay line is sized for lookahead + 100 ms of positive delay.
    void prepare(double sampleRate, int maxBlock, int maxLookaheadSamples);
    void reset();

    /// Total delay in samples to apply (lookahead + alignment delay), >= 0. RT-safe.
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
    int    currentDelaySamples() const { return currentDelay_; }

private:
    // ---- PHASE-1 minimal integer delay ring ---------------------------------------------
    std::vector<float> ring_;
    int   mask_          = 0;
    int   writePos_      = 0;
    int   currentDelay_  = 0;
    int   targetDelay_   = 0;
    int   maxDelay_      = 0;
    bool  polarity_      = false;
    bool  bypass_        = false;
    float amount_        = 1.0f;
    double sampleRate_   = 48000.0;
    std::array<alignpro::AllpassSection, kMaxSections> sections_ {};
    int   numSections_   = 0;

    // PHASE-2: swap for alignpro::FractionalDelayLine / AllpassCascade / CorrelationMeter
    // alignpro::FractionalDelayLine delay_;
    // alignpro::AllpassCascade      allpass_;
    // alignpro::CorrelationMeter    meter_;
};

} // namespace alignpro_plugin
