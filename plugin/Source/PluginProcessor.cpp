#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

namespace {
constexpr const char* kStateType   = "AlignProState";
constexpr const char* kParamsType  = "AlignProParams";
constexpr const char* kAlignType   = "LastAlignment";
constexpr const char* kSectionType = "Section";
constexpr const char* kSlotsType   = "Slots";
constexpr const char* kSlotType    = "Slot";

juce::String formatMs(float v, int) { return juce::String(v, 2) + " ms"; }
juce::String formatPct(float v, int) { return juce::String((int) std::lround(v)) + " %"; }
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout AlignProProcessor::createLayout()
{
    using namespace juce;
    using ParameterLayout = juce::AudioProcessorValueTreeState::ParameterLayout;
    ParameterLayout layout;
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamIDs::amount, 1 }, "Amount",
                                                     NormalisableRange<float>(0.0f, 100.0f, 1.0f), 80.0f,
                                                     AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction(formatPct)));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamIDs::bypass, 1 }, "Bypass", false));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamIDs::listenBefore, 1 }, "Listen Before", false));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamIDs::delayOverrideMs, 1 }, "Delay Override",
                                                     NormalisableRange<float>(-50.0f, 50.0f, 0.01f), 0.0f,
                                                     AudioParameterFloatAttributes().withLabel("ms").withStringFromValueFunction(formatMs)));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamIDs::polarityInvert, 1 }, "Invert Polarity", false));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamIDs::lookaheadMs, 1 }, "Lookahead",
                                                     NormalisableRange<float>(5.0f, (float) kMaxLookaheadMs, 1.0f), 20.0f,
                                                     AudioParameterFloatAttributes().withLabel("ms").withStringFromValueFunction(formatMs)));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamIDs::groupSensitivity, 1 }, "Group Sensitivity",
                                                     NormalisableRange<float>(0.1f, 0.9f, 0.01f), 0.45f));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamIDs::spectralEnabled, 1 }, "Spectral Correction", true));
    return layout;
}

AlignProProcessor::AlignProProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, kParamsType, createLayout())
{
    pAmount_           = apvts_.getRawParameterValue(ParamIDs::amount);
    pBypass_           = apvts_.getRawParameterValue(ParamIDs::bypass);
    pListenBefore_     = apvts_.getRawParameterValue(ParamIDs::listenBefore);
    pDelayOverrideMs_  = apvts_.getRawParameterValue(ParamIDs::delayOverrideMs);
    pPolarityInvert_   = apvts_.getRawParameterValue(ParamIDs::polarityInvert);
    pLookaheadMs_      = apvts_.getRawParameterValue(ParamIDs::lookaheadMs);
    pGroupSensitivity_ = apvts_.getRawParameterValue(ParamIDs::groupSensitivity);
    pSpectralEnabled_  = apvts_.getRawParameterValue(ParamIDs::spectralEnabled);

    for (auto* id : { ParamIDs::amount, ParamIDs::bypass, ParamIDs::listenBefore, ParamIDs::lookaheadMs })
        apvts_.addParameterListener(id, this);

    for (auto& s : slots_)
        s = paramsToTree();

    instanceId_ = SessionBus::get().registerInstance(this, sampleRate_);
    trackName_  = juce::String(SessionBus::get().instanceName(instanceId_));   // "Track N" until a host/user name arrives
    SessionBus::get().addListener(this);
}

AlignProProcessor::~AlignProProcessor()
{
    masterReference.clear();   // pending ARA name callbacks must not reach a dead processor
    cancelPendingUpdate();     // no handleAsyncUpdate() on a half-destroyed object
    SessionBus::get().removeListener(this);
    SessionBus::get().unregisterInstance(instanceId_);
    for (auto* id : { ParamIDs::amount, ParamIDs::bypass, ParamIDs::listenBefore, ParamIDs::lookaheadMs })
        apvts_.removeParameterListener(id, this);
}

// ---- audio -----------------------------------------------------------------------------------

