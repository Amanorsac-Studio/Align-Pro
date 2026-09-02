// Agent C - Auto-Grouping & Reference Detection (Technical Spec, Section 3).
// Pairwise correlation matrix -> threshold -> connected components -> reference per group.
// Offline / analysis-only. No JUCE.
#pragma once
#include "TimeAlignment.h"
#include "Types.h"
#include <string>
#include <vector>

namespace alignpro {

struct GroupingSettings {
    /// Pairs with correlationScore >= threshold are considered to share a source.
    float correlationThreshold = 0.45f;
    /// If a track's best link into two different clusters differ by less than this margin the
    /// track is flagged ambiguous (left in its own group, `ambiguous` = true) for manual override.
    float ambiguityMargin      = 0.10f;
    /// A track whose strongest link is at least this strong clearly belongs with that cluster and is
    /// never flagged ambiguous (the ambiguity rule targets *moderately* correlated bridge tracks).
    float ambiguityStrongLink  = 0.75f;
    /// Use host track names ("Kick In", "OH L"...) as a prior that can merge/split groups.
    bool  useNamePrior         = true;
    enum class ReferencePolicy { Earliest, HighestSummedCorrelation };
    ReferencePolicy referencePolicy = ReferencePolicy::Earliest;
};

struct GroupingResult {
    std::vector<TrackGroup> groups;
    /// N x N pairwise correlationScore (0..1), row-major, indexed by position in the capture list.
    std::vector<float> correlationMatrix;
    /// N x N: delay (samples) to apply to column track to align it with row track (same indexing).
    std::vector<double> delayMatrix;
    std::vector<bool> ambiguous;   ///< per capture index
    int numTracks = 0;
};

class AutoGrouper {
public:
    explicit AutoGrouper(GroupingSettings settings = {});
    const GroupingSettings& settings() const { return settings_; }

    /// Group the captures. `aligner` provides pairwise correlation scores/delays.
    GroupingResult group(const std::vector<TrackCapture>& captures, const TimeAlignmentAnalyzer& aligner) const;

    /// Same, from a precomputed matrix (for tests / UI re-grouping without re-analysis).
    GroupingResult groupFromMatrix(const std::vector<TrackCapture>& captures,
                                   const std::vector<float>& correlationMatrix,
                                   const std::vector<double>& delayMatrix) const;

    /// Best-effort instrument category from a track name ("kick", "snare", "oh", "room", "tom",
    /// "hat", "bass", "gtr", "vox", ...). Returns "" if unknown.
    static std::string instrumentCategory(const std::string& trackName);

private:
    GroupingSettings settings_;
};

} // namespace alignpro
