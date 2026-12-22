#include "AlignProPlaybackRenderer.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

using Sinc = alignpro::SincInterpolator;

AlignProPlaybackRenderer::AlignProPlaybackRenderer(ARA::PlugIn::DocumentController* dc)
    : juce::ARAPlaybackRenderer(dc)
{
}

AlignProPlaybackRenderer::~AlignProPlaybackRenderer()
{
    cancelPendingUpdate();
    unsubscribeNameListeners();
    const juce::SpinLock::ScopedLockType lock(slotLock_);
    clearSlots();
}

// ---- host track name -------------------------------------------------------------------------

juce::String AlignProPlaybackRenderer::deriveHostName() const
{
    // Priority per region: region sequence (= the DAW track) > playback region > audio source.
    // The first region that yields a name wins (all regions of one instance sit on one track).
    auto fromProperty = [](const ARA::PlugIn::OptionalProperty<ARA::ARAUtf8String>& p) -> juce::String
    {
        const char* s = p;
        return s != nullptr ? juce::String::fromUTF8(s).trim() : juce::String();
    };
    juce::String regionName, sourceName;
    for (auto* region : getPlaybackRegions())
    {
        if (auto* seq = region->getRegionSequence())
            if (auto n = fromProperty(seq->getName()); n.isNotEmpty())
                return n;
        if (regionName.isEmpty())
            regionName = fromProperty(region->getName());
        if (sourceName.isEmpty())
            if (auto* mod = region->getAudioModification())
                if (auto* src = mod->getAudioSource())
                    sourceName = fromProperty(src->getName());
    }
    return regionName.isNotEmpty() ? regionName : sourceName;
}

void AlignProPlaybackRenderer::refreshHostName(bool force)
{
    const auto name = deriveHostName();
    if (! force && name == hostName_)
        return;
    hostName_ = name;
    if (name.isNotEmpty() && onHostNameChanged)
        onHostNameChanged(name);
}

void AlignProPlaybackRenderer::subscribeNameListeners()
{
    unsubscribeNameListeners();
    for (auto* region : getPlaybackRegions())
    {
        region->addListener(this);
        listenedRegions_.push_back(region);
        if (auto* seq = region->getRegionSequence())
            if (std::find(listenedSequences_.begin(), listenedSequences_.end(), seq) == listenedSequences_.end())
            {
                seq->addListener(this);
                listenedSequences_.push_back(seq);
            }
    }
    refreshHostName();
}

void AlignProPlaybackRenderer::unsubscribeNameListeners()
{
    for (auto* r : listenedRegions_)
        r->removeListener(this);
    listenedRegions_.clear();
    for (auto* s : listenedSequences_)
        s->removeListener(this);
    listenedSequences_.clear();
}

void AlignProPlaybackRenderer::didUpdatePlaybackRegionProperties(juce::ARAPlaybackRegion*)
{
    subscribeNameListeners();   // the region may have moved to another track (region sequence)
}

void AlignProPlaybackRenderer::willDestroyPlaybackRegion(juce::ARAPlaybackRegion* region)
{
    region->removeListener(this);
    listenedRegions_.erase(std::remove(listenedRegions_.begin(), listenedRegions_.end(), region), listenedRegions_.end());
}

void AlignProPlaybackRenderer::didUpdateRegionSequenceProperties(juce::ARARegionSequence*)
{
    refreshHostName();   // the user renamed the DAW track
}

void AlignProPlaybackRenderer::willDestroyRegionSequence(juce::ARARegionSequence* seq)
{
    seq->removeListener(this);
    listenedSequences_.erase(std::remove(listenedSequences_.begin(), listenedSequences_.end(), seq), listenedSequences_.end());
}

// ---- message-thread accessors used by the processor ----------------------------------------

std::vector<AlignProAudioSource*> AlignProPlaybackRenderer::audioSources() const
{
    std::vector<AlignProAudioSource*> out;
    for (auto* region : getPlaybackRegions())
    {
        auto* src = region->getAudioModification()->getAudioSource<AlignProAudioSource>();
        if (src != nullptr && std::find(out.begin(), out.end(), src) == out.end())
            out.push_back(src);
    }
    return out;
}

