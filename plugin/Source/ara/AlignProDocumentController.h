// AlignPro ARA2 document controller (ARCHITECTURE.md D5). Compiled only when the ARA SDK is
// available (JucePlugin_Enable_ARA). Model extension: every ARA audio source carries the
// alignment result (delay, polarity, all-pass sections) that the playback renderer applies and
// that is persisted in the host's ARA document archive.
#pragma once
#include "TrackProcessor.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>

namespace alignpro_plugin {

/// Alignment result attached to an ARA audio source. POD so the RT thread can copy it.
struct AlignmentState {
    bool   valid            = false;
    double delaySamples     = 0.0;    ///< positive = delay the track, negative = advance it
    bool   polarityInverted = false;
    int    numSections      = 0;
    std::array<alignpro::AllpassSection, TrackProcessor::kMaxSections> sections {};

    bool operator==(const AlignmentState& o) const
    {
        if (valid != o.valid || delaySamples != o.delaySamples || polarityInverted != o.polarityInverted || numSections != o.numSections)
            return false;
        for (size_t i = 0; i < (size_t) numSections; ++i)
            if (sections[i].frequencyHz != o.sections[i].frequencyHz || sections[i].q != o.sections[i].q
                || sections[i].order != o.sections[i].order || sections[i].rotationRad != o.sections[i].rotationRad)
                return false;
        return true;
    }
};

/// ARA audio source + alignment state. Written on the message thread (analysis result, archive
/// restore) behind a SpinLock; the renderer copies it with a try-lock on the audio thread.
class AlignProAudioSource final : public juce::ARAAudioSource
{
public:
    using juce::ARAAudioSource::ARAAudioSource;

    /// Message thread. Bumps the version so renderers pick the new state up.
    void setAlignment(const AlignmentState& s);
    /// Message thread copy (locks).
    AlignmentState getAlignment() const;
    /// Audio thread: copies the state if the lock is free, returns false otherwise (retry later).
    bool tryCopyAlignment(AlignmentState& out) const noexcept;
    int  version() const noexcept { return version_.load(std::memory_order_acquire); }

private:
    mutable juce::SpinLock lock_;
    AlignmentState         state_;
    std::atomic<int>       version_ { 0 };
};

class AlignProDocumentController final : public juce::ARADocumentControllerSpecialisation
{
public:
    using juce::ARADocumentControllerSpecialisation::ARADocumentControllerSpecialisation;

protected:
    juce::ARAAudioSource*      doCreateAudioSource(juce::ARADocument* document,
                                                   ARA::ARAAudioSourceHostRef hostRef) override;
    juce::ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override;

    bool doRestoreObjectsFromStream(juce::ARAInputStream& input,
                                    const juce::ARARestoreObjectsFilter* filter) noexcept override;
    bool doStoreObjectsToStream(juce::ARAOutputStream& output,
                                const juce::ARAStoreObjectsFilter* filter) noexcept override;
};

} // namespace alignpro_plugin
