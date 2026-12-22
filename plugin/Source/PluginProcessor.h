// AlignPro per-track AudioProcessor (ARCHITECTURE.md D1). One instance per track; audio is
// rendered by TrackProcessor (one per channel, sharing one alignment). Analysis is coordinated
// by the SessionBus. processBlock is allocation-free and lock-free.
#pragma once
#include "SessionBus.h"
#include "TrackProcessor.h"
// juce_audio_processors (and the juce_core it pulls in) must come before License/LicenseClient.h:
// LicenseCrypto.h includes <windows.h> directly, and juce_core's juce_BasicNativeHeaders.h is what
// defines NOMINMAX / WIN32_LEAN_AND_MEAN before any Windows header is included. Getting a raw,
// unguarded windows.h in first corrupts macros that later JUCE headers (e.g. juce_gui_extra's
// PushNotifications.h) rely on being absent, and the build fails with unrelated-looking syntax
// errors far away from this file.
#include <juce_audio_processors/juce_audio_processors.h>
#include "License/LicenseClient.h"
#if JucePlugin_Enable_ARA
#include "ara/AlignProPlaybackRenderer.h"
#endif
#include <array>
#include <atomic>
#include <vector>

namespace alignpro_plugin {

namespace ParamIDs {
    inline constexpr const char* amount           = "amount";
    inline constexpr const char* bypass           = "bypass";
    inline constexpr const char* listenBefore     = "listenBefore";
    inline constexpr const char* delayOverrideMs  = "delayOverrideMs";
    inline constexpr const char* polarityInvert   = "polarityInvert";
    inline constexpr const char* lookaheadMs      = "lookaheadMs";
    inline constexpr const char* groupSensitivity = "groupSensitivity";
    inline constexpr const char* spectralEnabled  = "spectralEnabled";
}

class AlignProProcessor final : public juce::AudioProcessor,
#if JucePlugin_Enable_ARA
                                private juce::AudioProcessorARAExtension,
#endif
                                private juce::AudioProcessorValueTreeState::Listener,
                                private SessionBus::Listener,
                                private SessionBus::CaptureSource,
                                private juce::AsyncUpdater
{
public:
    static constexpr double kCaptureSeconds   = 10.0;
    static constexpr double kMaxLookaheadMs   = 100.0;
    static constexpr int    kNumPresetSlots   = 4;

    AlignProProcessor();
    ~AlignProProcessor() override;

    // ---- AudioProcessor ------------------------------------------------------------------
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    /// Host bypass: pass-through delayed by the same lookahead so PDC stays consistent.
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    void updateTrackProperties(const TrackProperties& properties) override;

#if JucePlugin_Enable_ARA
    juce::AudioProcessorARAExtension* getARAClientExtensions() override { return this; }
    /// Hooks the playback renderer's host-name callback (ARA track names, see D5).
    void didBindToARA() noexcept override;
#endif

    // ---- plugin API used by the editor ---------------------------------------------------
    juce::AudioProcessorValueTreeState& apvts() { return apvts_; }
    int  instanceId() const { return instanceId_; }
    juce::String trackName() const { return trackName_; }
    /// True when the user typed the track name (it then wins over host-provided names).
    bool isUserNamed() const { return userNamed_; }
    /// "default" | "host" | "ara" | "user" (SessionBus::InstanceInfo::nameSource).
    juce::String hostNameSource() const { return nameSource_; }
    /// Host-provided name (VST3 track info or ARA); ignored once the user typed a name.
    void applyHostTrackName(const juce::String& name, const juce::String& source);
    /// Rename typed in the UI: goes to the SessionBus (sticky) and is persisted in the state.
    void setUserTrackName(const juce::String& name);
    /// True when the host bound this instance to ARA: audio comes from the ARA audio source,
    /// no latency is reported, and analysis reads the region content instead of the capture ring.
    bool isARAActive() const;

    /// Company-wide Amanorsac licensing (see Amanorsac Studio/Security/license-integration-for-
    /// developers.md). One client per instance, all reading/writing the same cached proof on
    /// disk. render() applies delay/polarity/phase correction only while isLicensed() is true;
    /// an unlicensed device passes audio through unchanged, same as BYPASS.
    amanorsacstudio::LicenseClient& licenseClient() { return licenseClient_; }

    /// Starts an "Align All" on the SessionBus with this instance's engine settings.
    void alignAll();
    /// Sets a parameter on every instance of the session. Message thread.
    void setSessionParameter(const char* parameterID, float value);
    /// Real (not normalised) value of a parameter.
    float parameterValue(const char* parameterID) const { return apvts_.getRawParameterValue(parameterID)->load(); }
    alignpro::EngineSettings engineSettings() const;

    // Preset slots A/B/C/D (kept in the state, not exposed in the UI) + named presets
    int  currentSlot() const { return currentSlot_; }
    void selectSlot(int slot);                 ///< stores current params in the old slot, loads the new one
    void copySlotToNext();                     ///< copy current slot into the next slot
    void resetToDefaults();
    static juce::File presetDirectory();
    /// Built-in presets, listed before the user presets. Loading one sets only the amount and
    /// spectral-enable parameters.
    struct FactoryPreset { const char* name; float amountPct; bool spectral; };
    static const std::vector<FactoryPreset>& factoryPresets();
    void loadFactoryPreset(int index);
    juce::StringArray presetNames() const;     ///< names of the XML presets on disk
    bool savePreset(const juce::String& name);
    bool loadPreset(const juce::String& name);
    juce::String currentPresetName() const { return presetName_; }
    void setCurrentPresetName(const juce::String& n) { presetName_ = n; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    /// May run on the audio thread (host automation): only sets a flag and triggers the
    /// AsyncUpdater; the SessionBus setters and setLatencySamples() run in handleAsyncUpdate().
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    /// Shared body of processBlock / processBlockBypassed (capture + delay/polarity/all-pass).
    void render(juce::AudioBuffer<float>& buffer, bool forceBypass);
    void sessionAnalysisChanged() override;
    void sessionSettingsChanged() override;   ///< mirrors the bus name / userNamed flag
    void sessionParameterRequested(const juce::String& parameterID, float value) override;
    void pullOwnResult();
    /// Hands a result (or "none" = play the track as recorded) to the audio thread.
    void applyResult(bool valid, double delayMs, bool polarity, const std::vector<alignpro::AllpassSection>& sections);
    // SessionBus::CaptureSource
    SessionBus::CaptureStatus captureStatus() const override;
    void snapshotLive(SessionBus::Capture& out) const override;
    bool offlineRange(juce::Range<juce::int64>& out) const override;
    void probeOffline(juce::int64 from, juce::int64 step, int count, std::vector<float>& rms) const override;
    bool readOffline(juce::int64 from, juce::int64 length, std::vector<float>& out) const override;
#if JucePlugin_Enable_ARA
    void pushResultToARA(const alignpro::TrackAnalysis& t);
#endif
    void storeParamsToSlot(int slot);
    void loadParamsFromSlot(int slot);
    juce::ValueTree paramsToTree() const;
    void treeToParams(const juce::ValueTree& t);
    static bool isPresetParameter(const juce::String& id);

    juce::AudioProcessorValueTreeState apvts_;
    std::atomic<float>* pAmount_           = nullptr;
    std::atomic<float>* pBypass_           = nullptr;
    std::atomic<float>* pListenBefore_     = nullptr;
    std::atomic<float>* pDelayOverrideMs_  = nullptr;
    std::atomic<float>* pPolarityInvert_   = nullptr;
    std::atomic<float>* pLookaheadMs_      = nullptr;
    std::atomic<float>* pGroupSensitivity_ = nullptr;
    std::atomic<float>* pSpectralEnabled_  = nullptr;

    int          instanceId_ = -1;
    juce::String trackName_;
    bool         userNamed_ = false;
    juce::String nameSource_ { "default" };

    // Its constructor starts an offline re-activation check and an hourly heartbeat immediately.
    // isLicensed() (a single atomic read) is what render() checks on the audio thread.
    amanorsacstudio::LicenseClient licenseClient_;

    // ---- alignment result pushed message thread -> audio thread ---------------------------
    std::atomic<bool>   hasResult_ { false };
    std::atomic<double> resultDelayMs_ { 0.0 };
    double              legacyDelaySamples_ = 0.0;          ///< 1.0.x state, waiting for the sample rate
    bool                hasLegacyDelay_ = false;
    std::atomic<bool>   resultPolarity_ { false };
    std::atomic<int>    resultVersion_ { 0 };
    int                 appliedVersion_ = -1;
    juce::SpinLock      sectionLock_;                       // tryEnter only on the audio thread
    std::array<alignpro::AllpassSection, TrackProcessor::kMaxSections> sections_ {};
    int                 numSections_ = 0;

    // ---- audio thread state ------------------------------------------------------------
    std::array<TrackProcessor, 2> channels_;
    double sampleRate_ = 48000.0;
    int    maxBlock_   = 0;         ///< block size given to prepareToPlay (larger blocks are chunked)
    int    lookaheadSamples_ = 0;
    std::atomic<bool> prepared_ { false };

    // ---- capture ring (written lock-free from processBlock) ------------------------------
    /// Held by prepareToPlay() while (re)allocating and by snapshotCapture() while copying, so
    /// a snapshot can never see a buffer that is being resized. Never taken on the audio thread.
    mutable juce::SpinLock captureLock_;
    std::vector<float>  capture_;
    std::atomic<int>    captureWritePos_ { 0 };
    std::atomic<bool>   captureFilled_ { false };
    /// Odd while the audio thread updates the ring; lets a reader get a consistent (position,
    /// song time) pair without a lock.
    std::atomic<juce::uint32> captureSeq_ { 0 };
    std::atomic<juce::int64>  captureEnd_ { 0 };      ///< song position right after the newest sample
    std::atomic<bool>         captureTimed_ { false };
    std::atomic<float>        capturePeak_ { 0.0f };

    // ---- presets --------------------------------------------------------------------------
    int currentSlot_ = 0;
    std::array<juce::ValueTree, kNumPresetSlots> slots_;
    juce::String presetName_ { "Default (80 %)" };

    JUCE_DECLARE_WEAK_REFERENCEABLE(AlignProProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AlignProProcessor)
};

} // namespace alignpro_plugin
