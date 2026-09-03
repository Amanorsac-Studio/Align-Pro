#include "AlignProPlaybackRenderer.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

namespace {
/// 3rd-order Lagrange interpolation over nodes {-1, 0, 1, 2} evaluated at t in [0, 1].
/// Writes out[i] from in[i .. i+3] (in must hold n + 3 samples).
void lagrangeRead(const float* in, float* out, int n, float t) noexcept
{
    const float cm1 = -t * (t - 1.0f) * (t - 2.0f) / 6.0f;
    const float c0  = (t + 1.0f) * (t - 1.0f) * (t - 2.0f) / 2.0f;
    const float c1  = -(t + 1.0f) * t * (t - 2.0f) / 2.0f;
    const float c2  = (t + 1.0f) * t * (t - 1.0f) / 6.0f;
    for (int i = 0; i < n; ++i)
        out[i] = cm1 * in[i] + c0 * in[i + 1] + c1 * in[i + 2] + c2 * in[i + 3];
}
} // namespace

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

AlignProAudioSource* AlignProPlaybackRenderer::primaryAudioSource() const
{
    const auto& regions = getPlaybackRegions();
    if (regions.empty())
        return nullptr;
    return regions.front()->getAudioModification()->getAudioSource<AlignProAudioSource>();
}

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

juce::int64 AlignProPlaybackRenderer::primaryRegionStartInSource() const
{
    const auto& regions = getPlaybackRegions();
    if (regions.empty())
        return 0;
    return std::max<juce::int64>(0, regions.front()->getStartInAudioModificationSamples());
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
        readBuffer_.setSize(2, maxBlock_ + 3, false, true, false);
        slotBuffer_.setSize(2, maxBlock_, false, true, false);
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

    for (auto* region : getPlaybackRegions())
    {
        auto* source = region->getAudioModification()->getAudioSource<AlignProAudioSource>();
        if (source == nullptr)
            continue;
        auto slot    = std::make_unique<Slot>();
        slot->region = region;
        slot->source = source;
        slot->reader = std::make_unique<juce::ARAAudioSourceReader>(source);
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
}

// ---- rendering (audio thread) ----------------------------------------------------------------

bool AlignProPlaybackRenderer::processBlock(juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                                            const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept
{
    juce::ignoreUnused(realtime);
    const int n = buffer.getNumSamples();
    buffer.clear();

    const juce::SpinLock::ScopedTryLockType lock(slotLock_);
    if (! lock.isLocked() || ! prepared_ || n <= 0 || n > maxBlock_)
        return true;     // silence while slots are being rebuilt (never block the audio thread)
    if (! positionInfo.getIsPlaying())
        return true;

    const juce::int64 blockStart = positionInfo.getTimeInSamples().orFallback(0);
    const int numCh = std::min(buffer.getNumChannels(), 2);
    for (auto& slot : slots_)
        renderSlot(*slot, buffer, blockStart, numCh);
    return true;
}

void AlignProPlaybackRenderer::renderSlot(Slot& slot, juce::AudioBuffer<float>& out, juce::int64 blockStart, int numCh) noexcept
{
    if (slot.region == nullptr || slot.source == nullptr || slot.reader == nullptr || ! slot.reader->isValid())
        return;
    // Only same-rate sources are rendered (documented gap: no sample-rate conversion).
    if (! juce::exactlyEqual((double) slot.source->getSampleRate(), sampleRate_))
        return;

    const int n = out.getNumSamples();
    const auto blockRange    = juce::Range<juce::int64>::withStartAndLength(blockStart, n);
    const auto playbackRange = slot.region->getSampleRange(sampleRate_, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
    const auto renderRange   = blockRange.getIntersectionWith(playbackRange);
    if (renderRange.isEmpty())
        return;
    const juce::int64 modOffset = slot.region->getStartInAudioModificationSamples() - playbackRange.getStart();

    // ---- pick up a new alignment result (lock-free; retried next block if the writer is busy) ----
    const int version = slot.source->version();
    if (version != slot.appliedVersion && slot.source->tryCopyAlignment(slot.state))
    {
        slot.appliedVersion = version;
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
        delay    = (slot.state.valid ? slot.state.delaySamples : 0.0) + live_.delayOverrideSamples;
        polarity = (slot.state.valid && slot.state.polarityInverted) != live_.polarityInvert;
        amount   = live_.amount;
    }
    const double maxDelay = kMaxDelaySeconds * sampleRate_;
    delay = std::clamp(delay, -maxDelay, maxDelay);

    // Output sample i is source sample (renderStart + modOffset + i - delay). Split the delay into
    // an integer part (read position) and a fraction (Lagrange). A negative delay simply reads
    // later source samples: no latency is needed for advancing a track.
    const auto   dInt = (juce::int64) std::floor(delay);
    const double frac = delay - (double) dInt;
    const int    num  = (int) renderRange.getLength();
    const int    startInBuffer = (int) (renderRange.getStart() - blockStart);
    const juce::int64 readStart = renderRange.getStart() + modOffset - dInt - 2;

    if (! slot.reader->read(&readBuffer_, 0, num + 3, readStart, true, true))
        return;     // sample access not granted (or reader busy): leave silence

    for (int c = 0; c < numCh; ++c)
    {
        const float* rb  = readBuffer_.getReadPointer(std::min(c, 1));
        float*       dst = slotBuffer_.getWritePointer(c);
        lagrangeRead(rb, dst, num, (float) (1.0 - frac));

        auto& ch = slot.chain[(size_t) c];
        ch.setDelaySamples(0.0);
        ch.setPolarityInverted(polarity);
        ch.setAmount(amount);
        ch.setBypass(bypass);
        ch.process(dst, num);
        out.addFrom(c, startInBuffer, slotBuffer_, c, 0, num);
    }
}

} // namespace alignpro_plugin
