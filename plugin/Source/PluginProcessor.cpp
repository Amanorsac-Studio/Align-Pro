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

    instanceId_ = SessionBus::get().registerInstance([this](std::vector<float>& out) { snapshotCapture(out); }, sampleRate_);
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
            renderer->setLiveParams(p);
        }
        processBlockForARA(buffer, isRealtime(), getPlayHead());
        return;
    }
#endif

    // ---- capture (mono mix) into the ring, lock-free ----------------------------------------
    {
        const int size = (int) capture_.size();
        int pos = captureWritePos_.load(std::memory_order_relaxed);
        const float scale = 1.0f / (float) std::max(1, numCh);
        for (int i = 0; i < n; ++i)
        {
            float mix = 0.0f;
            for (int c = 0; c < numCh; ++c)
                mix += buffer.getReadPointer(c)[i];
            capture_[(size_t) pos] = mix * scale;
            if (++pos >= size)
            {
                pos = 0;
                captureFilled_.store(true, std::memory_order_relaxed);
            }
        }
        captureWritePos_.store(pos, std::memory_order_release);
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
        delay += resultDelaySamples_.load(std::memory_order_relaxed)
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
bool AlignProProcessor::snapshotARASource(std::vector<float>& out) const
{
    // Message thread (SessionBus::requestAlignAll runs the snapshot on the caller's thread).
    // A private reader is created here so the RT reader in the renderer is never touched.
    auto* renderer = getPlaybackRenderer<AlignProPlaybackRenderer>();
    if (renderer == nullptr)
        return false;
    auto* source = renderer->primaryAudioSource();
    if (source == nullptr || ! source->isSampleAccessEnabled())
        return false;

    juce::ARAAudioSourceReader reader(source);
    const juce::int64 start  = renderer->primaryRegionStartInSource();
    const juce::int64 maxLen = (juce::int64) std::llround(SessionBus::kMaxCaptureSeconds * source->getSampleRate());
    const juce::int64 length = std::min<juce::int64>(maxLen, std::max<juce::int64>(0, source->getSampleCount() - start));
    if (length <= 0)
        return false;

    const int numCh = std::max(1, (int) source->getChannelCount());
    juce::AudioBuffer<float> block(numCh, 65536);
    out.assign((size_t) length, 0.0f);
    const float scale = 1.0f / (float) numCh;
    for (juce::int64 pos = 0; pos < length;)
    {
        const int chunk = (int) std::min<juce::int64>(block.getNumSamples(), length - pos);
        if (! reader.read(block.getArrayOfWritePointers(), numCh, start + pos, chunk))
            return false;
        for (int c = 0; c < numCh; ++c)
        {
            const float* src = block.getReadPointer(c);
            float* dst = out.data() + pos;
            for (int i = 0; i < chunk; ++i)
                dst[i] += src[i] * scale;
        }
        pos += chunk;
    }
    return true;
}

void AlignProProcessor::pushResultToARA(const alignpro::TrackAnalysis& t)
{
    auto* renderer = getPlaybackRenderer<AlignProPlaybackRenderer>();
    if (renderer == nullptr)
        return;
    AlignmentState s;
    s.valid            = true;
    s.delaySamples     = t.alignment.delaySamples;
    s.polarityInverted = t.alignment.polarityInverted;
    s.numSections      = std::min((int) t.correction.sections.size(), TrackProcessor::kMaxSections);
    for (int i = 0; i < s.numSections; ++i)
        s.sections[(size_t) i] = t.correction.sections[(size_t) i];

    // Every region this instance renders comes from the same track: store the result on each of
    // its audio sources (that is what gets archived with the ARA document).
    for (auto* source : renderer->audioSources())
    {
        source->setAlignment(s);
        for (auto* mod : source->getAudioModifications())
            for (auto* region : mod->getPlaybackRegions())
                region->notifyContentChanged(juce::ARAContentUpdateScopes::samplesAreAffected(), true);
    }
}
#endif

void AlignProProcessor::snapshotCapture(std::vector<float>& out) const
{
#if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        if (! snapshotARASource(out))
            out.clear();
        return;
    }
#endif
    // Called off the audio thread by the SessionBus. Copies oldest -> newest. The audio thread
    // keeps writing meanwhile (a few samples at the seam may be torn: irrelevant for analysis);
    // captureLock_ only excludes prepareToPlay() reallocating the ring under us.
    const juce::SpinLock::ScopedLockType lock(captureLock_);
    const int size = (int) capture_.size();
    if (size == 0)
    {
        out.clear();
        return;
    }
    const int pos = juce::jlimit(0, size, captureWritePos_.load(std::memory_order_acquire));
    if (captureFilled_.load())
    {
        out.resize((size_t) size);
        std::copy(capture_.begin() + pos, capture_.end(), out.begin());
        std::copy(capture_.begin(), capture_.begin() + pos, out.begin() + (size - pos));
    }
    else
    {
        out.assign(capture_.begin(), capture_.begin() + pos);
    }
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
    s.phase.sampleRate = sampleRate_;
    s.grouping.correlationThreshold = pGroupSensitivity_->load();
    s.enableSpectralCorrection = pSpectralEnabled_->load() > 0.5f;
    return s;
}

