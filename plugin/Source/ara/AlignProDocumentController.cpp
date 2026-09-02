#include "AlignProDocumentController.h"
#include "AlignProPlaybackRenderer.h"
#include <algorithm>

namespace alignpro_plugin {

namespace {
// Archive layout (little-endian, juce::OutputStream primitives):
//   int32  magic 'ALGN'   int32 formatVersion
//   int64  numAudioSources
//   per source: string persistentID, bool valid, double delaySamples, bool polarity,
//               int32 numSections, per section: float f, float q, int32 order, float rot
constexpr juce::int32 kArchiveMagic   = 0x414C474E;   // 'ALGN'
constexpr juce::int32 kArchiveVersion = 1;
} // namespace

// ---- AlignProAudioSource -------------------------------------------------------------------------

void AlignProAudioSource::setAlignment(const AlignmentState& s)
{
    {
        const juce::SpinLock::ScopedLockType lock(lock_);
        state_ = s;
        state_.numSections = std::clamp(state_.numSections, 0, TrackProcessor::kMaxSections);
    }
    version_.fetch_add(1, std::memory_order_release);
}

AlignmentState AlignProAudioSource::getAlignment() const
{
    const juce::SpinLock::ScopedLockType lock(lock_);
    return state_;
}

bool AlignProAudioSource::tryCopyAlignment(AlignmentState& out) const noexcept
{
    const juce::SpinLock::ScopedTryLockType lock(lock_);
    if (! lock.isLocked())
        return false;
    out = state_;
    return true;
}

// ---- AlignProDocumentController ------------------------------------------------------------------

juce::ARAAudioSource* AlignProDocumentController::doCreateAudioSource(juce::ARADocument* document,
                                                                      ARA::ARAAudioSourceHostRef hostRef)
{
    return new AlignProAudioSource(document, hostRef);
}

juce::ARAPlaybackRenderer* AlignProDocumentController::doCreatePlaybackRenderer() noexcept
{
    return new AlignProPlaybackRenderer(getDocumentController());
}

bool AlignProDocumentController::doStoreObjectsToStream(juce::ARAOutputStream& output,
                                                        const juce::ARAStoreObjectsFilter* filter) noexcept
{
    const auto& sources = filter->getAudioSourcesToStore<AlignProAudioSource>();
    auto* archiving = getDocumentController()->getHostArchivingController();
    const juce::ScopeGuard done { [archiving] { archiving->notifyDocumentArchivingProgress(1.0f); } };

    if (! output.writeInt(kArchiveMagic) || ! output.writeInt(kArchiveVersion)
        || ! output.writeInt64((juce::int64) sources.size()))
        return false;

    for (size_t i = 0; i < sources.size(); ++i)
    {
        const auto s = sources[i]->getAlignment();
        bool ok = output.writeString(juce::String(sources[i]->getPersistentID()));
        ok = ok && output.writeBool(s.valid);
        ok = ok && output.writeDouble(s.delaySamples);
        ok = ok && output.writeBool(s.polarityInverted);
        ok = ok && output.writeInt(s.numSections);
        for (int k = 0; ok && k < s.numSections; ++k)
        {
            const auto& sec = s.sections[(size_t) k];
            ok = output.writeFloat(sec.frequencyHz) && output.writeFloat(sec.q)
                 && output.writeInt(sec.order) && output.writeFloat(sec.rotationRad);
        }
        if (! ok)
            return false;
        archiving->notifyDocumentArchivingProgress((float) (i + 1) / (float) sources.size());
    }
    return true;
}

bool AlignProDocumentController::doRestoreObjectsFromStream(juce::ARAInputStream& input,
                                                            const juce::ARARestoreObjectsFilter* filter) noexcept
{
    auto* archiving = getDocumentController()->getHostArchivingController();
    const juce::ScopeGuard done { [archiving] { archiving->notifyDocumentUnarchivingProgress(1.0f); } };

    if (input.readInt() != kArchiveMagic)
        return false;
    const int formatVersion = input.readInt();
    if (formatVersion != kArchiveVersion)
        return false;

    const juce::int64 count = input.readInt64();
    if (count < 0)
        return false;

    for (juce::int64 i = 0; i < count && ! input.failed(); ++i)
    {
        const juce::String id = input.readString();
        AlignmentState s;
        s.valid            = input.readBool();
        s.delaySamples     = input.readDouble();
        s.polarityInverted = input.readBool();
        const int numSections = input.readInt();
        if (numSections < 0 || numSections > 64)
            return false;
        for (int k = 0; k < numSections; ++k)
        {
            alignpro::AllpassSection sec;
            sec.frequencyHz = input.readFloat();
            sec.q           = input.readFloat();
            sec.order       = input.readInt();
            sec.rotationRad = input.readFloat();
            if (k < TrackProcessor::kMaxSections)
                s.sections[(size_t) k] = sec;
        }
        s.numSections = std::min(numSections, TrackProcessor::kMaxSections);

        if (auto* source = filter->getAudioSourceToRestoreStateWithID<AlignProAudioSource>(id.toRawUTF8()))
        {
            source->setAlignment(s);
            // Rendered samples changed: tell the model (not the host, we are inside its restore call).
            for (auto* mod : source->getAudioModifications())
                for (auto* region : mod->getPlaybackRegions())
                    region->notifyContentChanged(juce::ARAContentUpdateScopes::samplesAreAffected(), false);
        }
        archiving->notifyDocumentUnarchivingProgress((float) (i + 1) / (float) count);
    }
    return ! input.failed();
}

} // namespace alignpro_plugin

// Global factory entry point required by JUCE's ARA wrappers (VST3 / AU).
const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    return juce::ARADocumentControllerSpecialisation::createARAFactory<alignpro_plugin::AlignProDocumentController>();
}
