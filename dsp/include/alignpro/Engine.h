// AlignmentEngine - offline orchestration of Grouping (C) -> TimeAlignment (A) -> PhaseCorrection (B).
// Consumed by the plugin (via the SessionBus) and by the aligncli tool. Also defines the
// SessionAnalysis data model that the UI displays. Allocation allowed (never on the audio thread).
#pragma once
#include "Correlation.h"
#include "Grouping.h"
#include "PhaseCorrection.h"
#include "TimeAlignment.h"
#include "Types.h"
#include <string>
#include <vector>

namespace alignpro {

struct EngineSettings {
    TimeAlignmentSettings   time;
    PhaseCorrectionSettings phase;
    GroupingSettings        grouping;
    bool   enableSpectralCorrection = true;
    /// Length of the waveform excerpt (per track, before/after) exported for the UI, in ms.
    double waveformExcerptMs = 6.0;
};

/// Everything the UI needs to show for one track.
struct TrackAnalysis {
    int  trackId = -1;
    std::string name;
    int  groupIndex = -1;          ///< index into SessionAnalysis::groups, -1 = ungrouped
    bool isReference = false;
    AlignmentResult    alignment;
    SpectralCorrection correction;
    /// Short excerpts (mono, waveformExcerptMs long) centred on the reference's strongest transient:
    /// `waveformBefore` = raw track, `waveformAfter` = delayed/polarity-fixed track. Empty if n/a.
    std::vector<float> waveformBefore;
    std::vector<float> waveformAfter;
    /// Per-band correlation with the group reference before/after (multi-band meter).
    std::vector<BandCorrelation> bandCorrelationBefore;
    std::vector<BandCorrelation> bandCorrelationAfter;
};

struct SessionAnalysis {
    double sampleRate = 48000.0;
    std::vector<TrackGroup>    groups;
    std::vector<TrackAnalysis> tracks;    ///< same order as the captures passed in
    float globalCorrelationBefore = 0.0f; ///< mean over all non-reference tracks
    float globalCorrelationAfter  = 0.0f;
    /// Largest negative delay (samples) requested: the plugin must report at least this much latency
    /// so every track can be rendered with a non-negative delay line.
    double requiredLookaheadSamples = 0.0;
};

class AlignmentEngine {
public:
    explicit AlignmentEngine(EngineSettings settings = {});
    const EngineSettings& settings() const { return settings_; }
    void setSettings(const EngineSettings& s) { settings_ = s; }

    /// Full pipeline: group, align each track to its group reference, design phase correction.
    SessionAnalysis analyze(const std::vector<TrackCapture>& captures) const;

    /// Re-run alignment only, with user-provided groups/references (manual override path).
    SessionAnalysis analyzeWithGroups(const std::vector<TrackCapture>& captures,
                                      const std::vector<TrackGroup>& groups) const;

private:
    EngineSettings settings_;
};

} // namespace alignpro