juce::Range<juce::int64> AlignProPlaybackRenderer::timelineRange(double hostRate) const
{
    juce::Range<juce::int64> all;
    for (auto* region : getPlaybackRegions())
    {
        const auto r = region->getSampleRange(hostRate, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
        if (! r.isEmpty())
            all = all.isEmpty() ? r : all.getUnionWith(r);
    }
    return all;
}

bool AlignProPlaybackRenderer::readTimeline(double hostRate, juce::int64 from, juce::int64 length,
                                            std::vector<float>& mono) const
{
    mono.assign((size_t) std::max<juce::int64>(0, length), 0.0f);
    bool any = false;
    const juce::Range<juce::int64> wanted(from, from + length);
    for (auto* region : getPlaybackRegions())
    {
        auto* source = region->getAudioModification()->getAudioSource<AlignProAudioSource>();
        if (source == nullptr || ! source->isSampleAccessEnabled())
            continue;
        const auto range = region->getSampleRange(hostRate, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
        const auto part  = range.getIntersectionWith(wanted);
        if (part.isEmpty())
            continue;
        juce::ARAAudioSourceReader reader(source);
        if (! reader.isValid())
            continue;
        const double ratio = source->getSampleRate() / hostRate;
        const bool sameRate = std::abs(ratio - 1.0) < 1.0e-9;
        std::unique_ptr<Sinc> own;
        if (ratio > 1.0 && ! sameRate)
            own = std::make_unique<Sinc>(1.0 / ratio);
        const auto& sinc = own != nullptr ? *own : Sinc::fullBand();
        const int numCh = std::max(1, (int) source->getChannelCount());
        const int chunkOut = 32768;
        juce::AudioBuffer<float> block(numCh, (int) std::ceil(chunkOut * ratio) + Sinc::kTaps + 2);
        for (auto pos = part.getStart(); pos < part.getEnd(); pos += chunkOut)
        {
            const int num = (int) std::min<juce::int64>(chunkOut, part.getEnd() - pos);
            const double first = (double) region->getStartInAudioModificationSamples() + (double) (pos - range.getStart()) * ratio;
            const auto base = (juce::int64) std::floor(first);
            const int need = (int) std::ceil(num * ratio) + Sinc::kTaps + 2;
            if (! reader.read(block.getArrayOfWritePointers(), numCh, base - Sinc::kBefore, need))
                continue;
            for (int c = 1; c < numCh; ++c)
                block.addFrom(0, 0, block, c, 0, need);
            const float* x = block.getReadPointer(0) + Sinc::kBefore;
            float* dst = mono.data() + (pos - from);
            const float gain = 1.0f / (float) numCh;
            for (int i = 0; i < num; ++i)
            {
                if (sameRate) { dst[i] += x[i] * gain; continue; }
                const double p = first - (double) base + i * ratio;
                const int ip = (int) p;
                dst[i] += sinc.read(x + ip, p - ip) * gain;
            }
            any = true;
        }
    }
    return any;
}

void AlignProPlaybackRenderer::probeTimeline(double hostRate, juce::int64 from, juce::int64 step, int count,
                                             std::vector<float>& rms) const
{
    constexpr int kProbe = 4096;
    juce::AudioBuffer<float> block;
    for (auto* region : getPlaybackRegions())
    {
        auto* source = region->getAudioModification()->getAudioSource<AlignProAudioSource>();
        if (source == nullptr || ! source->isSampleAccessEnabled())
            continue;
        const auto range = region->getSampleRange(hostRate, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
        const double ratio = source->getSampleRate() / hostRate;
        juce::ARAAudioSourceReader reader(source);
        if (! reader.isValid())
            continue;
        const int numCh = std::max(1, (int) source->getChannelCount());
        block.setSize(numCh, kProbe, false, false, true);
        for (int k = 0; k < count; ++k)
        {
            // several short looks per step, so a hit between two probes is not missed
            for (int sub = 0; sub < 4; ++sub)
            {
                const auto pos = from + step * k + step * sub / 4;
                if (! range.contains(pos))
                    continue;
                const auto src = (juce::int64) ((double) region->getStartInAudioModificationSamples() + (double) (pos - range.getStart()) * ratio);
                if (reader.read(block.getArrayOfWritePointers(), numCh, src, kProbe))
                    rms[(size_t) k] = std::max(rms[(size_t) k], block.getRMSLevel(0, 0, kProbe));
            }
        }
    }
}

// ---- lifecycle -------------------------------------------------------------------------------

void AlignProPlaybackRenderer::prepareToPlay(double sampleRate, int maximumSamplesPerBlock, int numChannels,
                                             juce::AudioProcessor::ProcessingPrecision precision,
                                             AlwaysNonRealtime alwaysNonRealtime)
{
    juce::ignoreUnused(precision, alwaysNonRealtime);
    {
        const juce::SpinLock::ScopedLockType lock(slotLock_);
        sampleRate_  = sampleRate;
        maxBlock_    = std::max(1, maximumSamplesPerBlock);
        numChannels_ = std::clamp(numChannels, 1, 2);
        slotBuffer_.setSize(2, maxBlock_, false, true, false);
        fadeBuffer_.setSize(2, maxBlock_, false, true, false);
        Sinc::fullBand();   // build the shared table off the audio thread
        prepared_ = true;
    }
    rebuildSlots();
}

void AlignProPlaybackRenderer::releaseResources()
{
    const juce::SpinLock::ScopedLockType lock(slotLock_);
    clearSlots();
    prepared_ = false;
}

void AlignProPlaybackRenderer::reset()
{
    const juce::SpinLock::ScopedLockType lock(slotLock_);
    for (auto& slot : slots_)
        for (auto& ch : slot->chain)
            ch.reset();
}

void AlignProPlaybackRenderer::didAddPlaybackRegion(ARA::PlugIn::PlaybackRegion*) noexcept
{
    rebuildSlots();
    subscribeNameListeners();
}

void AlignProPlaybackRenderer::didRemovePlaybackRegion(ARA::PlugIn::PlaybackRegion*) noexcept
{
    rebuildSlots();
    subscribeNameListeners();
}

void AlignProPlaybackRenderer::didUpdateAudioSourceProperties(juce::ARAAudioSource*)
{
    // The reader invalidates itself when sample count / rate / channels change: rebuild.
    triggerAsyncUpdate();
}

void AlignProPlaybackRenderer::doUpdateAudioSourceContent(juce::ARAAudioSource*, juce::ARAContentUpdateScopes scopes)
{
    if (scopes.affectSamples())
        triggerAsyncUpdate();
}

void AlignProPlaybackRenderer::willDestroyAudioSource(juce::ARAAudioSource* audioSource)
{
    const juce::SpinLock::ScopedLockType lock(slotLock_);
    slots_.erase(std::remove_if(slots_.begin(), slots_.end(),
                                [audioSource](const std::unique_ptr<Slot>& s) { return s->source == audioSource; }),
                 slots_.end());
    auto it = std::find(listenedSources_.begin(), listenedSources_.end(), audioSource);
    if (it != listenedSources_.end())
    {
        (*it)->removeListener(this);
        listenedSources_.erase(it);
    }
}

void AlignProPlaybackRenderer::handleAsyncUpdate() { rebuildSlots(); }

void AlignProPlaybackRenderer::clearSlots()
{
    slots_.clear();
    for (auto* src : listenedSources_)
        src->removeListener(this);
    listenedSources_.clear();
}

void AlignProPlaybackRenderer::rebuildSlots()
{
    const juce::SpinLock::ScopedLockType lock(slotLock_);
    clearSlots();
    if (! prepared_)
        return;

    double maxRatio = 1.0;
    for (auto* region : getPlaybackRegions())
    {
        auto* source = region->getAudioModification()->getAudioSource<AlignProAudioSource>();
        if (source == nullptr)
            continue;
        auto slot    = std::make_unique<Slot>();
        slot->region = region;
        slot->source = source;
        slot->reader = std::make_unique<juce::ARAAudioSourceReader>(source);
        slot->ratio  = source->getSampleRate() > 0.0 ? source->getSampleRate() / sampleRate_ : 1.0;
        if (slot->ratio > 1.0 + 1.0e-9)
            slot->lowpass = std::make_unique<Sinc>(1.0 / slot->ratio);
        maxRatio = std::max(maxRatio, slot->ratio);
        for (auto& ch : slot->chain)
        {
            ch.prepare(sampleRate_, maxBlock_, 0);
            ch.setDelaySamples(0.0);
            ch.reset();
        }
        if (std::find(listenedSources_.begin(), listenedSources_.end(), source) == listenedSources_.end())
        {
            source->addListener(this);
            listenedSources_.push_back(source);
        }
        slots_.push_back(std::move(slot));
    }
    readBuffer_.setSize(2, (int) std::ceil(maxBlock_ * maxRatio) + Sinc::kTaps + 4, false, true, false);
}

// ---- rendering (audio thread) ----------------------------------------------------------------

bool AlignProPlaybackRenderer::processBlock(juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                                            const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept
{
    juce::ignoreUnused(realtime);
    const int n = buffer.getNumSamples();
    buffer.clear();

    const juce::SpinLock::ScopedTryLockType lock(slotLock_);
    if (! lock.isLocked() || ! prepared_ || n <= 0)
        return true;     // silence while slots are being rebuilt (never block the audio thread)
    if (! positionInfo.getIsPlaying())
        return true;

    const juce::int64 blockStart = positionInfo.getTimeInSamples().orFallback(0);
    const int numCh = std::min(buffer.getNumChannels(), 2);
    // some hosts send blocks larger than announced: render them in pieces
    for (int done = 0; done < n; done += maxBlock_)
    {
        juce::AudioBuffer<float> part(buffer.getArrayOfWritePointers(), numCh, done, std::min(maxBlock_, n - done));
        for (auto& slot : slots_)
            renderSlot(*slot, part, blockStart + done, numCh);
    }
    return true;
}

void AlignProPlaybackRenderer::renderSlot(Slot& slot, juce::AudioBuffer<float>& out, juce::int64 blockStart, int numCh) noexcept
{
    if (slot.region == nullptr || slot.source == nullptr || slot.reader == nullptr || ! slot.reader->isValid())
        return;
    const int n = out.getNumSamples();
    const auto blockRange    = juce::Range<juce::int64>::withStartAndLength(blockStart, n);
    const auto playbackRange = slot.region->getSampleRange(sampleRate_, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
    const auto renderRange   = blockRange.getIntersectionWith(playbackRange);
    if (renderRange.isEmpty())
        return;

    // ---- pick up a new alignment result (lock-free; retried next block if the writer is busy) ----
    const int version = slot.source->version();
    const bool stateChanged = version != slot.appliedVersion && slot.source->tryCopyAlignment(slot.state);
    if (stateChanged)
        slot.appliedVersion = version;
    if (live_.hasResult)
    {
        if (slot.appliedLiveVersion != liveSectionsVersion_)
        {
            slot.appliedLiveVersion = liveSectionsVersion_;
            for (auto& ch : slot.chain)
                ch.setSections(liveSections_.data(), numLiveSections_);
        }
    }
    else if (stateChanged || slot.appliedLiveVersion != -1)
    {
        slot.appliedLiveVersion = -1;
        for (auto& ch : slot.chain)
            ch.setSections(slot.state.sections.data(), slot.state.numSections);
    }

    // ---- effective render settings ---------------------------------------------------------
    const bool bypass = live_.bypass;
    double delay  = 0.0;
    bool polarity = false;
    float amount  = 0.0f;
    if (! bypass)
    {
        delay    = (live_.hasResult ? live_.resultDelaySamples : slot.state.valid ? slot.state.delaySamples : 0.0)
                 + live_.delayOverrideSamples;
        polarity = (live_.hasResult ? live_.resultPolarity : slot.state.valid && slot.state.polarityInverted)
                != live_.polarityInvert;
        amount   = live_.amount;
    }
    const double maxDelay = kMaxDelaySeconds * sampleRate_;
    delay = std::clamp(delay, -maxDelay, maxDelay);

    const int num = (int) renderRange.getLength();
    const int startInBuffer = (int) (renderRange.getStart() - blockStart);
    if (! readSlot(slot, delay, renderRange.getStart(), num, numCh, slotBuffer_))
        return;     // sample access not granted (or reader busy): leave silence

    // A changed delay (new result, Before / After, nudge) is cross-faded over the block.
    if (slot.started && std::abs(delay - slot.delay) > 1.0e-6
        && readSlot(slot, slot.delay, renderRange.getStart(), num, numCh, fadeBuffer_))
        for (int c = 0; c < numCh; ++c)
        {
            float* a = slotBuffer_.getWritePointer(c);
            const float* b = fadeBuffer_.getReadPointer(c);
            for (int i = 0; i < num; ++i)
                a[i] = b[i] + (a[i] - b[i]) * (float) (i + 1) / (float) num;
        }
    slot.delay = delay;

    for (int c = 0; c < numCh; ++c)
    {
        auto& ch = slot.chain[(size_t) c];
        ch.setDelaySamples(0.0);
        ch.setPolarityInverted(polarity);
        ch.setAmount(amount);
        ch.setBypass(bypass);
        if (! slot.started)
            ch.reset();     // start in the final state instead of fading into it
        ch.process(slotBuffer_.getWritePointer(c), num);
        out.addFrom(c, startInBuffer, slotBuffer_, c, 0, num);
    }
    slot.started = true;
}

bool AlignProPlaybackRenderer::readSlot(Slot& slot, double delay, juce::int64 start, int num, int numCh,
                                        juce::AudioBuffer<float>& dst) noexcept
{
    // Output sample i is the source at (start - regionStart + i - delay) * ratio + regionOffset. A
    // negative delay simply reads later source samples: advancing a track needs no latency. Files
    // recorded at another rate than the project are resampled here.
    const auto regionStart = slot.region->getSampleRange(sampleRate_, juce::ARAPlaybackRegion::IncludeHeadAndTail::no).getStart();
    const double first = (double) slot.region->getStartInAudioModificationSamples()
                       + ((double) (start - regionStart) - delay) * slot.ratio;
    const auto base = (juce::int64) std::floor(first);
    const int need = std::min(readBuffer_.getNumSamples(), (int) std::ceil(num * slot.ratio) + Sinc::kTaps + 2);
    if (! slot.reader->read(&readBuffer_, 0, need, base - Sinc::kBefore, true, true))
        return false;

    const auto& sinc = slot.lowpass != nullptr ? *slot.lowpass : Sinc::fullBand();
    const bool sameRate = std::abs(slot.ratio - 1.0) < 1.0e-9;
    float coeffs[Sinc::kTaps];
    if (sameRate)
        sinc.coefficients(first - (double) base, coeffs);
    for (int c = 0; c < numCh; ++c)
    {
        const float* x = readBuffer_.getReadPointer(std::min(c, 1)) + Sinc::kBefore;
        float* out = dst.getWritePointer(c);
        for (int i = 0; i < num; ++i)
        {
            if (sameRate)
            {
                float acc = 0.0f;
                for (int k = 0; k < Sinc::kTaps; ++k)
                    acc += x[i + k - Sinc::kBefore] * coeffs[k];
                out[i] = acc;
                continue;
            }
            const double p = first - (double) base + i * slot.ratio;
            const int ip = (int) p;
            out[i] = sinc.read(x + ip, p - ip);
        }
    }
    return true;
}

void AlignProPlaybackRenderer::setLiveSections(const alignpro::AllpassSection* sections, int count) noexcept
{
    numLiveSections_ = std::clamp(count, 0, TrackProcessor::kMaxSections);
    std::copy_n(sections, numLiveSections_, liveSections_.begin());
    ++liveSectionsVersion_;
}

} // namespace alignpro_plugin