void AlignProProcessor::alignAll()
{
    SessionBus::get().requestAlignAll(engineSettings());
}

void AlignProProcessor::sessionAnalysisChanged() { pullOwnResult(); }

void AlignProProcessor::pullOwnResult()
{
    alignpro::TrackAnalysis t;
    if (! SessionBus::get().getTrackAnalysis(instanceId_, t))
        return;
    // Stage into a local POD array first so the lock the audio thread try-locks is held for a
    // plain fixed-size copy only.
    std::array<alignpro::AllpassSection, TrackProcessor::kMaxSections> staged {};
    const int count = std::min((int) t.correction.sections.size(), TrackProcessor::kMaxSections);
    for (int i = 0; i < count; ++i)
        staged[(size_t) i] = t.correction.sections[(size_t) i];
    {
        const juce::SpinLock::ScopedLockType lock(sectionLock_);
        sections_    = staged;
        numSections_ = count;
    }
    resultDelaySamples_.store(t.alignment.delaySamples);
    resultPolarity_.store(t.alignment.polarityInverted);
    resultVersion_.fetch_add(1, std::memory_order_release);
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
            wid->setValueNotifyingHost(wid->getDefaultValue());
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
    if (auto* p = apvts_.getParameter(ParamIDs::amount))
        p->setValueNotifyingHost(p->convertTo0to1(fp.amountPct));
    if (auto* p = apvts_.getParameter(ParamIDs::spectralEnabled))
        p->setValueNotifyingHost(fp.spectral ? 1.0f : 0.0f);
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
    treeToParams(juce::ValueTree::fromXml(*xml));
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

    juce::ValueTree align(kAlignType);
    align.setProperty("delaySamples", resultDelaySamples_.load(), nullptr);
    align.setProperty("polarity", resultPolarity_.load(), nullptr);
    std::array<alignpro::AllpassSection, TrackProcessor::kMaxSections> staged {};
    int count = 0;
    {
        const juce::SpinLock::ScopedLockType lock(sectionLock_);   // short: POD copy only
        staged = sections_;
        count  = numSections_;
    }
    for (int i = 0; i < count; ++i)
    {
        const auto& s = staged[(size_t) i];
        juce::ValueTree sec(kSectionType);
        sec.setProperty("f", s.frequencyHz, nullptr);
        sec.setProperty("q", s.q, nullptr);
        sec.setProperty("order", s.order, nullptr);
        sec.setProperty("rot", s.rotationRad, nullptr);
        align.addChild(sec, -1, nullptr);
    }
    state.addChild(align, -1, nullptr);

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

    if (auto align = state.getChildWithName(kAlignType); align.isValid())
    {
        // ValueTree property reads allocate: parse into a local array, then a short locked copy.
        std::array<alignpro::AllpassSection, TrackProcessor::kMaxSections> staged {};
        int count = 0;
        for (const auto& sec : align)
        {
            if (count >= TrackProcessor::kMaxSections)
                break;
            alignpro::AllpassSection s;
            s.frequencyHz = (float) (double) sec.getProperty("f", 1000.0);
            s.q           = (float) (double) sec.getProperty("q", 0.707);
            s.order       = (int) sec.getProperty("order", 2);
            s.rotationRad = (float) (double) sec.getProperty("rot", 0.0);
            staged[(size_t) count++] = s;
        }
        {
            const juce::SpinLock::ScopedLockType lock(sectionLock_);
            sections_    = staged;
            numSections_ = count;
        }
        resultDelaySamples_.store((double) align.getProperty("delaySamples", 0.0));
        resultPolarity_.store((bool) align.getProperty("polarity", false));
        resultVersion_.fetch_add(1, std::memory_order_release);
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
