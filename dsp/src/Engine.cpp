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
    return finish(captures, grouping.groups, &grouping.correlationMatrix);
}

SessionAnalysis AlignmentEngine::analyzeWithGroups(const std::vector<TrackCapture>& captures,
                                                   const std::vector<TrackGroup>& groups) const {
    return finish(captures, groups, nullptr);
}

SessionAnalysis AlignmentEngine::finish(const std::vector<TrackCapture>& captures,
                                        const std::vector<TrackGroup>& groups,
                                        const std::vector<float>* relationMatrix) const {
    SessionAnalysis s;
    s.sampleRate = settings_.time.sampleRate;
    s.groups = groups;
    if (captures.empty()) return s;

    const double sr = settings_.time.sampleRate;
    const size_t n = commonLength(captures);
    const size_t excerptLen = std::max<size_t>(16, (size_t)(settings_.waveformExcerptMs * 0.001 * sr));
    s.waveformCentreIndex = (int)(excerptLen / 2);

    // Final (aligned + corrected) signal of every track, for the pairwise "after" matrix.
    std::vector<std::vector<float>> processedStore(captures.size());
    std::vector<const float*> processed(captures.size());
    for (size_t i = 0; i < captures.size(); ++i) processed[i] = captures[i].samples;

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
                // A causal all-pass can only add lag. If the residual phase says the target still
                // LAGS the reference, spend a little of the lookahead budget: advance the target a
                // few extra samples so the residual becomes a lead the cascade can cancel. Pick the
                // candidate that yields the best final correlation (evaluated on <= 4 s of audio).
                const double budget = settings_.time.maxDelayMs * 0.001 * sr;
                const size_t nEval = std::min(n, (size_t)(sr * 4.0));
                double bestExtra = 0.0;
                float bestScore = -2.0f;
                std::vector<double> candidates {0.0};
                {
                    const auto bands = phaseAnalyzer.measureBandPhase(ref.samples, aligned.data(), nEval);
                    double wsum = 0.0, psum = 0.0;
                    for (auto& b : bands) { wsum += b.coherence; psum += b.coherence * b.phaseDiffRad; }
                    const bool lagging = wsum > 0.0 && (psum / wsum) > 0.2;
                    if (lagging)
                        for (double e : {2.0, 4.0, 8.0, 16.0})
                            if (t.alignment.delaySamples - e >= -budget) candidates.push_back(e);
                }
                for (double extra : candidates) {
                    std::vector<float> cand = extra == 0.0 ? aligned
                        : TimeAlignmentAnalyzer::applyDelayOffline(tgt.samples, n, t.alignment.delaySamples - extra,
                                                                   t.alignment.polarityInverted);
                    SpectralCorrection c = phaseAnalyzer.analyze(trackId, ref.samples, cand.data(), nEval);
                    std::vector<float> out = c.sections.empty() ? cand
                        : PhaseCorrectionAnalyzer::applyOffline(c.sections, cand.data(), n, sr, 1.0f);
                    const float score = TimeAlignmentAnalyzer::correlationCoefficient(ref.samples, out.data(), nEval);
                    if (score > bestScore) {
                        bestScore = score; bestExtra = extra;
                        t.correction = std::move(c);
                        aligned = std::move(cand);
                        corrected = std::move(out);
                    }
                }
                if (bestExtra != 0.0) {
                    t.alignment.delaySamples -= bestExtra;
                    t.alignment.delayMs = t.alignment.delaySamples * 1000.0 / sr;
                    t.alignment.correlationAfter = TimeAlignmentAnalyzer::correlationCoefficient(ref.samples, aligned.data(), n);
                    s.requiredLookaheadSamples = std::max(s.requiredLookaheadSamples, -t.alignment.delaySamples);
                }
                if (nEval != n && !t.correction.sections.empty())   // refresh the curves on the full length
                    t.correction.bandPhaseBefore = phaseAnalyzer.measureBandPhase(ref.samples, aligned.data(), n);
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

            processedStore[j] = std::move(corrected);
            processed[j] = processedStore[j].data();
        }
    }

    if (counted > 0) {
        s.globalCorrelationBefore = (float)(sumBefore / counted);
        s.globalCorrelationAfter  = (float)(sumAfter / counted);
    }

    // Pairwise matrices over all tracks (how everything relates, not just track vs reference).
    const size_t N = captures.size();
    s.relationMatrix.assign(N * N, 0.0f);
    s.correlationBefore.assign(N * N, 0.0f);
    s.correlationAfter.assign(N * N, 0.0f);
    if (n > 0) {
        const size_t nPair = std::min(n, (size_t)(sr * 10.0));
        for (size_t i = 0; i < N; ++i) {
            s.relationMatrix[i * N + i] = 1.0f;
            s.correlationBefore[i * N + i] = 1.0f;
            s.correlationAfter[i * N + i] = 1.0f;
            if (captures[i].samples == nullptr) continue;
            for (size_t j = i + 1; j < N; ++j) {
                if (captures[j].samples == nullptr) continue;
                float rel;
                if (relationMatrix != nullptr && relationMatrix->size() == N * N)
                    rel = std::max((*relationMatrix)[i * N + j], (*relationMatrix)[j * N + i]);
                else
                    rel = aligner.analyze((int)j, captures[i].samples, captures[j].samples, nPair).correlationScore;
                const float before = TimeAlignmentAnalyzer::correlationCoefficient(captures[i].samples, captures[j].samples, nPair);
                const float after  = TimeAlignmentAnalyzer::correlationCoefficient(processed[i], processed[j], nPair);
                s.relationMatrix[i * N + j] = s.relationMatrix[j * N + i] = rel;
                s.correlationBefore[i * N + j] = s.correlationBefore[j * N + i] = before;
                s.correlationAfter[i * N + j] = s.correlationAfter[j * N + i] = after;
            }
        }
    }
    return s;
}

} // namespace alignpro
