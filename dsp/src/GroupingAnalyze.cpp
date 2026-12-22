// Agent C - AutoGrouper::group(): fill the pairwise matrices with TimeAlignmentAnalyzer and
// delegate to groupFromMatrix(). Kept in its own translation unit so that code (and tests) using
// only groupFromMatrix() do not pull in the analyzer.
//
// Performance: the score is symmetric and the delay antisymmetric, so only i < j pairs are
// analysed; each pair uses at most kMaxSeconds of audio (plenty for a relatedness score), taken
// where both tracks are busiest so that a quiet start never makes related mics look unrelated. The
// pairs are spread over all hardware threads, each with its own analyzer (the analyzer keeps
// per-call diagnostics, so instances must not be shared between threads).
#include "alignpro/Grouping.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <utility>

namespace alignpro {

namespace {
constexpr double kMaxSeconds = 5.0;
constexpr int    kSlotsPerSecond = 4;

/// RMS per quarter second, relative to the loudest slot of the track.
std::vector<double> levelSlots(const TrackCapture& c, size_t slotLen) {
    std::vector<double> out;
    if (c.samples == nullptr || slotLen == 0) return out;
    double top = 0.0;
    for (size_t start = 0; start + slotLen <= c.numSamples; start += slotLen) {
        double e = 0.0;
        for (size_t i = start; i < start + slotLen; ++i) e += (double)c.samples[i] * c.samples[i];
        out.push_back(std::sqrt(e / (double)slotLen));
        top = std::max(top, out.back());
    }
    if (top > 0.0) for (double& v : out) v /= top;
    return out;
}

/// First sample of the window in which both tracks have the most going on (earliest on a tie).
size_t busiestStart(const std::vector<double>& a, const std::vector<double>& b, size_t slotLen, size_t windowLen) {
    const size_t n = std::min(a.size(), b.size());
    const size_t span = slotLen > 0 ? windowLen / slotLen : 0;
    if (span == 0 || n <= span) return 0;
    double sum = 0.0;
    for (size_t i = 0; i < span; ++i) sum += a[i] * b[i];
    double best = sum;
    size_t start = 0;
    for (size_t i = span; i < n; ++i) {
        sum += a[i] * b[i] - a[i - span] * b[i - span];
        if (sum > best * 1.0001 + 1e-9) { best = sum; start = i - span + 1; }
    }
    return start * slotLen;
}
}

GroupingResult AutoGrouper::group(const std::vector<TrackCapture>& captures,
                                  const TimeAlignmentAnalyzer& aligner) const {
    const int n = (int)captures.size();
    std::vector<float>  corr((size_t)n * (size_t)n, 0.0f);
    std::vector<double> delay((size_t)n * (size_t)n, 0.0);
    for (int i = 0; i < n; ++i) corr[(size_t)(i * n + i)] = 1.0f;

    std::vector<std::pair<int, int>> pairs;
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            pairs.emplace_back(i, j);

    const size_t maxLen = (size_t)(aligner.settings().sampleRate * kMaxSeconds);
    const size_t slotLen = (size_t)(aligner.settings().sampleRate / kSlotsPerSecond);
    std::vector<std::vector<double>> levels;
    for (const auto& c : captures) levels.push_back(levelSlots(c, slotLen));
    std::atomic<size_t> next { 0 };
    auto worker = [&]() {
        TimeAlignmentAnalyzer local(aligner.settings());
        for (;;) {
            const size_t k = next.fetch_add(1);
            if (k >= pairs.size()) break;
            const int i = pairs[k].first, j = pairs[k].second;
            const TrackCapture& ref = captures[(size_t)i];
            const TrackCapture& tgt = captures[(size_t)j];
            const size_t len = std::min({ref.numSamples, tgt.numSamples, maxLen});
            if (ref.samples == nullptr || tgt.samples == nullptr || len == 0) continue;
            // Delay to apply to j (target) so it aligns with i (reference): row i, column j.
            const size_t from = std::min(busiestStart(levels[(size_t)i], levels[(size_t)j], slotLen, maxLen),
                                         std::min(ref.numSamples, tgt.numSamples) - len);
            const AlignmentResult r = local.analyze(tgt.trackId, ref.samples + from, tgt.samples + from, len);
            const float score = std::min(1.0f, std::max(0.0f, r.correlationScore));
            corr[(size_t)(i * n + j)]  = score;
            corr[(size_t)(j * n + i)]  = score;
            delay[(size_t)(i * n + j)] = r.delaySamples;
            delay[(size_t)(j * n + i)] = -r.delaySamples;
        }
    };

    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    const size_t numThreads = std::min<size_t>(hw, std::max<size_t>(1, pairs.size()));
    std::vector<std::thread> threads;
    for (size_t t = 1; t < numThreads; ++t) threads.emplace_back(worker);
    worker();
    for (auto& t : threads) t.join();

    return groupFromMatrix(captures, corr, delay);
}

} // namespace alignpro
