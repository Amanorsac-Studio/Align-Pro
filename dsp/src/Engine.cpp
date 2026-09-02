// PHASE-1 STUB: returns an empty analysis so the plugin and CLI can link before the DSP
// modules land. Replaced with the real orchestration in Phase 2. Do not build on this file.
#include "alignpro/Engine.h"

namespace alignpro {

AlignmentEngine::AlignmentEngine(EngineSettings settings) : settings_(std::move(settings)) {}

SessionAnalysis AlignmentEngine::analyze(const std::vector<TrackCapture>& captures) const {
    SessionAnalysis s;
    s.sampleRate = settings_.time.sampleRate;
    for (auto& c : captures) {
        TrackAnalysis t;
        t.trackId = c.trackId;
        t.name = c.name;
        s.tracks.push_back(t);
    }
    return s;
}

SessionAnalysis AlignmentEngine::analyzeWithGroups(const std::vector<TrackCapture>& captures,
                                                   const std::vector<TrackGroup>& groups) const {
    auto s = analyze(captures);
    s.groups = groups;
    return s;
}

} // namespace alignpro
