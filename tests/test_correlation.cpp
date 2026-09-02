// Agent C - CorrelationMeter and multibandCorrelation tests.
#include "SyntheticSignals.h"
#include "TestFramework.h"
#include "alignpro/Correlation.h"

#include <cmath>
#include <cstdlib>
#include <vector>

using namespace alignpro;

namespace {

constexpr double kSr = 48000.0;

float feedAll(CorrelationMeter& m, const std::vector<float>& a, const std::vector<float>& b, int block) {
    for (size_t pos = 0; pos < a.size(); pos += (size_t)block) {
        const int n = (int)std::min((size_t)block, a.size() - pos);
        m.process(a.data() + pos, b.data() + pos, n);
    }
    return m.value();
}

const BandCorrelation* nearestBand(const std::vector<BandCorrelation>& bands, float hz) {
    const BandCorrelation* best = nullptr;
    for (const auto& b : bands)
        if (!best || std::fabs(std::log(b.centreHz / hz)) < std::fabs(std::log(best->centreHz / hz))) best = &b;
    return best;
}

} // namespace

TEST_CASE("meter: identical signals -> +1, inverted -> -1") {
    const auto x = synth::whiteNoise(48000, 3);
    CorrelationMeter m;
    m.prepare(kSr, 600.0);
    CHECK_NEAR(feedAll(m, x, x, 512), 1.0f, 1e-4);
    m.reset();
    CHECK_NEAR(feedAll(m, x, synth::invert(x), 512), -1.0f, 1e-4);
    // Scaling one side does not change the coefficient.
    std::vector<float> half(x.size());
    for (size_t i = 0; i < x.size(); ++i) half[i] = 0.5f * x[i];
    m.reset();
    CHECK_NEAR(feedAll(m, x, half, 512), 1.0f, 1e-4);
}

TEST_CASE("meter: independent noise -> |v| < 0.1 after 2 s") {
    const auto a = synth::whiteNoise(96000, 11);
    const auto b = synth::whiteNoise(96000, 12345);
    CorrelationMeter m;
    m.prepare(kSr, 600.0);
    const float v = feedAll(m, a, b, 256);
    CHECK(std::fabs(v) < 0.1f);
}

TEST_CASE("meter: silence -> 0 and never NaN") {
    std::vector<float> z(4800, 0.0f);
    CorrelationMeter m;
    CHECK(m.value() == 0.0f);                 // before prepare
    m.prepare(kSr, 600.0);
    CHECK(m.value() == 0.0f);
    CHECK(!std::isnan(feedAll(m, z, z, 64)));
    CHECK(m.value() == 0.0f);
    // Signal then long silence: the value stays finite and in range.
    const auto x = synth::whiteNoise(4800, 5);
    feedAll(m, x, x, 64);
    std::vector<float> longZ(48000 * 4, 0.0f);
    const float v = feedAll(m, longZ, longZ, 480);
    CHECK(std::isfinite(v));
    CHECK(v >= -1.0f && v <= 1.0f);
    // NaN input does not poison the meter.
    std::vector<float> bad(64, std::nanf(""));
    m.process(bad.data(), bad.data(), 64);
    CHECK(!std::isnan(m.value()));
    m.process(x.data(), x.data(), 4800);
    CHECK_NEAR(m.value(), 1.0f, 1e-4);
    // Null / zero-length calls are harmless.
    m.process(nullptr, nullptr, 64);
    m.process(x.data(), x.data(), 0);
    CHECK(std::isfinite(m.value()));
}

TEST_CASE("meter: block-size invariance") {
    const auto a = synth::drumHits(48000, kSr, 60.0, 12000);
    const auto b = synth::mix(synth::delaySinc(a, 7.0), synth::whiteNoise(48000, 99), 0.3f);
    float ref = 0.0f;
    const int blocks[] = {1, 7, 64, 480, 1024, 48000};
    for (size_t k = 0; k < sizeof(blocks) / sizeof(blocks[0]); ++k) {
        CorrelationMeter m;
        m.prepare(kSr, 600.0);
        const float v = feedAll(m, a, b, blocks[k]);
        if (k == 0) ref = v; else CHECK_NEAR(v, ref, 1e-5);
    }
    CHECK(std::fabs(ref) > 0.05f);            // the test signal is actually correlated
}

TEST_CASE("multibandCorrelation: 1 ms delay -> high at 63 Hz, comb null near 500 Hz") {
    const auto a = synth::whiteNoise(48000 * 4, 21);
    const auto b = synth::delaySinc(a, 48.0);        // 1 ms at 48 kHz
    const auto bands = multibandCorrelation(a.data(), b.data(), a.size(), kSr);
    REQUIRE(bands.size() == 10);                     // 31.25 .. 16000 Hz, one per octave
    CHECK_NEAR(bands.front().centreHz, 31.25f, 1e-3);
    CHECK_NEAR(bands.back().centreHz, 16000.0f, 1.0);
    for (size_t i = 1; i < bands.size(); ++i) CHECK_NEAR(bands[i].centreHz / bands[i - 1].centreHz, 2.0, 1e-4);
    const BandCorrelation* low = nearestBand(bands, 63.0f);
    const BandCorrelation* mid = nearestBand(bands, 500.0f);
    REQUIRE(low != nullptr); REQUIRE(mid != nullptr);
    CHECK(low->value > 0.8f);
    CHECK(mid->value < 0.2f);
    for (const auto& band : bands) { CHECK(std::isfinite(band.value)); CHECK(band.value >= -1.0f && band.value <= 1.0f); }

    // Identical signals: every band ~+1; independent noise: every band small.
    const auto same = multibandCorrelation(a.data(), a.data(), a.size(), kSr);
    for (const auto& band : same) CHECK_NEAR(band.value, 1.0f, 1e-3);
    const auto other = synth::whiteNoise(a.size(), 777);
    const auto indep = multibandCorrelation(a.data(), other.data(), a.size(), kSr);
    for (const auto& band : indep) CHECK(std::fabs(band.value) < 0.3f);

    // 3 bands/octave and edge cases.
    const auto fine = multibandCorrelation(a.data(), b.data(), a.size(), kSr, 3, 100.0f, 800.0f);
    CHECK(fine.size() == 10);
    CHECK(multibandCorrelation(nullptr, b.data(), a.size(), kSr).empty());
    CHECK(multibandCorrelation(a.data(), b.data(), 0, kSr).empty());
}

int main() { return alignpro::test::runAll(); }