bool AlignProProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void AlignProProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    // Host-provided values are validated, not asserted: some hosts probe with 0 / absurd values.
    if (! (sampleRate > 1000.0 && sampleRate <= 768000.0))
        sampleRate = 48000.0;
    samplesPerBlock = juce::jlimit(1, 1 << 16, samplesPerBlock);

    prepared_.store(false);   // processBlock passes audio through untouched until we are done
    sampleRate_ = sampleRate;
    maxBlock_   = samplesPerBlock;
    const int maxLookahead = (int) std::ceil(kMaxLookaheadMs * 0.001 * sampleRate);
    for (auto& ch : channels_)
    {
        ch.prepare(sampleRate, samplesPerBlock, maxLookahead);
        ch.reset();
    }
    {
        // A snapshot on the message thread must never observe the ring while it is resized.
        const juce::SpinLock::ScopedLockType lock(captureLock_);
        const auto needed = (size_t) std::ceil(kCaptureSeconds * sampleRate);
        if (capture_.size() != needed)
            capture_.assign(needed, 0.0f);       // 192 kHz x 10 s x float = 7.7 MB, once per rate
        else
            std::fill(capture_.begin(), capture_.end(), 0.0f);
        captureWritePos_.store(0);
        captureFilled_.store(false);
        captureTimed_.store(false);
        capturePeak_.store(0.0f);
    }

    lookaheadSamples_ = (int) std::lround(pLookaheadMs_->load() * 0.001 * sampleRate);
    setLatencySamples(lookaheadSamples_);
#if JucePlugin_Enable_ARA
    // ARA path: the renderer reads (position - delay) straight from the audio source, so even
    // advanced tracks need no lookahead -> zero reported latency (ARCHITECTURE.md D5).
    if (prepareToPlayForARA(sampleRate, samplesPerBlock, getMainBusNumOutputChannels(), getProcessingPrecision()))
        setLatencySamples(0);
#endif
    SessionBus::get().setInstanceSampleRate(instanceId_, sampleRate);
    appliedVersion_ = -1;   // force re-application of the result at the new rate
    if (hasLegacyDelay_)
    {
        hasLegacyDelay_ = false;   // 1.0.x projects stored samples only: convert at the real rate
        SessionBus::TrackRecord r;
        r.valid = true;
        r.alignment.delayMs = legacyDelaySamples_ * 1000.0 / sampleRate;
        r.alignment.polarityInverted = resultPolarity_.load();
        {
            const juce::SpinLock::ScopedLockType lock(sectionLock_);
            r.sections.assign(sections_.begin(), sections_.begin() + numSections_);
        }
        SessionBus::get().restoreTrack(instanceId_, r, sampleRate);
        applyResult(true, r.alignment.delayMs, r.alignment.polarityInverted, r.sections);
    }
    prepared_.store(true, std::memory_order_release);
}

void AlignProProcessor::releaseResources()
{
    prepared_.store(false);
#if JucePlugin_Enable_ARA
    releaseResourcesForARA();
#endif
}

bool AlignProProcessor::isARAActive() const
{
#if JucePlugin_Enable_ARA
    return isBoundToARA();
#else
    return false;
#endif
}

void AlignProProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    render(buffer, false);
}

void AlignProProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Same delay line (lookahead only), no alignment / polarity / all-pass: the reported latency
    // stays valid while the host bypasses us, so PDC does not jump when toggling bypass.
    render(buffer, true);
}

void AlignProProcessor::render(juce::AudioBuffer<float>& buffer, bool forceBypass)
{
    // RT contract: no allocation, no blocking lock, no SessionBus call, no juce::String.
    juce::ScopedNoDenormals noDenormals;
    const int numCh = std::min(buffer.getNumChannels(), 2);
    const int n     = buffer.getNumSamples();
    if (n <= 0 || ! prepared_.load(std::memory_order_acquire) || capture_.empty())
        return;   // not prepared (or a host probing with an empty buffer): leave the audio alone

#if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        // Hand the live user parameters to the renderer (same thread), then let it replace the
        // buffer with the aligned region content. No capture: analysis reads the ARA source.
        if (auto* renderer = getPlaybackRenderer<AlignProPlaybackRenderer>())
        {
            AlignProPlaybackRenderer::LiveParams p;
            p.bypass               = forceBypass || pBypass_->load() > 0.5f || pListenBefore_->load() > 0.5f
                                    || (! ALIGNPRO_FORCE_LICENSED && ! licenseClient_.isLicensed());
            p.delayOverrideSamples = (double) pDelayOverrideMs_->load() * 0.001 * sampleRate_;
            p.polarityInvert       = pPolarityInvert_->load() > 0.5f;
            p.amount               = pSpectralEnabled_->load() > 0.5f ? pAmount_->load() * 0.01f : 0.0f;
            p.hasResult          = hasResult_.load(std::memory_order_relaxed);
            p.resultDelaySamples = resultDelayMs_.load(std::memory_order_relaxed) * 0.001 * sampleRate_;
            p.resultPolarity     = resultPolarity_.load(std::memory_order_relaxed);
            renderer->setLiveParams(p);
            if (const int version = resultVersion_.load(std::memory_order_acquire); version != appliedVersion_)
            {
                juce::SpinLock::ScopedTryLockType tryLock(sectionLock_);
                if (tryLock.isLocked())
                {
                    renderer->setLiveSections(sections_.data(), numSections_);
                    appliedVersion_ = version;
                }
            }
        }
        processBlockForARA(buffer, isRealtime(), getPlayHead());
        return;
    }
