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
    dry_.assign((size_t) std::max(1, maxBlock), 0.0f);
    step_ = (float) (1.0 / (0.005 * std::max(1.0, sampleRate)));
    prepared_ = true;
}

void TrackProcessor::reset()
{
    if (! prepared_)
        return;
    delay_.reset();
    allpass_.reset();
    sign_ = polarity_ ? -1.0f : 1.0f;
    wet_  = ! bypass_ && numSections_ > 0 ? 1.0f : 0.0f;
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

    const float sign = polarity_ ? -1.0f : 1.0f;
    if (sign_ != sign)
        for (int i = 0; i < n; ++i)
        {
            sign_ = sign > sign_ ? std::min(sign, sign_ + 2.0f * step_) : std::max(sign, sign_ - 2.0f * step_);
            mono[i] *= sign_;
        }
    else if (polarity_)
        for (int i = 0; i < n; ++i)
            mono[i] = -mono[i];

    // The all-pass stage is faded in and out so bypass and Before / After never click.
    const float wet = ! bypass_ && numSections_ > 0 ? 1.0f : 0.0f;
    if (wet_ == wet)
    {
        if (wet > 0.0f)
            allpass_.process(mono, n);
        return;
    }
    if (wet_ == 0.0f)
        allpass_.reset();
    const int m = std::min(n, (int) dry_.size());
    std::copy(mono, mono + m, dry_.begin());
    allpass_.process(mono, n);
    for (int i = 0; i < m; ++i)
    {
        wet_ = wet > wet_ ? std::min(wet, wet_ + step_) : std::max(wet, wet_ - step_);
        mono[i] = dry_[(size_t) i] + (mono[i] - dry_[(size_t) i]) * wet_;
    }
    if (n > m)
        wet_ = wet;
}

} // namespace alignpro_plugin
