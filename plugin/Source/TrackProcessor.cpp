#include "TrackProcessor.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

void TrackProcessor::prepare(double sampleRate, int maxBlock, int maxLookaheadSamples)
{
    sampleRate_ = sampleRate;
    maxDelay_   = maxLookaheadSamples + (int) std::ceil(sampleRate * 0.1) + 1;
    delay_.prepare(sampleRate, maxDelay_, maxBlock);
    allpass_.prepare(sampleRate, kMaxSections);
    prepared_ = true;
}

void TrackProcessor::reset()
{
    if (! prepared_)
        return;
    delay_.reset();
    allpass_.reset();
}

void TrackProcessor::setDelaySamples(double delaySamples)
{
    if (prepared_)
        delay_.setDelaySamples(std::clamp(delaySamples, 0.0, (double) maxDelay_));
}

void TrackProcessor::setPolarityInverted(bool inverted) { polarity_ = inverted; }

void TrackProcessor::setSections(const alignpro::AllpassSection* sections, int count)
{
    numSections_ = std::clamp(count, 0, kMaxSections);
    if (prepared_)
        allpass_.setSections(sections, numSections_);
}

void TrackProcessor::setAmount(float amount)
{
    if (prepared_)
        allpass_.setAmount(std::clamp(amount, 0.0f, 1.0f));
}

void TrackProcessor::setBypass(bool bypassed) { bypass_ = bypassed; }

void TrackProcessor::process(float* mono, int n)
{
    if (! prepared_ || n <= 0)
        return;
    delay_.process(mono, n);
    if (polarity_)
        for (int i = 0; i < n; ++i)
            mono[i] = -mono[i];
    if (! bypass_ && numSections_ > 0)
        allpass_.process(mono, n);
}

} // namespace alignpro_plugin