#endif

    // ---- capture (mono mix) into the ring, lock-free ----------------------------------------
    // Only while the transport runs: hosts keep calling us after stop, and ten seconds of silence
    // would otherwise replace the performance before the user reaches ALIGN ALL.
    bool capture = true, timed = false;
    juce::int64 songPos = 0;
    if (auto* transport = getPlayHead())
        if (const auto pos = transport->getPosition())
        {
            capture = pos->getIsPlaying() || pos->getIsRecording();
            if (const auto t = pos->getTimeInSamples())
            {
                songPos = *t;
                timed   = true;
            }
        }
    if (capture)
    {
        captureSeq_.fetch_add(1, std::memory_order_acq_rel);
        float peak = capturePeak_.load(std::memory_order_relaxed);
        const int size = (int) capture_.size();
        int pos = captureWritePos_.load(std::memory_order_relaxed);
        const float scale = 1.0f / (float) std::max(1, numCh);
        for (int i = 0; i < n; ++i)
        {
            float mix = 0.0f;
            for (int c = 0; c < numCh; ++c)
                mix += buffer.getReadPointer(c)[i];
            capture_[(size_t) pos] = mix * scale;
            peak = std::max(peak, std::abs(mix * scale));
            if (++pos >= size)
            {
                pos = 0;
                captureFilled_.store(true, std::memory_order_relaxed);
            }
        }
        captureWritePos_.store(pos, std::memory_order_release);
        capturePeak_.store(peak, std::memory_order_relaxed);
        captureEnd_.store(songPos + n, std::memory_order_relaxed);
        captureTimed_.store(timed, std::memory_order_relaxed);
        captureSeq_.fetch_add(1, std::memory_order_release);
    }

    // ---- parameters -> render settings --------------------------------------------------------
    // Licensing (Amanorsac Studio/Security/AmanorsacLicenseIntegrationStandard.md): an unlicensed
    // device folds into the same "bypass" path as the user's own BYPASS toggle - audio passes
    // through delayed by the reported lookahead only, no alignment/polarity/phase correction, no
    // dialog on the audio thread. isLicensed() is a single atomic read (see LicenseClient.h).
    // ALIGNPRO_FORCE_LICENSED (ALIGNPRO_TEST_BUILD_NO_LICENSE, plugin/CMakeLists.txt) is a
    // compile-time 0/1 constant, so this whole term is dead-code-eliminated in a normal build.
    const bool bypass = forceBypass || pBypass_->load() > 0.5f || pListenBefore_->load() > 0.5f
                       || (! ALIGNPRO_FORCE_LICENSED && ! licenseClient_.isLicensed());
    lookaheadSamples_ = (int) std::lround(pLookaheadMs_->load() * 0.001 * sampleRate_);
    double delay = (double) lookaheadSamples_;
    bool polarity = false;
    float amount = 0.0f;
    if (! bypass)
    {
        delay += resultDelayMs_.load(std::memory_order_relaxed) * 0.001 * sampleRate_
               + (double) pDelayOverrideMs_->load() * 0.001 * sampleRate_;
        polarity = resultPolarity_.load(std::memory_order_relaxed) != (pPolarityInvert_->load() > 0.5f);
        amount = pSpectralEnabled_->load() > 0.5f ? pAmount_->load() * 0.01f : 0.0f;
    }
    delay = std::max(0.0, delay);

    const int version = resultVersion_.load(std::memory_order_acquire);
    if (version != appliedVersion_)
    {
        juce::SpinLock::ScopedTryLockType tryLock(sectionLock_);
        if (tryLock.isLocked())
        {
            for (auto& ch : channels_)
                ch.setSections(sections_.data(), numSections_);
            appliedVersion_ = version;
        }
    }

    // Blocks larger than the prepared size (some hosts do that) are processed in chunks so the
    // delay line never sees more samples than its scratch space was sized for.
    for (int c = 0; c < numCh; ++c)
    {
        auto& ch = channels_[(size_t) c];
        ch.setDelaySamples(delay);
        ch.setPolarityInverted(polarity);
        ch.setAmount(amount);
        ch.setBypass(bypass);
        float* data = buffer.getWritePointer(c);
        for (int done = 0; done < n; done += maxBlock_)
            ch.process(data + done, std::min(maxBlock_, n - done));
    }
    for (int c = numCh; c < buffer.getNumChannels(); ++c)
        buffer.clear(c, 0, n);
}

