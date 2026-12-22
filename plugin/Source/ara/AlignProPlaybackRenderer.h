// AlignPro ARA2 playback renderer (ARCHITECTURE.md D5).
//
// Zero-latency, capture-free rendering: for every playback region assigned to this renderer the
// audio is read straight from the ARA audio source at (song position - alignment delay). A
// negative delay (track must be advanced) therefore simply reads *later* source samples; no
// lookahead latency is reported. The fractional part of the delay is realised with a 3rd-order
// Lagrange interpolator over 4 extra samples read around the block. Polarity and the all-pass
// cascade then run through the same TrackProcessor stage as the non-ARA path (delay line at 0).
//
// RT rules: processBlock never allocates or blocks. Slots (region -> reader/chain) are rebuilt on
// the message thread under slotLock_; the audio thread try-locks and renders silence if busy.
#pragma once
#include "AlignProDocumentController.h"
#include "TrackProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <functional>
#include <memory>
#include <alignpro/SincInterpolator.h>
#include <vector>

namespace alignpro_plugin {

class AlignProPlaybackRenderer final : public juce::ARAPlaybackRenderer,
                                       private juce::ARAAudioSource::Listener,
                                       private juce::ARAPlaybackRegion::Listener,
                                       private juce::ARARegionSequence::Listener,
                                       private juce::AsyncUpdater
{
public:
    /// Largest |delay| the renderer will realise (clamped), in seconds.
    static constexpr double kMaxDelaySeconds = 1.0;

    explicit AlignProPlaybackRenderer(ARA::PlugIn::DocumentController* dc);
    ~AlignProPlaybackRenderer() override;

    // ---- host track name (ARCHITECTURE.md D5 / D1) -------------------------------------------
    /// Called on the host's main thread whenever the name derived from the assigned regions
    /// changes: region sequence name (= DAW track) > playback region name > audio source name.
    /// Set by the owning AlignProProcessor once bound (didBindToARA); it forwards to the
    /// SessionBus through MessageManager::callAsync.
    std::function<void(juce::String)> onHostNameChanged;
    /// Name currently derived from the regions (empty when the host provides none).
    juce::String hostName() const { return hostName_; }
    /// Re-derives the name from the regions; notifies when it changed (or when `force`).
    void refreshHostName(bool force = false);

    /// Live user parameters, written by the processor on the audio thread right before processBlock.
    struct LiveParams {
        bool   bypass               = false;
        double delayOverrideSamples = 0.0;
        bool   polarityInvert       = false;
        float  amount               = 0.0f;
        /// This track's own result. Preferred over the one stored on the audio source: it also
        /// covers clips added after the analysis and files shared by two tracks.
        bool   hasResult            = false;
        double resultDelaySamples   = 0.0;
        bool   resultPolarity       = false;
    };
    void setLiveParams(const LiveParams& p) noexcept { live_ = p; }
    /// Audio thread: all-pass sections belonging to LiveParams::hasResult.
    void setLiveSections(const alignpro::AllpassSection* sections, int count) noexcept;

    /// Message thread: all distinct audio sources of the assigned regions.
    std::vector<AlignProAudioSource*> audioSources() const;
    // Message thread: the raw audio of this track by song position (samples at hostRate). They use
    // private readers, so the audio thread's readers are never touched.
    juce::Range<juce::int64> timelineRange(double hostRate) const;
    bool readTimeline(double hostRate, juce::int64 from, juce::int64 length, std::vector<float>& mono) const;
    void probeTimeline(double hostRate, juce::int64 from, juce::int64 step, int count, std::vector<float>& rms) const;

    // ---- juce::ARARenderer -------------------------------------------------------------------
    void prepareToPlay(double sampleRate, int maximumSamplesPerBlock, int numChannels,
                       juce::AudioProcessor::ProcessingPrecision precision,
                       AlwaysNonRealtime alwaysNonRealtime) override;
    void releaseResources() override;
    void reset() override;
    bool processBlock(juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                      const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept override;
    using juce::ARAPlaybackRenderer::processBlock;

protected:
    // ---- ARA::PlugIn::PlaybackRenderer region assignment (host main thread) -----------------
    void didAddPlaybackRegion(ARA::PlugIn::PlaybackRegion*) noexcept override;
    void didRemovePlaybackRegion(ARA::PlugIn::PlaybackRegion*) noexcept override;

private:
    // ---- juce::ARAAudioSource::Listener (main thread) ---------------------------------------
    void didUpdateAudioSourceProperties(juce::ARAAudioSource*) override;
    void doUpdateAudioSourceContent(juce::ARAAudioSource*, juce::ARAContentUpdateScopes) override;
    void willDestroyAudioSource(juce::ARAAudioSource*) override;
    void handleAsyncUpdate() override;   ///< deferred rebuild after a source content/property change

    // ---- name listeners: regions (name / region sequence change) + region sequences (track rename)
    void didUpdatePlaybackRegionProperties(juce::ARAPlaybackRegion*) override;
    void willDestroyPlaybackRegion(juce::ARAPlaybackRegion*) override;
    void didUpdateRegionSequenceProperties(juce::ARARegionSequence*) override;
    void willDestroyRegionSequence(juce::ARARegionSequence*) override;
    void subscribeNameListeners();   ///< main thread: (re)attach to the current regions / sequences
    void unsubscribeNameListeners();
    juce::String deriveHostName() const;
    std::vector<juce::ARAPlaybackRegion*>  listenedRegions_;
    std::vector<juce::ARARegionSequence*>  listenedSequences_;
    juce::String                           hostName_;

    struct Slot {
        juce::ARAPlaybackRegion* region = nullptr;
        AlignProAudioSource*     source = nullptr;
        std::unique_ptr<juce::ARAAudioSourceReader> reader;
        std::array<TrackProcessor, 2> chain;
        AlignmentState state;
        int            appliedVersion = -1;       ///< version of the source's own state
        int            appliedLiveVersion = -1;   ///< liveSectionsVersion_ in the chain, -1 = source's
        double         ratio = 1.0;               ///< source rate / host rate
        std::unique_ptr<alignpro::SincInterpolator> lowpass;   ///< only for sources above the host rate
        bool           started = false;
        double         delay = 0.0;               ///< delay of the previous block (cross-fade source)
    };

    void rebuildSlots();      ///< message thread; takes slotLock_
    void clearSlots();        ///< message thread; caller holds slotLock_
    void renderSlot(Slot& slot, juce::AudioBuffer<float>& out, juce::int64 blockStart, int numCh) noexcept;
    /// Reads num samples of the slot at song position start, delayed by `delay`, into dst.
    bool readSlot(Slot& slot, double delay, juce::int64 start, int num, int numCh, juce::AudioBuffer<float>& dst) noexcept;

    juce::SpinLock                      slotLock_;
    std::vector<std::unique_ptr<Slot>>  slots_;
    std::vector<AlignProAudioSource*>   listenedSources_;
    juce::AudioBuffer<float>            readBuffer_;   // 2 x (maxBlock * highest ratio + taps)
    juce::AudioBuffer<float>            slotBuffer_;   // 2 x maxBlock
    juce::AudioBuffer<float>            fadeBuffer_;   // 2 x maxBlock
    std::array<alignpro::AllpassSection, TrackProcessor::kMaxSections> liveSections_ {};
    int                                 numLiveSections_ = 0;
    int                                 liveSectionsVersion_ = 0;

    double sampleRate_  = 48000.0;
    int    maxBlock_    = 0;
    int    numChannels_ = 0;
    bool   prepared_    = false;
    LiveParams live_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AlignProPlaybackRenderer)
};

} // namespace alignpro_plugin
