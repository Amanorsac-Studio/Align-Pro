// Agent C - AutoGrouper::group(): fill the pairwise matrices with TimeAlignmentAnalyzer and
// delegate to groupFromMatrix(). Kept in its own translation unit so that code (and tests) using
// only groupFromMatrix() do not pull in the analyzer.
#include "alignpro/Grouping.h"

#include <algorithm>

namespace alignpro {

GroupingResult AutoGrouper::group(const std::vector<TrackCapture>& captures,
                                  const TimeAlignmentAnalyzer& aligner) const {
    const int n = (int)captures.size();
    std::vector<float>  corr((size_t)n * (size_t)n, 0.0f);
    std::vector<double> delay((size_t)n * (size_t)n, 0.0);

    for (int i = 0; i < n; ++i) {
        corr[(size_t)(i * n + i)] = 1.0f;
        delay[(size_t)(i * n + i)] = 0.0;
        for (int j = 0; j < n; ++j) {
            if (i == j) continue;
            const TrackCapture& ref = captures[(size_t)i];
            const TrackCapture& tgt = captures[(size_t)j];
            const size_t len = std::min(ref.numSamples, tgt.numSamples);
            if (ref.samples == nullptr || tgt.samples == nullptr || len == 0) continue;
            // Delay to apply to j (target) so it aligns with i (reference): row i, column j.
            const AlignmentResult r = aligner.analyze(tgt.trackId, ref.samples, tgt.samples, len);
            corr[(size_t)(i * n + j)]  = std::min(1.0f, std::max(0.0f, r.correlationScore));
            delay[(size_t)(i * n + j)] = r.delaySamples;
        }
    }
    return groupFromMatrix(captures, corr, delay);
}

} // namespace alignpro