#if JucePlugin_Enable_ARA
void AlignProProcessor::pushResultToARA(const alignpro::TrackAnalysis& t)
{
    auto* renderer = getPlaybackRenderer<AlignProPlaybackRenderer>();
    if (renderer == nullptr)
        return;
    AlignmentState s;
    s.valid            = t.trackId >= 0;
    s.delaySamples     = t.alignment.delayMs * 0.001 * sampleRate_;
    s.polarityInverted = t.alignment.polarityInverted;
    s.numSections      = std::min((int) t.correction.sections.size(), TrackProcessor::kMaxSections);
    for (int i = 0; i < s.numSections; ++i)
        s.sections[(size_t) i] = t.correction.sections[(size_t) i];

    // Every region this instance renders comes from the same track: store the result on each of
    // its audio sources (that is what gets archived with the ARA document).
    for (auto* source : renderer->audioSources())
    {
        if (source->getAlignment() == s)
            continue;   // unchanged: do not make the host re-render or mark the project dirty
        source->setAlignment(s);
        for (auto* mod : source->getAudioModifications())
            for (auto* region : mod->getPlaybackRegions())
                region->notifyContentChanged(juce::ARAContentUpdateScopes::samplesAreAffected(), true);
    }
}
#endif

SessionBus::CaptureStatus AlignProProcessor::captureStatus() const
{
    SessionBus::CaptureStatus s;
    juce::Range<juce::int64> range;
    if (offlineRange(range))
    {
        s.ara = true;
        s.seconds = (float) ((double) range.getLength() / sampleRate_);
        s.hasSignal = ! range.isEmpty();
        return s;
    }
    s.seconds   = captureFilled_.load() ? (float) kCaptureSeconds : (float) (captureWritePos_.load() / sampleRate_);
    s.hasSignal = capturePeak_.load() > 1.0e-4f;
    return s;
}

bool AlignProProcessor::offlineRange(juce::Range<juce::int64>& out) const
{
    out = {};
#if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        if (auto* renderer = getPlaybackRenderer<AlignProPlaybackRenderer>())
            out = renderer->timelineRange(sampleRate_);
        return true;
    }
#endif
    return false;
}

void AlignProProcessor::probeOffline(juce::int64 from, juce::int64 step, int count, std::vector<float>& rms) const
{
    juce::ignoreUnused(from, step, count, rms);
#if JucePlugin_Enable_ARA
    if (auto* renderer = getPlaybackRenderer<AlignProPlaybackRenderer>())
        renderer->probeTimeline(sampleRate_, from, step, count, rms);
#endif
}

bool AlignProProcessor::readOffline(juce::int64 from, juce::int64 length, std::vector<float>& out) const
{
    juce::ignoreUnused(from, length, out);
#if JucePlugin_Enable_ARA
    if (auto* renderer = getPlaybackRenderer<AlignProPlaybackRenderer>())
        return renderer->readTimeline(sampleRate_, from, length, out);
#endif
    return false;
}

void AlignProProcessor::snapshotLive(SessionBus::Capture& out) const
{
    // Called off the audio thread by the SessionBus. Copies oldest -> newest while the audio
    // thread keeps writing; captureLock_ only excludes prepareToPlay() reallocating the ring.
    const juce::SpinLock::ScopedLockType lock(captureLock_);
    const int size = (int) capture_.size();
    out = {};
    if (size == 0)
        return;
    int  pos = 0;
    bool filled = false;
    juce::int64 end = 0;
    for (int attempt = 0; attempt < 1000; ++attempt)
    {
        const auto seq = captureSeq_.load(std::memory_order_acquire);
        pos       = juce::jlimit(0, size - 1, captureWritePos_.load(std::memory_order_acquire));
        filled    = captureFilled_.load();
        end       = captureEnd_.load();
        out.timed = captureTimed_.load();
        if ((seq & 1u) == 0 && captureSeq_.load(std::memory_order_acquire) == seq)
            break;
        juce::Thread::yield();
    }
    if (filled)
    {
        // The oldest quarter second may be overwritten while we copy: leave it out.
        const int skip = std::min(size / 4, (int) (0.25 * sampleRate_));
        out.samples.resize((size_t) (size - skip));
        for (int i = 0; i < size - skip; ++i)
            out.samples[(size_t) i] = capture_[(size_t) ((pos + skip + i) % size)];
    }
    else
        out.samples.assign(capture_.begin(), capture_.begin() + pos);
    out.start = end - (juce::int64) out.samples.size();
}

// ---- parameters / session ---------------------------------------------------------------------

