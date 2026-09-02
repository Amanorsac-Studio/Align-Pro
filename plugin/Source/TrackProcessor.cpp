#include "TrackProcessor.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

namespace {
int nextPowerOfTwo(int v)
{
    int p = 1;
    while (p < v) p <<= 1;
    return p;
}
} // namespace

void TrackProcessor::prepare(double sampleRate, int maxBlock, int maxLookaheadSamples)
{
    sampleRate_ = sampleRate;
    maxDelay_   = maxLookaheadSamples + (int) std::ceil(sampleRate * 0.1) + 1;
    const int size = nextPowerOfTwo(maxDelay_ + maxBlock + 1);
    ring_.assign((size_t) size, 0.0f);
    mask_ = size - 1;
    writePos_ = 0;
    currentDelay_ = targetDelay_ = std::clamp(targetDelay_, 0, maxDelay_);

    // PHASE-2: swap for alignpro::FractionalDelayLine / AllpassCascade / CorrelationMeter
    // delay_.prepare(sampleRate, maxDelay_, maxBlock);
    // allpass_.prepare(sampleRate, kMaxSections);
    // meter_.prepare(sampleRate);
}

void TrackProcessor::reset()
{
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    writePos_ = 0;
    currentDelay_ = targetDelay_;
    // PHASE-2:
    // delay_.reset(); delay_.setDelaySamplesImmediate((double) targetDelay_);
    // allpass_.reset(); meter_.reset();
}

void TrackProcessor::setDelaySamples(double delaySamples)
{
    targetDelay_ = std::clamp((int) std::lround(delaySamples), 0, maxDelay_);
    // PHASE-2: delay_.setDelaySamples(std::clamp(delaySamples, 0.0, (double) maxDelay_));
}

void TrackProcessor::setPolarityInverted(bool inverted) { polarity_ = inverted; }

void TrackProcessor::setSections(const alignpro::AllpassSection* sections, int count)
{
    numSections_ = std::clamp(count, 0, kMaxSections);
    for (int i = 0; i < numSections_; ++i)
        sections_[(size_t) i] = sections[i];
    // PHASE-2: allpass_.setSections(sections, count);
}

void TrackProcessor::setAmount(float amount)
{
    amount_ = std::clamp(amount, 0.0f, 1.0f);
    // PHASE-2: allpass_.setAmount(amount_);
}

void TrackProcessor::setBypass(bool bypassed) { bypass_ = bypassed; }

void TrackProcessor::process(float* mono, int n)
{
    if (ring_.empty())
        return;

    // Integer delay with a per-block crossfade between the old and new delay so that delay
    // changes (from a new analysis or a nudge) do not click.
    const int   oldDelay = currentDelay_;
    const int   newDelay = targetDelay_;
    const float gain     = polarity_ ? -1.0f : 1.0f;
    const bool  fade     = oldDelay != newDelay;
    const float step     = fade ? 1.0f / (float) std::max(1, n) : 0.0f;
    float t = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        ring_[(size_t) writePos_] = mono[i];
        const float a = ring_[(size_t) ((writePos_ - oldDelay) & mask_)];
        float out = a;
        if (fade)
        {
            const float b = ring_[(size_t) ((writePos_ - newDelay) & mask_)];
            t += step;
            out = a + (b - a) * t;
        }
        mono[i] = out * gain;
        writePos_ = (writePos_ + 1) & mask_;
    }
    currentDelay_ = newDelay;

    // Spectral correction: not rendered in PHASE-1. amount_/sections_/bypass_ are kept so the
    // swap below is mechanical.
    // PHASE-2: swap for alignpro::FractionalDelayLine / AllpassCascade / CorrelationMeter
    // delay_.process(mono, n);
    // if (polarity_) for (int i = 0; i < n; ++i) mono[i] = -mono[i];
    // if (! bypass_ && numSections_ > 0) allpass_.process(mono, n);
    // meter_.process(reference, mono, n);   // reference tap supplied by the SessionBus later
    (void) amount_;
    (void) bypass_;
}

} // namespace alignpro_plugin
