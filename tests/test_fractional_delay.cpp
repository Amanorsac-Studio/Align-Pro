// Agent A - FractionalDelayLine tests.
#include "TestFramework.h"
#include "SyntheticSignals.h"
#include "alignpro/FractionalDelay.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace alignpro;

namespace {

constexpr double kSr = 48000.0;

std::vector<float> sine1k(size_t n)
{
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = (float)std::sin(2.0 * synth::kPi * 1000.0 * (double)i / kSr);
    return v;
}

} // namespace

TEST_CASE("1 kHz sine delayed by 3.7 samples matches the analytic delayed sine after settling") {
    const size_t n = 8192;
    auto in = sine1k(n);
    // Analytic reference: sin(2*pi*f*(i - 3.7)/sr). (synth::delaySinc is not used because its
    // kernel currently delays by intPart - frac.)
    std::vector<float> expected(n);
    for (size_t i = 0; i < n; ++i)
        expected[i] = (float)std::sin(2.0 * synth::kPi * 1000.0 * ((double)i - 3.7) / kSr);

    FractionalDelayLine line;
    line.prepare(kSr, 64, 512);
    line.setDelaySamplesImmediate(3.7);
    auto out = in;
    for (size_t pos = 0; pos < n; pos += 512) line.process(out.data() + pos, (int)std::min<size_t>(512, n - pos));

    double maxErr = 0.0;
    for (size_t i = 2000; i < n - 64; ++i) maxErr = std::max(maxErr, (double)std::fabs(out[i] - expected[i]));
    std::printf("    max error vs analytic sine: %.3g\n", maxErr);
    CHECK(maxErr < 1e-3);
    CHECK_NEAR(line.currentDelaySamples(), 3.7, 1e-9);
}

TEST_CASE("delay of 0 is identity") {
    const size_t n = 4096;
    auto in = synth::whiteNoise(n, 5);
    FractionalDelayLine line;
    line.prepare(kSr, 100, 256);
    line.setDelaySamplesImmediate(0.0);
    auto out = in;
    line.process(out.data(), (int)n);
    for (size_t i = 0; i < n; ++i) CHECK_NEAR(out[i], in[i], 1e-6);

    // Integer delay of 10 is an exact shift.
    line.reset();
    line.setDelaySamplesImmediate(10.0);
    auto out10 = in;
    line.process(out10.data(), (int)n);
    for (size_t i = 10; i < n; ++i) CHECK_NEAR(out10[i], in[i - 10], 1e-6);
    for (size_t i = 0; i < 10; ++i) CHECK_NEAR(out10[i], 0.0, 1e-6);
}

TEST_CASE("step change in delay is click-free") {
    const size_t n = 24000;
    auto in = sine1k(n);
    double maxSlope = 0.0;
    for (size_t i = 1; i < n; ++i) maxSlope = std::max(maxSlope, (double)std::fabs(in[i] - in[i - 1]));

    FractionalDelayLine line;
    line.prepare(kSr, 200, 512);
    line.setDelaySamplesImmediate(2.0);
    auto out = in;
    // Half way through, jump the target delay by a large amount (smoothed by the line).
    line.process(out.data(), 12000);
    line.setDelaySamples(150.3);
    line.process(out.data() + 12000, (int)n - 12000);

    double maxJump = 0.0;
    for (size_t i = 1; i < n; ++i) maxJump = std::max(maxJump, (double)std::fabs(out[i] - out[i - 1]));
    std::printf("    signal max slope %.4f, output max jump %.4f\n", maxSlope, maxJump);
    CHECK(maxJump <= 2.0 * maxSlope);

    // After settling (5 ms one-pole; 10x that is plenty), the delay has converged.
    CHECK_NEAR(line.currentDelaySamples(), 150.3, 1e-3);
    CHECK(line.currentDelaySamples() <= line.maxDelaySamples());
}

TEST_CASE("block size does not change the output") {
    const size_t n = 8192;
    auto in = synth::whiteNoise(n, 9);

    FractionalDelayLine a, b;
    a.prepare(kSr, 300, 8192);
    b.prepare(kSr, 300, 64);
    a.setDelaySamplesImmediate(7.25);
    b.setDelaySamplesImmediate(7.25);

    auto outA = in;
    a.setDelaySamples(41.6);          // smoothing ramp active during processing
    a.process(outA.data(), (int)n);

    auto outB = in;
    b.setDelaySamples(41.6);
    for (size_t pos = 0; pos < n; pos += 64) b.process(outB.data() + pos, 64);

    for (size_t i = 0; i < n; ++i) CHECK(outA[i] == outB[i]);
}

TEST_CASE("delays are clamped to [0, maxDelay]") {
    FractionalDelayLine line;
    line.prepare(kSr, 50, 64);
    line.setDelaySamplesImmediate(-3.0);
    CHECK(line.currentDelaySamples() == 0.0);
    line.setDelaySamplesImmediate(1000.0);
    CHECK(line.currentDelaySamples() == 50.0);
    CHECK(line.maxDelaySamples() == 50);
}

TEST_CASE("long fractional delays stay flat at high frequencies") {
    // 15 kHz at a half-sample delay: the old Lagrange interpolator lost about 2.5 dB here.
    const size_t n = 8192;
    std::vector<float> in(n);
    for (size_t i = 0; i < n; ++i) in[i] = (float)std::sin(2.0 * synth::kPi * 15000.0 * (double)i / kSr);
    FractionalDelayLine line;
    line.prepare(kSr, 2000, 512);
    line.setDelaySamplesImmediate(960.5);
    auto out = in;
    line.process(out.data(), (int)n);
    double maxErr = 0.0;
    for (size_t i = 2000; i < n; ++i)
        maxErr = std::max(maxErr, std::fabs((double)out[i] - std::sin(2.0 * synth::kPi * 15000.0 * ((double)i - 960.5) / kSr)));
    std::printf("    max error at 15 kHz: %.3g\n", maxErr);
    CHECK(maxErr < 0.01);
}

int main() { return alignpro::test::runAll(); }