void AlignProProcessor::parameterChanged(const juce::String&, float)
{
    // APVTS calls this synchronously on the thread that changed the parameter, which is the
    // audio thread under host automation. setLatencySamples() (host restart) and the SessionBus
    // setters (mutex + callAsync) are not RT-safe, so everything is deferred; the current values
    // are re-read from the atomics in handleAsyncUpdate(). triggerAsyncUpdate() reuses a
    // pre-allocated message (JUCE's documented RT-safe pattern).
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        triggerAsyncUpdate();
}

void AlignProProcessor::handleAsyncUpdate()
{
    auto& bus = SessionBus::get();
    bus.setAmount(pAmount_->load() * 0.01f);
    bus.setBypass(pBypass_->load() > 0.5f);
    bus.setListenBefore(pListenBefore_->load() > 0.5f);
    if (! isARAActive())
    {
        const int latency = (int) std::lround(pLookaheadMs_->load() * 0.001 * sampleRate_);
        if (latency != getLatencySamples())
            setLatencySamples(latency);
    }
}

alignpro::EngineSettings AlignProProcessor::engineSettings() const
{
    alignpro::EngineSettings s;
    s.time.sampleRate  = sampleRate_;
    s.time.maxDelayMs  = (double) pLookaheadMs_->load();
    if (isARAActive())   // no latency to pay for in ARA: always look far enough for a room mic
        s.time.maxDelayMs = std::max(s.time.maxDelayMs, 40.0);
    s.phase.sampleRate = sampleRate_;
    // Analysis blocks keep their length in time at high rates and always hold the search window.
    while (s.time.fftSize < 131072
           && ((double) s.time.fftSize < 0.16 * sampleRate_ || (double) s.time.fftSize < 0.004 * s.time.maxDelayMs * sampleRate_))
        s.time.fftSize *= 2;
    s.correctionAmount = pAmount_->load() * 0.01f;
    s.grouping.correlationThreshold = pGroupSensitivity_->load();
    s.enableSpectralCorrection = pSpectralEnabled_->load() > 0.5f;
    return s;
}

void AlignProProcessor::alignAll()
{
    // Every instance needs the lookahead the search used, or it could not realise its result.
    setSessionParameter(ParamIDs::lookaheadMs, pLookaheadMs_->load());
    SessionBus::get().requestAlignAll(engineSettings());
}

void AlignProProcessor::setSessionParameter(const char* parameterID, float value)
{
    SessionBus::get().broadcastParameter(parameterID, value);
}

void AlignProProcessor::sessionParameterRequested(const juce::String& parameterID, float value)
{
    auto* p = apvts_.getParameter(parameterID);
    if (p == nullptr)
        return;
    const float v = p->convertTo0to1(value);
    if (std::abs(p->getValue() - v) < 1.0e-6f)
        return;
    p->beginChangeGesture();
    p->setValueNotifyingHost(v);
    p->endChangeGesture();
}

void AlignProProcessor::sessionAnalysisChanged() { pullOwnResult(); }

void AlignProProcessor::applyResult(bool valid, double delayMs, bool polarity,
                                    const std::vector<alignpro::AllpassSection>& sections)
{
    // Stage into a local POD array first so the lock the audio thread try-locks is held for a
    // plain fixed-size copy only.
    std::array<alignpro::AllpassSection, TrackProcessor::kMaxSections> staged {};
    const int count = std::min((int) sections.size(), TrackProcessor::kMaxSections);
    std::copy_n(sections.begin(), count, staged.begin());
    {
        const juce::SpinLock::ScopedLockType lock(sectionLock_);
        sections_    = staged;
        numSections_ = count;
    }
    resultDelayMs_.store(delayMs);
    resultPolarity_.store(polarity);
    hasResult_.store(valid);
    resultVersion_.fetch_add(1, std::memory_order_release);
}

void AlignProProcessor::pullOwnResult()
{
    if (hasLegacyDelay_)
        return;   // not in the session yet (prepareToPlay adds it)
    alignpro::TrackAnalysis t;
    const bool valid = SessionBus::get().getTrackAnalysis(instanceId_, t);
    if (! valid)
    {
        if (! hasResult_.load())
            return;      // never had a result: nothing to take back
        t = {};          // session was reset: play the track as recorded again
    }
    applyResult(valid, t.alignment.delayMs, t.alignment.polarityInverted, t.correction.sections);
#if JucePlugin_Enable_ARA
    if (isBoundToARA())
        pushResultToARA(t);
#endif
}

