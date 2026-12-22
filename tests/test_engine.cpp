// End-to-end integration test for AlignmentEngine (Technical Spec acceptance tests for
// Sections 1-3 combined): a synthetic drum "session" of three mics on one source plus an
// unrelated bass DI. Requires all DSP modules (A, B, C) to be linked.
#include "TestFramework.h"
#include "SyntheticSignals.h"
#include "alignpro/Engine.h"

#include <cmath>
#include <cstdio>

using namespace alignpro;

namespace {
constexpr double kSr = 48000.0;
constexpr size_t kLen = (size_t)(kSr * 3.0);

struct Session {
    std::vector<std::vector<float>> buffers;
    std::vector<TrackCapture> captures;
    void add(int id, const char* name, std::vector<float> b) {
        buffers.push_back(std::move(b));
        captures.push_back({id, name, nullptr, 0});
        for (size_t i = 0; i < buffers.size(); ++i) {
            captures[i].samples = buffers[i].data();
            captures[i].numSamples = buffers[i].size();
        }
    }
};

Session makeDrumSession() {
    Session s;
    const auto kick = synth::drumHits(kLen, kSr, 55.0, 24000, 0.12, 3);
    const auto bass = synth::drumHits(kLen, kSr, 41.0, 30000, 0.30, 99);
    // Kick In: reference. Kick Out arrives 36.4 samples later (~0.76 ms) with a bit of bleed.
    // Sub Kick arrives 60 samples later and is polarity-inverted (a typical sub-kick mic).
    s.add(0, "Kick In",  kick);
    s.add(1, "Kick Out", synth::mix(synth::delaySinc(kick, 36.4), synth::whiteNoise(kLen, 11), 0.02f));
    // (No all-pass here: its low-frequency group delay legitimately shifts the energy-weighted
    //  delay estimate; frequency-dependent drift is covered by test_phase_correction.)
    s.add(2, "Sub Kick", synth::invert(synth::delaySinc(kick, 60.0)));
    s.add(3, "Bass DI",  bass);
    return s;
}
} // namespace

TEST_CASE("engine: auto-groups drum mics, excludes bass DI, recovers delays and polarity") {
    Session s = makeDrumSession();
    EngineSettings es;
    es.time.sampleRate = kSr;
    es.phase.sampleRate = kSr;
    AlignmentEngine engine(es);
    const SessionAnalysis a = engine.analyze(s.captures);

    REQUIRE(a.tracks.size() == 4);
    // Grouping: kick mics together, bass alone.
    REQUIRE(a.groups.size() == 2);
    const int gKick = a.tracks[0].groupIndex;
    CHECK(gKick >= 0);
    CHECK(a.tracks[1].groupIndex == gKick);
    CHECK(a.tracks[2].groupIndex == gKick);
    CHECK(a.tracks[3].groupIndex != gKick);
    // Kick In is the earliest arrival, so it should be the reference.
    CHECK(a.tracks[0].isReference);

    // Time alignment: Kick Out arrives later, so it must be ADVANCED (negative delay).
    std::printf("    Kick Out delay %.3f, Sub Kick delay %.3f (inv=%d)\n", a.tracks[1].alignment.delaySamples,
                a.tracks[2].alignment.delaySamples, (int)a.tracks[2].alignment.polarityInverted);
    CHECK_NEAR(a.tracks[1].alignment.delaySamples, -36.4, 0.15);
    CHECK(!a.tracks[1].alignment.polarityInverted);
    CHECK_NEAR(a.tracks[2].alignment.delaySamples, -60.0, 0.5);
    CHECK(a.tracks[2].alignment.polarityInverted);
    CHECK(a.requiredLookaheadSamples >= 59.0);

    // Correlation must improve for every aligned track and globally.
    for (int i : {1, 2}) CHECK(a.tracks[i].alignment.correlationAfter > a.tracks[i].alignment.correlationBefore);
    CHECK(a.globalCorrelationAfter > a.globalCorrelationBefore);
    CHECK(a.globalCorrelationAfter > 0.9f);
    std::printf("    global correlation %.3f -> %.3f\n", a.globalCorrelationBefore, a.globalCorrelationAfter);

    // Spectral analysis ran on the sub kick (band phase curve populated).
    CHECK(!a.tracks[2].correction.bandPhaseBefore.empty());
    // Pairwise matrices: kick mics strongly related, bass unrelated; summing improves after.
    REQUIRE(a.relationMatrix.size() == 16);
    CHECK(a.relationMatrix[0 * 4 + 1] > 0.8f);
    CHECK(a.relationMatrix[0 * 4 + 3] < 0.3f);
    CHECK(a.correlationAfter[1 * 4 + 2] > a.correlationBefore[1 * 4 + 2]);   // Kick Out vs Sub Kick
    CHECK(a.correlationAfter[1 * 4 + 2] > 0.9f);
    CHECK(a.waveformCentreIndex > 0);
    // UI payloads present.
    CHECK(!a.tracks[1].waveformBefore.empty());
    CHECK(a.tracks[1].waveformBefore.size() == a.tracks[1].waveformAfter.size());
    CHECK(!a.tracks[1].bandCorrelationAfter.empty());
}

