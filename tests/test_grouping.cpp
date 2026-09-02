// Agent C - AutoGrouper acceptance tests driven by precomputed matrices (no analyzer needed).
#include "TestFramework.h"
#include "alignpro/Grouping.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace alignpro;

namespace {

struct Session {
    std::vector<TrackCapture> captures;
    std::vector<float> corr;
    std::vector<double> delay;
    int n = 0;

    explicit Session(std::vector<std::string> names) : n((int)names.size()) {
        for (int i = 0; i < n; ++i) {
            TrackCapture c;
            c.trackId = 100 + i;                 // trackIds deliberately != capture indices
            c.name = names[(size_t)i];
            captures.push_back(c);
        }
        corr.assign((size_t)(n * n), 0.0f);
        delay.assign((size_t)(n * n), 0.0);
        for (int i = 0; i < n; ++i) corr[(size_t)(i * n + i)] = 1.0f;
    }
    void link(int i, int j, float score) {       // symmetric score
        corr[(size_t)(i * n + j)] = score;
        corr[(size_t)(j * n + i)] = score;
    }
    /// Track `j` arrives `d` samples earlier than track `i` -> delay(i,j) = +d, delay(j,i) = -d.
    void earlier(int i, int j, double d) {
        delay[(size_t)(i * n + j)] = d;
        delay[(size_t)(j * n + i)] = -d;
    }
    GroupingResult run(GroupingSettings s = {}) const {
        return AutoGrouper(s).groupFromMatrix(captures, corr, delay);
    }
};

const TrackGroup* groupContaining(const GroupingResult& r, int trackId) {
    for (const auto& g : r.groups)
        if (std::find(g.trackIds.begin(), g.trackIds.end(), trackId) != g.trackIds.end()) return &g;
    return nullptr;
}

Session drumSession() {
    Session s({"Kick In", "Kick Out", "Snare Top", "Snare Bottom", "OH L", "OH R", "Bass DI"});
    // Drum mics correlate 0.6-0.95 with each other; OH ~0.6 with all drums; Bass DI < 0.2.
    s.link(0, 1, 0.95f); s.link(0, 2, 0.65f); s.link(0, 3, 0.60f);
    s.link(1, 2, 0.62f); s.link(1, 3, 0.61f);
    s.link(2, 3, 0.90f);
    for (int oh = 4; oh <= 5; ++oh)
        for (int d = 0; d < 4; ++d) s.link(oh, d, 0.60f);
    s.link(4, 5, 0.85f);
    for (int d = 0; d < 6; ++d) s.link(6, d, 0.05f + 0.02f * (float)d);
    // Kick In is the earliest drum mic; the overheads are last.
    for (int d = 1; d < 6; ++d) s.earlier(d, 0, 20.0 + 10.0 * d);
    return s;
}

} // namespace

TEST_CASE("spec acceptance: 6 drum mics group together, Bass DI excluded") {
    const Session s = drumSession();
    const GroupingResult r = s.run();
    REQUIRE(r.groups.size() == 2);
    REQUIRE(r.numTracks == 7);
    const TrackGroup& drums = r.groups[0];
    const TrackGroup& bass  = r.groups[1];
    CHECK(drums.trackIds.size() == 6);
    CHECK(bass.trackIds.size() == 1);
    CHECK(bass.trackIds[0] == 106);
    CHECK(bass.referenceTrackId == 106);
    CHECK(bass.name == "Bass");
    CHECK_NEAR(bass.groupCoherence, 1.0f, 1e-6);
    for (int id = 100; id <= 105; ++id)
        CHECK(std::find(drums.trackIds.begin(), drums.trackIds.end(), id) != drums.trackIds.end());
    CHECK(drums.groupCoherence > 0.6f);
    CHECK(drums.groupCoherence < 0.95f);
    for (bool a : r.ambiguous) CHECK(!a);
    CHECK(r.correlationMatrix.size() == 49);
    CHECK(r.delayMatrix.size() == 49);
}