void AlignProProcessor::updateTrackProperties(const TrackProperties& properties)
{
    // Host-provided name (VST3 IInfoListener: Cubase / Nuendo / Reaper; AU / AAX equivalents).
    if (properties.name.has_value())
        applyHostTrackName(*properties.name, "host");
}

void AlignProProcessor::applyHostTrackName(const juce::String& name, const juce::String& source)
{
    // Only applied while the user has not typed a name of their own (the bus enforces it too).
    const auto trimmed = name.trim();
    if (trimmed.isEmpty() || userNamed_)
        return;
    trackName_  = trimmed;
    nameSource_ = source;
    SessionBus::get().setInstanceName(instanceId_, trimmed.toStdString(), false, source.toStdString());
}

#if JucePlugin_Enable_ARA
void AlignProProcessor::didBindToARA() noexcept
{
    juce::AudioProcessorARAExtension::didBindToARA();
    // The renderer exists from now on; its regions arrive afterwards. Every name change it sees
    // (host main thread) is forwarded to the bus on the message thread; a WeakReference guards
    // against the processor going away first.
    if (auto* renderer = getPlaybackRenderer<AlignProPlaybackRenderer>())
    {
        juce::WeakReference<AlignProProcessor> weak(this);
        renderer->onHostNameChanged = [weak](juce::String name)
        {
            juce::MessageManager::callAsync([weak, name]
            {
                if (weak != nullptr)
                    weak->applyHostTrackName(name, "ara");
            });
        };
        renderer->refreshHostName(true);
    }
}
#endif

void AlignProProcessor::setUserTrackName(const juce::String& name)
{
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return;
    trackName_  = trimmed;
    userNamed_  = true;
    nameSource_ = "user";
    SessionBus::get().setInstanceName(instanceId_, trimmed.toStdString(), true);
}

void AlignProProcessor::sessionSettingsChanged()
{
    // Another instance's editor may have renamed this track (or an undo reverted a rename):
    // keep the local mirror in step so getStateInformation persists what the user sees.
    auto& bus = SessionBus::get();
    const auto name = juce::String(bus.instanceName(instanceId_));
    if (name.isNotEmpty())
        trackName_ = name;
    userNamed_  = bus.isUserNamed(instanceId_);
    nameSource_ = juce::String(bus.nameSource(instanceId_));
}

// ---- state ---------------------------------------------------------------------------------------

juce::ValueTree AlignProProcessor::paramsToTree() const
{
    juce::ValueTree t(kSlotType);
    for (auto* p : getParameters())
        if (auto* wid = dynamic_cast<juce::RangedAudioParameter*>(p))
            t.setProperty(wid->paramID, wid->convertFrom0to1(wid->getValue()), nullptr);
    return t;
}

bool AlignProProcessor::isPresetParameter(const juce::String& id)
{
    // Bypass, Before / After and the per-track offsets belong to a mix, not to a preset.
    return id == ParamIDs::amount || id == ParamIDs::spectralEnabled || id == ParamIDs::lookaheadMs
        || id == ParamIDs::groupSensitivity;
}

void AlignProProcessor::treeToParams(const juce::ValueTree& t)
{
    if (! t.isValid())
        return;
    for (auto* p : getParameters())
        if (auto* wid = dynamic_cast<juce::RangedAudioParameter*>(p))
            if (t.hasProperty(wid->paramID))
                wid->setValueNotifyingHost(wid->convertTo0to1((float) (double) t.getProperty(wid->paramID)));
}

void AlignProProcessor::storeParamsToSlot(int slot)
{
    if (slot >= 0 && slot < kNumPresetSlots)
        slots_[(size_t) slot] = paramsToTree();
}

void AlignProProcessor::loadParamsFromSlot(int slot)
{
    if (slot >= 0 && slot < kNumPresetSlots)
        treeToParams(slots_[(size_t) slot]);
}

void AlignProProcessor::selectSlot(int slot)
{
    slot = juce::jlimit(0, kNumPresetSlots - 1, slot);
    if (slot == currentSlot_)
        return;
    storeParamsToSlot(currentSlot_);
    currentSlot_ = slot;
    loadParamsFromSlot(slot);
}

void AlignProProcessor::copySlotToNext()
{
    storeParamsToSlot(currentSlot_);
    const int next = (currentSlot_ + 1) % kNumPresetSlots;
    slots_[(size_t) next] = slots_[(size_t) currentSlot_].createCopy();
}

void AlignProProcessor::resetToDefaults()
{
    for (auto* p : getParameters())
        if (auto* wid = dynamic_cast<juce::RangedAudioParameter*>(p))
            setSessionParameter(wid->paramID.toRawUTF8(), wid->convertFrom0to1(wid->getDefaultValue()));
    presetName_ = factoryPresets().front().name;
}

