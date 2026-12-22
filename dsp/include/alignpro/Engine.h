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
    /// User correction amount (0..1) the "after" numbers are computed with, so the meters show what
    /// is actually rendered.
    float  correctionAmount = 1.0f;
    /// Length of the waveform excerpt (per track, before/after) exported for the UI, in ms.
    double waveformExcerptMs = 40.0;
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

    /// N x N matrices in `tracks` order (row-major, index i*N+j), for the "how do all tracks relate"
    /// view. `relationMatrix`: peak correlation after the best delay (0..1, how related two mics are
    /// regardless of timing). `correlationBefore/After`: signed zero-lag correlation (-1..1) between
    /// the raw tracks and between the aligned+corrected tracks, i.e. what summing them does.
    std::vector<float> relationMatrix;
    std::vector<float> correlationBefore;
    std::vector<float> correlationAfter;
    /// Offset of `waveformBefore/After` sample 0 relative to the transient centre, in samples
    /// (negative). The UI draws time 0 at -waveformOffset.
    int waveformCentreIndex = 0;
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

    /// Recomputes every "after" value (correlation, waveforms, phase curve, pair matrix, session
    /// mean) from the delays / polarities / sections already stored in `s`, e.g. after a manual edit
    /// or an amount change. onlyTrackId >= 0 limits the work to that track. Captures are matched by
    /// track id; tracks without a capture keep their values.
    void evaluate(SessionAnalysis& s, const std::vector<TrackCapture>& captures, int onlyTrackId = -1) const;

private:
    SessionAnalysis finish(const std::vector<TrackCapture>& captures, const std::vector<TrackGroup>& groups,
                           const std::vector<float>* relationMatrix) const;
    EngineSettings settings_;
};

} // namespace alignpro
