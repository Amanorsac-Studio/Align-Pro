// AlignmentEngine: Grouping (C) -> TimeAlignment (A) -> PhaseCorrection (B) orchestration.
// Offline only. Allocation allowed. Never call from the audio thread.
// Per-track work (alignment + spectral design) runs on all hardware threads; each worker owns
// its own TimeAlignmentAnalyzer (it keeps per-call diagnostics). PhaseCorrectionAnalyzer is stateless.
#include "alignpro/Engine.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <unordered_map>

namespace alignpro {

namespace {

bool hasAudio(const TrackCapture& c) { return c.samples != nullptr && c.numSamples > 0; }

size_t commonLength(const std::vector<TrackCapture>& captures) {
    size_t n = 0;
    bool first = true;
    for (auto& c : captures) {
        if (! hasAudio(c)) continue;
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

/// Runs fn(k) for k in [0, count) on up to hardware_concurrency threads.
template <typename Fn>
void parallelFor(size_t count, Fn fn) {
    if (count == 0) return;
    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    const size_t numThreads = std::min<size_t>(hw, count);
    std::atomic<size_t> next { 0 };
    auto worker = [&]() {
        for (;;) {
            const size_t k = next.fetch_add(1);
            if (k >= count) break;
            fn(k);
        }
    };
    std::vector<std::thread> threads;
    for (size_t t = 1; t < numThreads; ++t) threads.emplace_back(worker);
    worker();
    for (auto& t : threads) t.join();
}

struct WorkItem { size_t group; size_t refIndex; size_t trackIndex; };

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

    std::unordered_map<int, size_t> indexOfTrack;
    s.tracks.resize(captures.size());
    for (size_t i = 0; i < captures.size(); ++i) {
        s.tracks[i].trackId = captures[i].trackId;
        s.tracks[i].name = captures[i].name;
        indexOfTrack[captures[i].trackId] = i;
    }

    // Final (aligned + corrected) signal of every track, for the pairwise "after" matrix.
    std::vector<std::vector<float>> processedStore(captures.size());
    std::vector<const float*> processed(captures.size());
    for (size_t i = 0; i < captures.size(); ++i) processed[i] = captures[i].samples;

    // ---- references + work list -------------------------------------------------------------
    std::vector<WorkItem> work;
    std::vector<size_t> transientCentre(captures.size(), 0);
    for (size_t g = 0; g < s.groups.size(); ++g) {
        const TrackGroup& group = s.groups[g];
        auto refIt = indexOfTrack.find(group.referenceTrackId);
        if (refIt == indexOfTrack.end()) continue;
        const size_t r = refIt->second;
        const TrackCapture& ref = captures[r];
        if (! hasAudio(ref) || n == 0) continue;

        TrackAnalysis& refTrack = s.tracks[r];
        refTrack.groupIndex = (int)g;
        refTrack.isReference = true;
        refTrack.alignment.trackId = ref.trackId;
        refTrack.alignment.correlationScore  = 1.0f;
        refTrack.alignment.correlationBefore = 1.0f;
        refTrack.alignment.correlationAfter  = 1.0f;
        transientCentre[r] = strongestTransient(ref.samples, n, sr);
        refTrack.waveformBefore = excerpt(ref.samples, n, transientCentre[r], excerptLen);
        refTrack.waveformAfter  = refTrack.waveformBefore;

        for (int trackId : group.trackIds) {
            if (trackId == group.referenceTrackId) continue;
            auto it = indexOfTrack.find(trackId);
            if (it == indexOfTrack.end()) continue;
            const size_t j = it->second;
            if (! hasAudio(captures[j])) continue;
            work.push_back({g, r, j});
        }
    }

    // ---- per-track alignment + spectral correction, in parallel --------------------------------
    const PhaseCorrectionAnalyzer phaseAnalyzer(settings_.phase);

    parallelFor(work.size(), [&](size_t k) {
        const WorkItem& w = work[k];
        const TrackCapture& ref = captures[w.refIndex];
        const TrackCapture& tgt = captures[w.trackIndex];
        const size_t j = w.trackIndex;
        TrackAnalysis& t = s.tracks[j];
        TimeAlignmentAnalyzer aligner(settings_.time);
        t.groupIndex = (int)w.group;
        t.isReference = false;

        // 1. Time alignment + polarity.
        t.alignment = aligner.analyze(tgt.trackId, ref.samples, tgt.samples, n);
        t.alignment.delayMs = t.alignment.delaySamples * 1000.0 / sr;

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
            std::vector<float> base = aligned;
            for (double extra : candidates) {
                std::vector<float> cand = extra == 0.0 ? aligned
                    : TimeAlignmentAnalyzer::applyDelayOffline(tgt.samples, n, t.alignment.delaySamples - extra,
                                                               t.alignment.polarityInverted);
                SpectralCorrection c = phaseAnalyzer.analyze(tgt.trackId, ref.samples, cand.data(), nEval);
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
            // Never apply a phase correction that does not beat plain time alignment.
            {
                const float plain = TimeAlignmentAnalyzer::correlationCoefficient(ref.samples, base.data(), nEval);
                if (!t.correction.sections.empty() && bestScore <= plain + 0.002f) {
                    t.correction.sections.clear();
                    t.correction.bandPhaseBefore = phaseAnalyzer.measureBandPhase(ref.samples, base.data(), nEval);
                    t.correction.bandPhaseAfter  = t.correction.bandPhaseBefore;
                    aligned = base;
                    corrected = std::move(base);
                    bestExtra = 0.0;
                }
            }
            if (bestExtra != 0.0) {
                t.alignment.delaySamples -= bestExtra;
                t.alignment.delayMs = t.alignment.delaySamples * 1000.0 / sr;
            }
            if (nEval != n && !t.correction.sections.empty())   // refresh the curve on the full length
                t.correction.bandPhaseBefore = phaseAnalyzer.measureBandPhase(ref.samples, aligned.data(), n);
        } else {
            t.correction.trackId = tgt.trackId;
            t.correction.bandPhaseBefore = phaseAnalyzer.measureBandPhase(ref.samples, aligned.data(), n);
            t.correction.bandPhaseAfter  = t.correction.bandPhaseBefore;
        }

        // 3. Metering for the UI.
        // correlationAfter includes the spectral stage at the user's amount: it is what is heard.
        if (!t.correction.sections.empty() && settings_.correctionAmount < 0.999f)
            corrected = PhaseCorrectionAnalyzer::applyOffline(t.correction.sections, aligned.data(), n, sr, settings_.correctionAmount);
        t.alignment.correlationAfter = TimeAlignmentAnalyzer::correlationCoefficient(ref.samples, corrected.data(), n);
        t.bandCorrelationBefore = multibandCorrelation(ref.samples, tgt.samples, n, sr, 1);
        t.bandCorrelationAfter  = multibandCorrelation(ref.samples, corrected.data(), n, sr, 1);
        t.waveformBefore = excerpt(tgt.samples, n, transientCentre[w.refIndex], excerptLen);
        t.waveformAfter  = excerpt(corrected.data(), n, transientCentre[w.refIndex], excerptLen);

        processedStore[j] = std::move(corrected);
        processed[j] = processedStore[j].data();
    });

    double sumBefore = 0.0, sumAfter = 0.0;
    for (const WorkItem& w : work) {
        const TrackAnalysis& t = s.tracks[w.trackIndex];
        s.requiredLookaheadSamples = std::max(s.requiredLookaheadSamples, -t.alignment.delaySamples);
        sumBefore += t.alignment.correlationBefore;
        sumAfter  += t.alignment.correlationAfter;
    }
    if (!work.empty()) {
        s.globalCorrelationBefore = (float)(sumBefore / (double)work.size());
        s.globalCorrelationAfter  = (float)(sumAfter / (double)work.size());
    }

    // ---- pairwise matrices over all tracks (how everything relates, not just track vs reference)
    const size_t N = captures.size();
    s.relationMatrix.assign(N * N, 0.0f);
    s.correlationBefore.assign(N * N, 0.0f);
    s.correlationAfter.assign(N * N, 0.0f);
    if (n > 0) {
        const size_t nPair = std::min(n, (size_t)(sr * 5.0));
        std::vector<std::pair<size_t, size_t>> pairs;
        for (size_t i = 0; i < N; ++i) {
            s.relationMatrix[i * N + i] = 1.0f;
            s.correlationBefore[i * N + i] = 1.0f;
            s.correlationAfter[i * N + i] = 1.0f;
            for (size_t j = i + 1; j < N; ++j)
                if (hasAudio(captures[i]) && hasAudio(captures[j])) pairs.emplace_back(i, j);
        }
        const bool haveRelation = relationMatrix != nullptr && relationMatrix->size() == N * N;
        parallelFor(pairs.size(), [&](size_t k) {
            const size_t i = pairs[k].first, j = pairs[k].second;
            float rel;
            if (haveRelation) {
                rel = std::max((*relationMatrix)[i * N + j], (*relationMatrix)[j * N + i]);
            } else {
                TimeAlignmentAnalyzer local(settings_.time);
                rel = local.analyze((int)j, captures[i].samples, captures[j].samples, nPair).correlationScore;
            }
            const float before = TimeAlignmentAnalyzer::correlationCoefficient(captures[i].samples, captures[j].samples, nPair);
            const float after  = TimeAlignmentAnalyzer::correlationCoefficient(processed[i], processed[j], nPair);
            s.relationMatrix[i * N + j] = s.relationMatrix[j * N + i] = rel;
            s.correlationBefore[i * N + j] = s.correlationBefore[j * N + i] = before;
            s.correlationAfter[i * N + j] = s.correlationAfter[j * N + i] = after;
        });
    }
    return s;
}

void AlignmentEngine::evaluate(SessionAnalysis& s, const std::vector<TrackCapture>& captures, int onlyTrackId) const {
    const double sr = settings_.time.sampleRate;
    const size_t n = commonLength(captures);
    const size_t N = s.tracks.size();
    if (n == 0 || N == 0) return;

    std::vector<const TrackCapture*> cap(N, nullptr);
    std::vector<int> refIndex(N, -1);
    for (size_t i = 0; i < N; ++i)
        for (auto& c : captures)
            if (c.trackId == s.tracks[i].trackId && hasAudio(c)) cap[i] = &c;
    for (auto& g : s.groups) {
        int r = -1;
        for (size_t i = 0; i < N; ++i)
            if (s.tracks[i].trackId == g.referenceTrackId) r = (int)i;
        for (int id : g.trackIds)
            for (size_t i = 0; i < N; ++i)
                if (s.tracks[i].trackId == id) refIndex[i] = r;
    }

    const float amount = settings_.enableSpectralCorrection ? settings_.correctionAmount : 0.0f;
    const bool wantMatrix = s.correlationAfter.size() == N * N;
    const size_t nPair = std::min(n, (size_t)(sr * 5.0));
    const PhaseCorrectionAnalyzer phaseAnalyzer(settings_.phase);
    std::vector<std::vector<float>> processed(N);

    parallelFor(N, [&](size_t i) {
        if (cap[i] == nullptr) return;
        TrackAnalysis& t = s.tracks[i];
        const bool update = onlyTrackId < 0 || t.trackId == onlyTrackId;
        if (!update && !wantMatrix) return;
        const size_t len = update ? n : nPair;   // unchanged tracks are only needed for the matrix
        std::vector<float> aligned = TimeAlignmentAnalyzer::applyDelayOffline(
            cap[i]->samples, len, t.alignment.delaySamples, t.alignment.polarityInverted);
        std::vector<float> out = t.correction.sections.empty() || amount <= 0.0f ? aligned
            : PhaseCorrectionAnalyzer::applyOffline(t.correction.sections, aligned.data(), len, sr, amount);
        const int r = refIndex[i];
        if (update && r >= 0 && r != (int)i && cap[(size_t)r] != nullptr) {
            const float* ref = cap[(size_t)r]->samples;
            t.alignment.correlationAfter = TimeAlignmentAnalyzer::correlationCoefficient(ref, out.data(), len);
            t.bandCorrelationAfter = multibandCorrelation(ref, out.data(), len, sr, 1);
            if (!t.waveformAfter.empty()) {
                const size_t centre = strongestTransient(ref, n, sr);
                t.waveformAfter = excerpt(out.data(), len, centre, t.waveformAfter.size());
            }
            if (onlyTrackId >= 0) {
                t.correction.bandPhaseBefore = phaseAnalyzer.measureBandPhase(ref, aligned.data(), len);
                t.correction.bandPhaseAfter  = phaseAnalyzer.measureBandPhase(ref, out.data(), len);
            }
        }
        processed[i] = std::move(out);
    });

    if (wantMatrix)
        for (size_t i = 0; i < N; ++i)
            for (size_t j = i + 1; j < N; ++j) {
                if (processed[i].empty() || processed[j].empty()) continue;
                if (onlyTrackId >= 0 && s.tracks[i].trackId != onlyTrackId && s.tracks[j].trackId != onlyTrackId) continue;
                s.correlationAfter[i * N + j] = s.correlationAfter[j * N + i] =
                    TimeAlignmentAnalyzer::correlationCoefficient(processed[i].data(), processed[j].data(), nPair);
            }
}

} // namespace alignpro
