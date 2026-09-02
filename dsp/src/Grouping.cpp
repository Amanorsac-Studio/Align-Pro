// Agent C - Auto-Grouping & Reference Detection (Technical Spec, Section 3; Architecture D4).
// groupFromMatrix(): threshold -> connected components -> ambiguity -> name prior -> reference.
// AutoGrouper::group() (which needs TimeAlignmentAnalyzer) lives in GroupingAnalyze.cpp so that
// this translation unit can be linked without the analyzer.
#include "alignpro/Grouping.h"

#include <algorithm>
#include <cctype>
#include <numeric>
#include <string>
#include <vector>

namespace alignpro {

namespace {

// ----------------------------------------------------------------------------------------------
// Small union-find used for connected components.
struct UnionFind {
    std::vector<int> parent;
    explicit UnionFind(int n) : parent((size_t)n) { std::iota(parent.begin(), parent.end(), 0); }
    int find(int x) {
        while (parent[(size_t)x] != x) { parent[(size_t)x] = parent[(size_t)parent[(size_t)x]]; x = parent[(size_t)x]; }
        return x;
    }
    void unite(int a, int b) {
        a = find(a); b = find(b);
        if (a != b) parent[(size_t)std::max(a, b)] = std::min(a, b);
    }
};

bool isDrumKitCategory(const std::string& c) {
    return c == "kick" || c == "snare" || c == "tom" || c == "hat" || c == "oh" || c == "room";
}

std::string displayName(const std::string& category) {
    if (category.empty()) return {};
    if (category == "oh") return "OH";
    std::string s = category;
    s[0] = (char)std::toupper((unsigned char)s[0]);
    return s;
}

// Component labels (root index per track) from an adjacency matrix, with `excluded` tracks
// isolated (never united with anyone).
std::vector<int> components(int n, const std::vector<char>& adj, const std::vector<bool>& excluded) {
    UnionFind uf(n);
    for (int i = 0; i < n; ++i) {
        if (excluded[(size_t)i]) continue;
        for (int j = i + 1; j < n; ++j) {
            if (excluded[(size_t)j]) continue;
            if (adj[(size_t)(i * n + j)]) uf.unite(i, j);
        }
    }
    std::vector<int> label((size_t)n);
    for (int i = 0; i < n; ++i) label[(size_t)i] = uf.find(i);
    return label;
}

} // namespace

// ----------------------------------------------------------------------------------------------
AutoGrouper::AutoGrouper(GroupingSettings settings) : settings_(settings) {}

std::string AutoGrouper::instrumentCategory(const std::string& trackName) {
    // Tokenise: lower-case, split on anything that is not a letter, digits removed
    // ("OH-L", "Tom1", "snare_top", "KickIn" all work).
    std::vector<std::string> tokens;
    std::string concat, cur;
    auto flush = [&]() { if (!cur.empty()) { tokens.push_back(cur); concat += cur; cur.clear(); } };
    for (unsigned char ch : trackName) {
        if (std::isalpha(ch)) cur += (char)std::tolower(ch);
        else if (std::isdigit(ch)) continue;      // "Tom1" -> "tom", "OH1" -> "oh"
        else flush();
    }
    flush();
    if (tokens.empty()) return {};

    auto anyTokenEquals = [&](std::initializer_list<const char*> words) {
        for (const auto& t : tokens) for (const char* w : words) if (t == w) return true;
        return false;
    };
    auto contains = [&](std::initializer_list<const char*> words) {
        for (const char* w : words) if (concat.find(w) != std::string::npos) return true;
        return false;
    };

    // Drum kit first (so "bassdrum" -> kick, "Snare Bottom" -> snare, not tom).
    if (contains({"kick", "bassdrum"}) || anyTokenEquals({"bd", "kik"})) return "kick";
    if (contains({"snare"}) || anyTokenEquals({"sn", "snr"})) return "snare";
    if (contains({"hihat"}) || anyTokenEquals({"hat", "hh", "hats", "hihat"})) return "hat";
    if (contains({"overhead"}) || anyTokenEquals({"oh", "ovh", "ohs"})) return "oh";
    if (contains({"room", "ambience", "ambient"}) || anyTokenEquals({"rm", "amb"})) return "room";
    {
        bool tom = anyTokenEquals({"tom", "toms", "rack", "floor"}) || contains({"racktom", "floortom"});
        if (!tom)
            for (const auto& t : tokens)
                if (t.find("tom") != std::string::npos && t.find("bottom") == std::string::npos) tom = true;
        if (tom) return "tom";
    }
    // Non-drum instruments.
    if (contains({"bass"})) return "bass";                                   // "Bass DI", "BassAmp"
    if (contains({"guitar"}) || anyTokenEquals({"gtr", "amp", "cab", "gt"})) return "gtr";
    if (contains({"vocal"}) || anyTokenEquals({"vox", "voc", "bv", "bvs", "vocals"})) return "vox";
    if (contains({"piano", "rhodes", "keys"}) || anyTokenEquals({"pno", "key", "synth"})) return "keys";
    return {};
}

GroupingResult AutoGrouper::groupFromMatrix(const std::vector<TrackCapture>& captures,
                                            const std::vector<float>& correlationMatrix,
                                            const std::vector<double>& delayMatrix) const {
    GroupingResult result;
    const int n = (int)captures.size();
    result.numTracks = n;
    result.correlationMatrix = correlationMatrix;
    result.delayMatrix = delayMatrix;
    result.ambiguous.assign((size_t)n, false);
    if (n <= 0) return result;

    const size_t nn = (size_t)n * (size_t)n;
    const bool haveScores = correlationMatrix.size() == nn;
    const bool haveDelays = delayMatrix.size() == nn;
    auto score = [&](int i, int j) -> float {
        if (!haveScores) return 0.0f;
        return i == j ? 1.0f : correlationMatrix[(size_t)(i * n + j)];
    };
    // delay(i, j): delay to APPLY to j so that it aligns with i (see Types.h / GroupingResult).
    auto delay = [&](int i, int j) -> double { return haveDelays ? delayMatrix[(size_t)(i * n + j)] : 0.0; };
    // Symmetric link strength: the analyzer is run in both directions, keep the stronger one.
    auto link = [&](int i, int j) -> float { return std::max(score(i, j), score(j, i)); };

    const float thr = settings_.correlationThreshold;

    // 1. Undirected graph: edge when link >= threshold.
    std::vector<char> adj(nn, 0);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            adj[(size_t)(i * n + j)] = (i != j && link(i, j) >= thr) ? 1 : 0;

    // 2. Ambiguity: remove track i, look at the components of the remaining graph, and take i's
    //    strongest above-threshold link into each of them. If the two best are within
    //    ambiguityMargin the track is a bridge between clusters -> flag it, leave it alone.
    std::vector<bool> excluded((size_t)n, false);
    for (int i = 0; i < n; ++i) {
        std::vector<bool> ex((size_t)n, false);
        ex[(size_t)i] = true;
        const std::vector<int> label = components(n, adj, ex);
        std::vector<float> best((size_t)n, -1.0f);          // indexed by component root
        for (int j = 0; j < n; ++j) {
            if (j == i || !adj[(size_t)(i * n + j)]) continue;
            float& b = best[(size_t)label[(size_t)j]];
            b = std::max(b, link(i, j));
        }
        std::vector<float> links;
        for (float b : best) if (b >= 0.0f) links.push_back(b);
        if (links.size() >= 2) {
            std::sort(links.begin(), links.end(), std::greater<float>());
            // Only *moderately* linked tracks are ambiguous; a strong best link settles it.
            if (links[0] < settings_.ambiguityStrongLink && links[0] - links[1] < settings_.ambiguityMargin)
                result.ambiguous[(size_t)i] = true;
        }
    }
    for (int i = 0; i < n; ++i) excluded[(size_t)i] = result.ambiguous[(size_t)i];

    // 3. Name prior: may SPLIT, never merge. Within a component an edge between two tracks whose
    //    categories are known, different, and not both drum-kit mics (kick/snare/tom/hat/oh/room
    //    bleed into each other by design and are never split) is dropped when the link is only
    //    moderately above threshold (< threshold + 0.15). Two categories that are strongly
    //    correlated (>= threshold + 0.15) are kept together regardless of their names.
    std::vector<std::string> category((size_t)n);
    if (settings_.useNamePrior) {
        for (int i = 0; i < n; ++i) category[(size_t)i] = instrumentCategory(captures[(size_t)i].name);
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                if (!adj[(size_t)(i * n + j)]) continue;
                const std::string& ci = category[(size_t)i];
                const std::string& cj = category[(size_t)j];
                if (ci.empty() || cj.empty() || ci == cj) continue;
                if (isDrumKitCategory(ci) && isDrumKitCategory(cj)) continue;
                if (link(i, j) < thr + 0.15f) {
                    adj[(size_t)(i * n + j)] = 0;
                    adj[(size_t)(j * n + i)] = 0;
                }
            }
        }
    }

    // 4. Final components (ambiguous tracks isolated), ordered by lowest member index.
    const std::vector<int> label = components(n, adj, excluded);
    std::vector<int> roots;
    for (int i = 0; i < n; ++i)
        if (std::find(roots.begin(), roots.end(), label[(size_t)i]) == roots.end()) roots.push_back(label[(size_t)i]);
    std::sort(roots.begin(), roots.end());   // root == lowest index in the component

    int unnamedCount = 0;
    for (int root : roots) {
        std::vector<int> members;                // capture indices, ascending
        for (int i = 0; i < n; ++i) if (label[(size_t)i] == root) members.push_back(i);

        // Reference selection.
        // Convention (Types.h): delay(i, j) is the delay applied to j to line up with i; POSITIVE
        // means j arrives EARLIER than i. The earliest-arriving track r is therefore the one that
        // every other track j would have to delay the most:  r = argmax_r sum_j delay(j, r)
        // (column r of the matrix is non-negative for the earliest track).
        int ref = members.front();
        double bestMetric = 0.0;
        bool first = true;
        for (int r : members) {
            double metric = 0.0;
            for (int j : members) {
                if (j == r) continue;
                metric += (settings_.referencePolicy == GroupingSettings::ReferencePolicy::Earliest)
                              ? delay(j, r)
                              : (double)score(r, j);
            }
            if (first || metric > bestMetric) { bestMetric = metric; ref = r; first = false; }
        }

        // Coherence: mean pairwise link strength (1.0 for singletons).
        float coherence = 1.0f;
        if (members.size() >= 2) {
            double sum = 0.0; int count = 0;
            for (size_t a = 0; a < members.size(); ++a)
                for (size_t b = a + 1; b < members.size(); ++b) { sum += link(members[a], members[b]); ++count; }
            coherence = (float)(sum / (double)count);
        }

        // Name: dominant known category (ties -> the one seen first), else "Group N".
        std::string dominant;
        if (settings_.useNamePrior) {
            std::vector<std::pair<std::string, int>> counts;
            for (int i : members) {
                const std::string& c = category[(size_t)i];
                if (c.empty()) continue;
                auto it = std::find_if(counts.begin(), counts.end(), [&](const auto& p) { return p.first == c; });
                if (it == counts.end()) counts.emplace_back(c, 1); else ++it->second;
            }
            int bestCount = 0;
            for (const auto& p : counts) if (p.second > bestCount) { bestCount = p.second; dominant = p.first; }
        }

        TrackGroup g;
        g.referenceTrackId = captures[(size_t)ref].trackId;
        g.trackIds.push_back(g.referenceTrackId);
        for (int i : members) if (i != ref) g.trackIds.push_back(captures[(size_t)i].trackId);
        g.groupCoherence = std::min(1.0f, std::max(0.0f, coherence));
        g.name = dominant.empty() ? ("Group " + std::to_string(++unnamedCount)) : displayName(dominant);
        result.groups.push_back(std::move(g));
    }
    return result;
}

} // namespace alignpro