juce::File AlignProProcessor::presetDirectory()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
               .getChildFile("AlignPro").getChildFile("Presets");
}

const std::vector<AlignProProcessor::FactoryPreset>& AlignProProcessor::factoryPresets()
{
    static const std::vector<FactoryPreset> presets {
        { "Default (80 %)",                      80.0f,  true  },
        { "Tight Punch (90 %, spectral on)",     90.0f,  true  },
        { "Natural Multi-Mic (55 %)",            55.0f,  true  },
        { "Maximum Coherence (100 %)",          100.0f,  true  },
        { "Time & Polarity Only (spectral off)", 80.0f,  false },
    };
    return presets;
}

void AlignProProcessor::loadFactoryPreset(int index)
{
    const auto& presets = factoryPresets();
    if (index < 0 || index >= (int) presets.size())
        return;
    const auto& fp = presets[(size_t) index];
    setSessionParameter(ParamIDs::amount, fp.amountPct);
    setSessionParameter(ParamIDs::spectralEnabled, fp.spectral ? 1.0f : 0.0f);
    presetName_ = fp.name;
}

juce::StringArray AlignProProcessor::presetNames() const
{
    juce::StringArray names;
    for (const auto& f : presetDirectory().findChildFiles(juce::File::findFiles, false, "*.alignpro"))
        names.add(f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

bool AlignProProcessor::savePreset(const juce::String& name)
{
    if (name.isEmpty())
        return false;
    auto dir = presetDirectory();
    dir.createDirectory();
    auto tree = paramsToTree();
    for (int i = tree.getNumProperties(); --i >= 0;)
        if (const auto id = tree.getPropertyName(i); ! isPresetParameter(id.toString()))
            tree.removeProperty(id, nullptr);
    tree.setProperty("name", name, nullptr);
    std::unique_ptr<juce::XmlElement> xml(tree.createXml());
    if (xml == nullptr)
        return false;
    const bool ok = xml->writeTo(dir.getChildFile(juce::File::createLegalFileName(name) + ".alignpro"));
    if (ok)
        presetName_ = name;
    return ok;
}

bool AlignProProcessor::loadPreset(const juce::String& name)
{
    auto file = presetDirectory().getChildFile(juce::File::createLegalFileName(name) + ".alignpro");
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (xml == nullptr)
        return false;
    const auto tree = juce::ValueTree::fromXml(*xml);
    for (int i = 0; i < tree.getNumProperties(); ++i)
        if (const auto id = tree.getPropertyName(i).toString(); isPresetParameter(id))
            if (auto* p = apvts_.getParameter(id))
            {
                const auto v = (float) (double) tree.getProperty(id);
                if (std::isfinite(v))
                    setSessionParameter(id.toRawUTF8(), p->convertFrom0to1(p->convertTo0to1(v)));
            }
    presetName_ = name;
    return true;
}

void AlignProProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::ValueTree state(kStateType);
    state.setProperty("presetName", presetName_, nullptr);
    state.setProperty("trackName", trackName_, nullptr);
    state.setProperty("userNamed", userNamed_, nullptr);
    state.addChild(apvts_.copyState(), -1, nullptr);

    if (const auto r = SessionBus::get().describeTrack(instanceId_); r.valid)
    {
        juce::ValueTree align(kAlignType);
        align.setProperty("delayMs", r.alignment.delayMs, nullptr);
        align.setProperty("delaySamples", r.alignment.delayMs * 0.001 * sampleRate_, nullptr);   // read by 1.0.x
        align.setProperty("polarity", r.alignment.polarityInverted, nullptr);
        align.setProperty("score", r.alignment.correlationScore, nullptr);
        align.setProperty("before", r.alignment.correlationBefore, nullptr);
        align.setProperty("after", r.alignment.correlationAfter, nullptr);
        align.setProperty("groupUid", juce::String(r.groupUid), nullptr);
        align.setProperty("groupName", juce::String(r.groupName), nullptr);
        align.setProperty("isReference", r.isReference, nullptr);
        align.setProperty("manualReference", r.manualReference, nullptr);
        for (const auto& s : r.sections)
        {
            juce::ValueTree sec(kSectionType);
            sec.setProperty("f", s.frequencyHz, nullptr);
            sec.setProperty("q", s.q, nullptr);
            sec.setProperty("order", s.order, nullptr);
            sec.setProperty("rot", s.rotationRad, nullptr);
            align.addChild(sec, -1, nullptr);
        }
        state.addChild(align, -1, nullptr);
    }

    storeParamsToSlot(currentSlot_);
    juce::ValueTree slots(kSlotsType);
    slots.setProperty("current", currentSlot_, nullptr);
    for (auto& s : slots_)
        slots.addChild(s.createCopy(), -1, nullptr);
    state.addChild(slots, -1, nullptr);

    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml != nullptr)
        copyXmlToBinary(*xml, destData);
}

void AlignProProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    // May arrive before prepareToPlay() and, in some hosts, on a non-message thread: nothing
    // here touches the UI; SessionBus calls are mutex-protected and notify through the
    // (guarded) async queue; parameter changes go through the deferred handleAsyncUpdate().
    if (data == nullptr || sizeInBytes <= 0)
        return;
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml == nullptr)
        return;
    auto state = juce::ValueTree::fromXml(*xml);
    if (! state.hasType(kStateType))
        return;

    presetName_ = state.getProperty("presetName", factoryPresets().front().name).toString();
    if (presetName_ == "Default")
        presetName_ = factoryPresets().front().name;   // pre-factory-preset sessions
    if ((bool) state.getProperty("userNamed", false))
    {
        const auto saved = state.getProperty("trackName", "").toString().trim();
        if (saved.isNotEmpty())
            setUserTrackName(saved);   // restored user name wins over whatever the host sends later
    }
    if (auto params = state.getChildWithName(kParamsType); params.isValid())
        apvts_.replaceState(params);

    {
        const auto align = state.getChildWithName(kAlignType);
        // Values come from a file: never let a damaged one reach the audio thread.
        auto number = [](const juce::ValueTree& t, const char* id, double fallback, double lo, double hi)
        {
            const double v = (double) t.getProperty(id, fallback);
            return std::isfinite(v) ? juce::jlimit(lo, hi, v) : fallback;
        };
        SessionBus::TrackRecord r;
        r.valid = align.isValid();
        for (const auto& sec : align)
        {
            if ((int) r.sections.size() >= TrackProcessor::kMaxSections)
                break;
            alignpro::AllpassSection s;
            s.frequencyHz = (float) number(sec, "f", 1000.0, 10.0, 96000.0);
            s.q           = (float) number(sec, "q", 0.707, 0.1, 10.0);
            s.order       = juce::jlimit(1, 2, (int) sec.getProperty("order", 2));
            s.rotationRad = (float) number(sec, "rot", 0.0, -7.0, 7.0);
            r.sections.push_back(s);
        }
        r.alignment.delayMs           = number(align, "delayMs", 0.0, -1000.0, 1000.0);
        r.alignment.polarityInverted  = (bool) align.getProperty("polarity", false);
        r.alignment.correlationScore  = (float) number(align, "score", 0.0, 0.0, 1.0);
        r.alignment.correlationBefore = (float) number(align, "before", 0.0, -1.0, 1.0);
        r.alignment.correlationAfter  = (float) number(align, "after", 0.0, -1.0, 1.0);
        r.groupUid        = align.getProperty("groupUid", "").toString().substring(0, 64).toStdString();
        r.groupName       = align.getProperty("groupName", "").toString().substring(0, 64).toStdString();
        r.isReference     = (bool) align.getProperty("isReference", false);
        r.manualReference = (bool) align.getProperty("manualReference", false);

        hasLegacyDelay_ = r.valid && ! align.hasProperty("delayMs");
        if (hasLegacyDelay_)
        {
            legacyDelaySamples_ = number(align, "delaySamples", 0.0, -200000.0, 200000.0);
            hasLegacyDelay_ = std::abs(legacyDelaySamples_) > 0.0 || r.alignment.polarityInverted || ! r.sections.empty();
            r.valid = hasLegacyDelay_;
        }
        if (hasLegacyDelay_ && prepared_.load())
        {
            r.alignment.delayMs = legacyDelaySamples_ * 1000.0 / sampleRate_;
            hasLegacyDelay_ = false;
        }
        if (! hasLegacyDelay_)
            SessionBus::get().restoreTrack(instanceId_, r, sampleRate_);
        applyResult(r.valid, r.alignment.delayMs, r.alignment.polarityInverted, r.sections);
    }

    if (auto slots = state.getChildWithName(kSlotsType); slots.isValid())
    {
        currentSlot_ = juce::jlimit(0, kNumPresetSlots - 1, (int) slots.getProperty("current", 0));
        int i = 0;
        for (const auto& s : slots)
            if (i < kNumPresetSlots)
                slots_[(size_t) i++] = s.createCopy();
    }
}

juce::AudioProcessorEditor* AlignProProcessor::createEditor()
{
    return new AlignProEditor(*this);
}

} // namespace alignpro_plugin

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new alignpro_plugin::AlignProProcessor();
}