TEST_CASE("earliest-arrival reference: track index 2 arrives first") {
    Session s({"A", "B", "C"});
    s.link(0, 1, 0.8f); s.link(0, 2, 0.8f); s.link(1, 2, 0.8f);
    // Track 2 arrives 30 samples before track 0 and 10 samples before track 1.
    // delay(i, j) = delay applied to j to align with i; positive = j earlier than i.
    s.earlier(0, 2, 30.0);
    s.earlier(1, 2, 10.0);
    s.earlier(0, 1, 20.0);   // 1 is 20 samples earlier than 0
    const GroupingResult r = s.run();
    REQUIRE(r.groups.size() == 1);
    CHECK(r.groups[0].referenceTrackId == 102);
    CHECK(r.groups[0].trackIds[0] == 102);          // reference listed first
    CHECK(r.groups[0].trackIds[1] == 100);          // then ascending
    CHECK(r.groups[0].trackIds[2] == 101);
    // The earliest track is the one every other track would delay: column 2 is non-negative.
    for (int j = 0; j < 3; ++j) CHECK(r.delayMatrix[(size_t)(j * 3 + 2)] >= 0.0);
    CHECK(r.groups[0].name == "Group 1");

    GroupingSettings hs;
    hs.referencePolicy = GroupingSettings::ReferencePolicy::HighestSummedCorrelation;
    s.link(0, 1, 0.9f); s.link(0, 2, 0.9f);        // track 0 has the highest summed correlation
    const GroupingResult r2 = s.run(hs);
    REQUIRE(r2.groups.size() == 1);
    CHECK(r2.groups[0].referenceTrackId == 100);
}

TEST_CASE("ambiguous track (0.50 / 0.45 into two clusters) is flagged and left alone") {
    Session s({"A1", "A2", "B1", "B2", "X"});
    s.link(0, 1, 0.9f);
    s.link(2, 3, 0.9f);
    s.link(4, 0, 0.50f); s.link(4, 2, 0.45f);
    const GroupingResult r = s.run();
    REQUIRE(r.ambiguous.size() == 5);
    CHECK(r.ambiguous[4]);
    for (int i = 0; i < 4; ++i) CHECK(!r.ambiguous[(size_t)i]);
    REQUIRE(r.groups.size() == 3);
    CHECK(r.groups[0].trackIds.size() == 2);
    CHECK(r.groups[1].trackIds.size() == 2);
    CHECK(r.groups[2].trackIds.size() == 1);
    CHECK(r.groups[2].trackIds[0] == 104);

    // A clearly stronger preference (0.62 vs 0.45, margin 0.10) is not ambiguous: everything merges.
    s.link(4, 0, 0.62f);
    const GroupingResult r2 = s.run();
    for (bool a : r2.ambiguous) CHECK(!a);
    CHECK(r2.groups.size() == 1);

    // A strongly linked hub (A1: 0.9 to A2, 0.8 to X) is never ambiguous even though removing it
    // would separate its neighbours; only moderate bridges are flagged.
    s.link(4, 0, 0.80f);
    const GroupingResult r3 = s.run();
    for (bool a : r3.ambiguous) CHECK(!a);
    CHECK(r3.groups.size() == 1);

    // Two moderate links inside the margin but with a raised strong-link cutoff still flag.
    GroupingSettings strict;
    strict.ambiguityStrongLink = 0.95f;
    s.link(4, 0, 0.85f); s.link(4, 2, 0.80f);
    const GroupingResult r4 = s.run(strict);
    CHECK(r4.ambiguous[4]);
    const TrackGroup* gx = groupContaining(r4, 104);
    REQUIRE(gx != nullptr);
    CHECK(gx->trackIds.size() == 1);
}

TEST_CASE("name prior splits bass vs vox at a moderate link, never merges below threshold") {
    Session s({"Bass DI", "Lead Vox"});
    s.link(0, 1, 0.50f);   // above threshold (0.45) but below threshold + 0.15
    const GroupingResult r = s.run();
    REQUIRE(r.groups.size() == 2);
    CHECK(r.groups[0].name == "Bass");
    CHECK(r.groups[1].name == "Vox");
    CHECK(!r.ambiguous[0]);

    GroupingSettings noPrior;
    noPrior.useNamePrior = false;
    const GroupingResult r2 = s.run(noPrior);
    CHECK(r2.groups.size() == 1);
    CHECK(r2.groups[0].name == "Group 1");

    // A strong link overrides the prior.
    s.link(0, 1, 0.80f);
    CHECK(s.run().groups.size() == 1);

    // Drum-kit categories never split each other at the same moderate link.
    Session d({"Kick In", "Snare Top"});
    d.link(0, 1, 0.50f);
    CHECK(d.run().groups.size() == 1);

    // The prior never merges: same category but uncorrelated stays apart.
    Session u({"Vox 1", "Vox 2"});
    u.link(0, 1, 0.10f);
    CHECK(u.run().groups.size() == 2);
}