TEST_CASE("engine: manual groups path honours the chosen reference") {
    Session s = makeDrumSession();
    EngineSettings es;
    es.time.sampleRate = kSr;
    es.phase.sampleRate = kSr;
    es.enableSpectralCorrection = false;
    AlignmentEngine engine(es);

    TrackGroup g; g.referenceTrackId = 1; g.trackIds = {1, 0, 2};
    const SessionAnalysis a = engine.analyzeWithGroups(s.captures, {g});
    REQUIRE(a.groups.size() == 1);
    CHECK(a.tracks[1].isReference);
    // Kick In is 36.4 samples EARLIER than the new reference -> must be delayed by +36.4.
    CHECK_NEAR(a.tracks[0].alignment.delaySamples, +36.4, 0.15);
    CHECK(a.tracks[3].groupIndex == -1);
    CHECK(a.tracks[0].correction.sections.empty());
}

TEST_CASE("engine: lagging residual phase is handled by spending lookahead") {
    // Target = reference through a 2nd-order all-pass: it LAGS at low frequencies, which a causal
    // cascade alone cannot cancel. The engine may advance it a few extra samples instead.
    Session s;
    const auto kick = synth::drumHits(kLen, kSr, 55.0, 24000, 0.12, 3);
    s.add(0, "Kick In", kick);
    s.add(1, "Kick Out", synth::allpass2(kick, kSr, 300.0, 0.7));
    EngineSettings es;
    es.time.sampleRate = kSr;
    es.phase.sampleRate = kSr;
    AlignmentEngine engine(es);
    TrackGroup g; g.referenceTrackId = 0; g.trackIds = {0, 1};
    const SessionAnalysis a = engine.analyzeWithGroups(s.captures, {g});
    REQUIRE(a.tracks.size() == 2);
    std::printf("    delay %.3f, corr %.3f -> %.3f (global after %.3f), %zu sections\n",
                a.tracks[1].alignment.delaySamples, a.tracks[1].alignment.correlationBefore,
                a.tracks[1].alignment.correlationAfter, a.globalCorrelationAfter, a.tracks[1].correction.sections.size());
    CHECK(a.globalCorrelationAfter >= a.tracks[1].alignment.correlationAfter - 1e-4f);
    CHECK(a.globalCorrelationAfter > 0.97f);
    CHECK(a.requiredLookaheadSamples <= es.time.maxDelayMs * 0.001 * kSr);
}

TEST_CASE("engine: evaluate() follows a manual edit") {
    Session s = makeDrumSession();
    EngineSettings es;
    es.time.sampleRate = kSr;
    es.phase.sampleRate = kSr;
    AlignmentEngine engine(es);
    SessionAnalysis a = engine.analyze(s.captures);
    const float good = a.tracks[1].alignment.correlationAfter;
    SessionAnalysis same = a;
    engine.evaluate(same, s.captures, 1);
    CHECK_NEAR(same.tracks[1].alignment.correlationAfter, good, 0.001);
    a.tracks[1].alignment.polarityInverted = !a.tracks[1].alignment.polarityInverted;
    engine.evaluate(a, s.captures, 1);
    CHECK_NEAR(a.tracks[1].alignment.correlationAfter, -good, 0.001);
    CHECK(a.correlationAfter[0 * 4 + 1] < 0.0f);
}

TEST_CASE("engine: a track without audio does not disturb the others") {
    Session s = makeDrumSession();
    s.captures.push_back({9, "Room", nullptr, 0});
    static const float dangling = 0.0f;
    s.captures.push_back({10, "Empty", &dangling, 0});
    EngineSettings es;
    es.time.sampleRate = kSr;
    es.phase.sampleRate = kSr;
    AlignmentEngine engine(es);
    TrackGroup g; g.referenceTrackId = 0; g.trackIds = {0, 1, 9, 10};
    const SessionAnalysis a = engine.analyzeWithGroups(s.captures, {g});
    CHECK(a.tracks[1].alignment.correlationAfter > 0.9f);
    CHECK(a.tracks[4].alignment.delaySamples == 0.0);
}

TEST_CASE("engine: a long quiet start does not hide related mics") {
    const size_t quiet = (size_t)(kSr * 6.0);
    const Session d = makeDrumSession();
    Session s;
    for (size_t i = 0; i < 2; ++i) {
        std::vector<float> v(quiet, 0.0f);
        v.insert(v.end(), d.buffers[i].begin(), d.buffers[i].end());
        s.add((int)i, i == 0 ? "A" : "B", std::move(v));
    }
    EngineSettings es;
    es.time.sampleRate = kSr;
    es.phase.sampleRate = kSr;
    const SessionAnalysis a = AlignmentEngine(es).analyze(s.captures);
    REQUIRE(a.groups.size() == 1);
    CHECK_NEAR(a.tracks[1].alignment.delaySamples, -36.4, 0.5);
}

TEST_CASE("engine: empty input is safe") {
    AlignmentEngine engine;
    const SessionAnalysis a = engine.analyze({});
    CHECK(a.tracks.empty());
    CHECK(a.groups.empty());
}

int main() { return alignpro::test::runAll(); }
