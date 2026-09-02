// AlignmentEngine: Grouping (C) -> TimeAlignment (A) -> PhaseCorrection (B) orchestration.
// Offline only. Allocation allowed. Never call from the audio thread.
#include "alignpro/Engine.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace alignpro {

namespace {

size_t commonLength(const std::vector<TrackCapture>& captures) {
    size_t n = 0;
    bool first = true;
    for (auto& c : captures) {
        if (c.samples == nullptr || c.numSamples == 0) continue;
        n = first ? c.numSamples : std::min(n, c.numSamples);
        first = false;
    }
    return n;
}

/// Index of the strongest short-term-energy peak (2 ms window) in a signal.
size_t strongestTransient(const float* x, size_t n, double sampleRate) {
    const size_t win = std::max<size_t>(8, (size_t)(sampleRate * 0.002));
    if (n <= win) return n / 2;
    double best = -1.0, acc = 0.0;
    size_t bestIdx = win / 2;
    for (size_t i = 0; i < win; ++i) acc += (double)x[i] * x[i];
    for (size_t i = win; i < n; ++i) {
        acc += (double)x[i] * x[i] - (double)x[i - win] * x[i - win];
        if (acc > best) { best = acc; bestIdx = i - win / 2; }
    }
    return bestIdx;
}

std::vector<float> excerpt(const float* x, size_t n, size_t centre, size_t len) {
    std::vector<float> out(len, 0.0f);
    const long start = (long)centre - (long)len / 2;
    for (size_t i = 0; i < len; ++i) {
        const long src = start + (long)i;
        if (src >= 0 && (size_t)src < n) out[i] = x[(size_t)src];
    }
    return out;
}

} // namespace

AlignmentEngine::AlignmentEngine(EngineSettings settings) : settings_(std::move(settings)) {}

SessionAnalysis AlignmentEngine::analyze(const std::vector<TrackCapture>& captures) const {
    if (captures.empty()) return {};
    TimeAlignmentAnalyzer aligner(settings_.time);
    AutoGrouper grouper(settings_.grouping);
    const GroupingResult grouping = grouper.group(captures, aligner);
    return analyzeWithGroups(captures, grouping.groups);
}

SessionAnalysis AlignmentEngine::analyzeWithGroups(const std::vector<TrackCapture>& captures,
                                                   const std::vector<TrackGroup>& groups) const {
    SessionAnalysis s;
    s.sampleRate = settings_.time.sampleRate;
    s.groups = groups;
    if (captures.empty()) return s;

    const double sr = settings_.time.sampleRate;
    const size_t n = commonLength(captures);
    const size_t excerptLen = std::max<size_t>(16, (size_t)(settings_.waveformExcerptMs * 0.001 * sr));

    std::unordered_map<int, size_t> indexOfTrack;
    s.tracks.resize(captures.size());
    for (size_t i = 0; i < captures.size(); ++i) {
        s.tracks[i].trackId = captures[i].trackId;
        s.tracks[i].name = captures[i].name;
        indexOfTrack[captures[i].trackId] = i;
    }

    TimeAlignmentAnalyzer aligner(settings_.time);
    PhaseCorrectionAnalyzer phaseAnalyzer(settings_.phase);

    double sumBefore = 0.0, sumAfter = 0.0;
    int counted = 0;

    for (size_t g = 0; g < s.groups.size(); ++g) {
        const TrackGroup& group = s.groups[g];
        auto refIt = indexOfTrack.find(group.referenceTrackId);
        if (refIt == indexOfTrack.end()) continue;
        const size_t r = refIt->second;
        const TrackCapture& ref = captures[r];
        if (ref.samples == nullptr || n == 0) continue;

        TrackAnalysis& refTrack = s.tracks[r];
        refTrack.groupIndex = (int)g;
        refTrack.isReference = true;
        refTrack.alignment.trackId = ref.trackId;
        refTrack.alignment.correlationScore  = 1.0f;
        refTrack.alignment.correlationBefore = 1.0f;
        refTrack.alignment.correlationAfter  = 1.0f;
        const size_t centre = strongestTransient(ref.samples, n, sr);
        refTrack.waveformBefore = excerpt(ref.samples, n, centre, excerptLen);
        refTrack.waveformAfter  = refTrack.waveformBefore;

        for (int trackId : group.trackIds) {
            if (trackId == group.referenceTrackId) continue;
            auto it = indexOfTrack.find(trackId);
            if (it == indexOfTrack.end()) continue;
            const size_t j = it->second;
            const TrackCapture& tgt = captures[j];
            if (tgt.samples == nullptr) continue;

            TrackAnalysis& t = s.tracks[j];
            t.groupIndex = (int)g;
            t.isReference = false;

            // 1. Time alignment + polarity.
            t.alignment = aligner.analyze(trackId, ref.samples, tgt.samples, n);
            t.alignment.delayMs = t.alignment.delaySamples * 1000.0 / sr;
            s.requiredLookaheadSamples = std::max(s.requiredLookaheadSamples, -t.alignment.delaySamples);

            std::vector<float> aligned = TimeAlignmentAnalyzer::applyDelayOffline(
                tgt.samples, n, t.alignment.delaySamples, t.alignment.polarityInverted);

            // 2. Spectral phase correction (static all-pass cascade).
            std::vector<float> corrected = aligned;
            if (settings_.enableSpectralCorrection) {
                t.correction = phaseAnalyzer.analyze(trackId, ref.samples, aligned.data(), n);
                if (!t.correction.sections.empty())
                    corrected = PhaseCorrectionAnalyzer::applyOffline(t.correction.sections, aligned.data(), n, sr, 1.0f);
            } else {
                t.correction.trackId = trackId;
                t.correction.bandPhaseBefore = phaseAnalyzer.measureBandPhase(ref.samples, aligned.data(), n);
                t.correction.bandPhaseAfter  = t.correction.bandPhaseBefore;
            }

            // 3. Metering for the UI.
            const float after = TimeAlignmentAnalyzer::correlationCoefficient(ref.samples, corrected.data(), n);
            t.bandCorrelationBefore = multibandCorrelation(ref.samples, tgt.samples, n, sr, 1);
            t.bandCorrelationAfter  = multibandCorrelation(ref.samples, corrected.data(), n, sr, 1);
            t.waveformBefore = excerpt(tgt.samples, n, centre, excerptLen);
            t.waveformAfter  = excerpt(corrected.data(), n, centre, excerptLen);

            sumBefore += t.alignment.correlationBefore;
            sumAfter  += std::max(after, t.alignment.correlationAfter);
            ++counted;
        }
    }

    if (counted > 0) {
        s.globalCorrelationBefore = (float)(sumBefore / counted);
        s.globalCorrelationAfter  = (float)(sumAfter / counted);
    }
    return s;
}

} // namespace alignpro