TEST_CASE("threshold sensitivity splits the kick pair from the snare pair") {
    const Session s = drumSession();
    GroupingSettings hi;
    hi.correlationThreshold = 0.70f;
    const GroupingResult r = s.run(hi);
    const TrackGroup* kick  = groupContaining(r, 100);
    const TrackGroup* snare = groupContaining(r, 102);
    const TrackGroup* oh    = groupContaining(r, 104);
    REQUIRE(kick != nullptr); REQUIRE(snare != nullptr); REQUIRE(oh != nullptr);
    CHECK(kick != snare);
    CHECK(kick != oh);
    CHECK(kick->trackIds.size() == 2);
    CHECK(snare->trackIds.size() == 2);
    CHECK(oh->trackIds.size() == 2);
    CHECK(kick->name == "Kick");
    CHECK(snare->name == "Snare");
    CHECK(oh->name == "OH");
    CHECK(kick->referenceTrackId == 100);        // Kick In is earliest
    CHECK(r.groups.size() == 4);

    GroupingSettings lo;
    lo.correlationThreshold = 0.40f;
    CHECK(s.run(lo).groups.size() == 2);          // still excludes the DI
}

TEST_CASE("instrumentCategory table") {
    struct Row { const char* name; const char* cat; };
    const Row rows[] = {
        {"Kick In", "kick"}, {"KICK OUT", "kick"}, {"BD", "kick"}, {"bassdrum", "kick"}, {"Kik Sub", "kick"},
        {"Snare Top", "snare"}, {"Snare Bottom", "snare"}, {"SN_Btm", "snare"}, {"snr top", "snare"},
        {"Rack Tom 1", "tom"}, {"Floor Tom", "tom"}, {"Tom2", "tom"}, {"FloorTom", "tom"},
        {"Hi Hat", "hat"}, {"HH", "hat"}, {"hihat", "hat"},
        {"OH L", "oh"}, {"OH-R", "oh"}, {"Overhead L", "oh"}, {"OVH", "oh"}, {"OH1", "oh"},
        {"Room Mono", "room"}, {"RM Far", "room"}, {"Amb L", "room"}, {"Ambience", "room"},
        {"Bass DI", "bass"}, {"Bass Amp", "bass"}, {"bass_di", "bass"},
        {"Gtr L", "gtr"}, {"Guitar Amp", "gtr"}, {"Cab 57", "gtr"}, {"AMP", "gtr"},
        {"Lead Vox", "vox"}, {"Vocal", "vox"}, {"VOC dbl", "vox"}, {"BV 1", "vox"},
        {"Keys", "keys"}, {"Piano L", "keys"}, {"Pno R", "keys"}, {"Rhodes", "keys"},
        {"Audio 1", ""}, {"", ""}, {"Top", ""}, {"123", ""},
    };
    for (const Row& r : rows) {
        const std::string got = AutoGrouper::instrumentCategory(r.name);
        if (got != r.cat)
            alignpro::test::reportFail(__FILE__, __LINE__, std::string("instrumentCategory(\"") + r.name
                                       + "\") = \"" + got + "\", expected \"" + r.cat + "\"");
    }
}

TEST_CASE("deterministic ordering and repeatability") {
    const Session s = drumSession();
    const GroupingResult a = s.run();
    const GroupingResult b = s.run();
    REQUIRE(a.groups.size() == b.groups.size());
    for (size_t g = 0; g < a.groups.size(); ++g) {
        CHECK(a.groups[g].trackIds == b.groups[g].trackIds);
        CHECK(a.groups[g].referenceTrackId == b.groups[g].referenceTrackId);
        CHECK(a.groups[g].name == b.groups[g].name);
    }
    // Groups ordered by lowest capture index; members ascending after the reference.
    for (size_t g = 1; g < a.groups.size(); ++g)
        CHECK(*std::min_element(a.groups[g - 1].trackIds.begin(), a.groups[g - 1].trackIds.end())
              < *std::min_element(a.groups[g].trackIds.begin(), a.groups[g].trackIds.end()));
    for (const auto& g : a.groups) {
        CHECK(g.trackIds.front() == g.referenceTrackId);
        for (size_t i = 2; i < g.trackIds.size(); ++i) CHECK(g.trackIds[i - 1] < g.trackIds[i]);
    }

    // Empty input and malformed matrices do not crash.
    CHECK(AutoGrouper().groupFromMatrix({}, {}, {}).groups.empty());
    const GroupingResult bad = AutoGrouper().groupFromMatrix(s.captures, {}, {});
    CHECK(bad.groups.size() == 7);
}

int main() { return alignpro::test::runAll(); }
